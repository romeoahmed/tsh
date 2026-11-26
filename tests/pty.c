/*
 * Drive tsh through a pseudo-terminal so the terminal driver delivers
 * ^C and ^Z to the actual foreground group.  The batch scenario keeps
 * the controlling terminal but reads commands from a file.
 *
 * Each step matches output beyond the previous match.  Expected text
 * must distinguish the program's output from terminal echo.  A retry
 * requests another job report while a background state change is pending.
 */

#include <err.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static constexpr int timeout_ms = 10'000;
static constexpr int retry_ms = 200;

struct step {
    const char *send;
    const char *expect;
    bool retry;
};

/* ^C ends a foreground job that has the default action. */
static const struct step interrupt[] = {
    {.expect = "tsh> "},
    {.send = "cat\n"},
    {.send = "ping\n", .expect = "ping\r\nping"},
    {.send = "\x03", .expect = "tsh> "},
    {},
};

/* The job handles ^Z before stopping and reads again after fg. */
static const struct step suspend[] = {
    {.expect = "tsh> "},
    {.send = "trapsig\n", .expect = "ready"},
    {.send = "ping\n", .expect = "got ping"},
    {.send = "\x1a", .expect = "caught SIGTSTP"},
    {.expect = "Stopped"},
    {.send = "fg\n", .expect = "caught SIGCONT"},
    {.send = "pong\n", .expect = "got pong"},
    {.send = "\x03", .expect = "caught SIGINT"},
    {.expect = "tsh> "},
    {},
};

/* A background job that reads the terminal is stopped by it. */
static const struct step ttin[] = {
    {.expect = "tsh> "},
    {.send = "trapsig &\n", .expect = "[1] "},
    {.send = "\n", .expect = "Stopped (tty input)", .retry = true},
    {.send = "fg\n", .expect = "caught SIGCONT"},
    {.send = "pong\n", .expect = "got pong"},
    {.send = "\x04", .expect = "tsh> "},
    {},
};

/* Exercise both bg and delivery of SIGTERM to a still-stopped job. */
static const struct step bgkill[] = {
    {.expect = "tsh> "},
    {.send = "sleep 100 &\n", .expect = "[1] "},
    {.send = "jobs\n", .expect = "Running"},
    {.send = "kill -STOP %1\n"},
    {.send = "jobs\n", .expect = "Stopped (signal)", .retry = true},
    {.send = "bg\n", .expect = "[1]+ sleep"},
    {.send = "kill -INT %1\n"},
    {.send = "jobs\n", .expect = "Interrupt", .retry = true},
    {.send = "sleep 100 &\n", .expect = "[1] "},
    {.send = "kill -STOP %1\n"},
    {.send = "jobs\n", .expect = "Stopped (signal)", .retry = true},
    {.send = "kill %1\n"},
    {.send = "jobs\n", .expect = "Terminated", .retry = true},
    {.send = "bg extra args\n", .expect = "usage: bg"},
    {},
};

/* Bring a terminal reader forward directly after it starts in background. */
static const struct step reader[] = {
    {.expect = "tsh> "},
    {.send = "trapsig &\n", .expect = "ready"},
    {.send = "fg %1\n", .expect = "trapsig\r\n"},
    {.send = "pong\n", .expect = "got pong"},
    {.send = "\x04", .expect = "tsh> "},
    {},
};

/* With a script on stdin, ^C reaches the job through the shell. */
static const struct step batch[] = {
    {.expect = "batch ready"},
    {.send = "\x03", .expect = "caught SIGINT"},
    {},
};

/* The nested shell must stop even when its caller disabled SIGTTIN. */
static const struct step startup[] = {
    {.expect = "tsh> "},
    {.send = "trapsig shell &\n", .expect = "[1] "},
    {.send = "jobs\n", .expect = "Stopped (tty input)", .retry = true},
    {.send = "fg\n", .expect = "trapsig shell\r\n"},
    {.expect = "tsh> "},
    {.send = "exit 37\n", .expect = "tsh> "},
    {},
};

static const struct scenario {
    const char *name;
    const struct step *steps;
    int status;
    bool script;
} scenarios[] = {
    {"interrupt", interrupt, 128 + SIGINT, false},
    {"suspend", suspend, 0, false},
    {"ttin", ttin, 0, false},
    {"bgkill", bgkill, 2, false},
    {"reader", reader, 0, false},
    {"batch", batch, 0, true},
    {"startup", startup, 37, false},
    {},
};

static int master = -1;
static char out[64 * 1024];
static size_t outlen;
static size_t mark;

static long now_ms(void) {
    struct timespec ts = {};

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (ts.tv_sec * 1000) + (ts.tv_nsec / 1'000'000);
}

static void type(const char *s) {
    for (size_t len = strlen(s); len > 0;) {
        ssize_t n = write(master, s, len);
        if (n == -1) {
            err(1, "write");
        }
        s += n;
        len -= (size_t)n;
    }
}

/* A poll timeout leaves the pty open for the next match attempt. */
static bool fill(int ms) {
    struct pollfd pfd = {.fd = master, .events = POLLIN};

    if (poll(&pfd, 1, ms) <= 0) {
        return true;
    }
    if (outlen == sizeof(out) - 1) {
        errx(1, "too much output");
    }
    ssize_t n = read(master, out + outlen, sizeof(out) - 1 - outlen);
    if (n <= 0) {
        return false;
    }
    outlen += (size_t)n;
    out[outlen] = '\0';
    return true;
}

static bool expect(const struct step *s) {
    long deadline = now_ms() + timeout_ms;
    long resend = now_ms() + retry_ms;

    for (;;) {
        const char *hit = strstr(out + mark, s->expect);
        if (hit != nullptr) {
            mark = (size_t)(hit - out) + strlen(s->expect);
            return true;
        }
        if (now_ms() > deadline || !fill(50)) {
            return false;
        }
        if (s->retry && s->send != nullptr && now_ms() > resend) {
            type(s->send);
            resend = now_ms() + retry_ms;
        }
    }
}

[[noreturn]] static void spawn_shell(const char *slave, const char *tsh,
                                     bool script) {
    if (setsid() == -1) {
        err(1, "setsid");
    }
    int fd = open(slave, O_RDWR | O_CLOEXEC);
    if (fd == -1) {
        err(1, "%s", slave);
    }
#ifdef TIOCSCTTY
    if (ioctl(fd, TIOCSCTTY, 0) == -1) {
        err(1, "TIOCSCTTY");
    }
#endif

    for (int i = 0; i < 3; i++) {
        if (dup2(fd, i) == -1) {
            err(1, "dup2");
        }
    }
    if (script) {
        FILE *file = tmpfile();
        if (file == nullptr ||
            fputs("cat &\nfg %1\ntrapsig batch\nexit\n", file) == EOF ||
            fseek(file, 0, SEEK_SET) != 0 ||
            dup2(fileno(file), STDIN_FILENO) == -1) {
            err(1, "script");
        }
        fclose(file);
        struct sigaction sa = {.sa_handler = SIG_IGN};
        sigemptyset(&sa.sa_mask);
        sigaction(SIGCHLD, &sa, nullptr);
        sigset_t mask = {};
        sigemptyset(&mask);
        sigaddset(&mask, SIGUSR1);
        sigprocmask(SIG_BLOCK, &mask, nullptr);
    }
    close(master);
    if (setenv("TEST_TSH", tsh, 1) == -1) {
        err(1, "setenv");
    }
    execl(tsh, "tsh", nullptr);
    err(127, "%s", tsh);
}

/* Drain the pty while waiting so a full output queue cannot stall exit. */
static int reap(pid_t pid) {
    long deadline = now_ms() + timeout_ms;
    int status = 0;
    pid_t r = 0;

    while ((r = waitpid(pid, &status, WNOHANG)) == 0) {
        if (now_ms() > deadline) {
            kill(pid, SIGKILL);
            waitpid(pid, &status, 0);
            return -1;
        }
        fill(50);
    }
    if (r == -1) {
        err(1, "waitpid");
    }
    return status;
}

static bool play(const struct scenario *sc) {
    for (const struct step *s = sc->steps;
         s->send != nullptr || s->expect != nullptr; s++) {
        if (s->send != nullptr) {
            type(s->send);
        }
        if (s->expect != nullptr && !expect(s)) {
            warnx("%s: step %td: no \"%s\" in output", sc->name, s - sc->steps,
                  s->expect);
            return false;
        }
    }
    return true;
}

static bool run(const struct scenario *sc, const char *tsh) {
    master = posix_openpt(O_RDWR | O_NOCTTY);
    if (master == -1 || grantpt(master) == -1 || unlockpt(master) == -1) {
        err(1, "posix_openpt");
    }
    const char *slave = ptsname(master);
    if (slave == nullptr) {
        err(1, "ptsname");
    }
    pid_t pid = fork();
    if (pid == -1) {
        err(1, "fork");
    }
    if (pid == 0) {
        spawn_shell(slave, tsh, sc->script);
    }

    bool ok = play(sc);
    if (ok && !sc->script) {
        type("exit\n");
    }
    int status = reap(pid);
    if (ok && (status == -1 || !WIFEXITED(status) ||
               WEXITSTATUS(status) != sc->status)) {
        warnx("%s: expected exit %d (wait status %#x)", sc->name, sc->status,
              status);
        ok = false;
    }
    if (!ok) {
        fprintf(stderr, "--- output ---\n%s\n--------------\n", out);
    }
    close(master);
    return ok;
}

int main(int argc, char *argv[]) {
    if (argc != 3) {
        fprintf(stderr, "usage: pty tsh scenario\n");
        return 2;
    }
    for (auto sc = scenarios; sc->name != nullptr; sc++) {
        if (strcmp(argv[2], sc->name) == 0) {
            return !run(sc, argv[1]);
        }
    }
    errx(2, "%s: no such scenario", argv[2]);
}
