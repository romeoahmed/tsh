/*
 * End-to-end tests: drive tsh through a pseudo-terminal.
 *
 * Job control needs a terminal, so tsh runs as the session leader of a
 * new pty, as it would under a terminal emulator.  The test types into
 * the master side, ^C and ^Z included, and the terminal driver turns
 * those into signals for the foreground process group.  Each scenario
 * therefore exercises the real path: process groups, terminal handoff,
 * the job's own signal handling and the shell's reports.
 *
 * A scenario is a list of steps.  Each step sends some input and then
 * waits until the given text appears in the output.  Matching only moves
 * forward, so a step never matches output an earlier step already used.
 * The terminal echoes input, so expected text must not appear in what
 * the step sends.  Steps never sleep to wait for something to happen;
 * they wait for output that proves it happened.  Background changes are
 * reported only with the next prompt, so a step marked retry sends its
 * input again until the text shows up.
 *
 * Every scenario ends with "exit 0" and requires tsh to exit with 0,
 * which also catches a sanitizer report in tsh.
 *
 * usage: pty tsh helper-dir scenario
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

/*
 * ^Z stops a foreground job, which catches it first; fg gives it the
 * terminal back.  ^C is caught too.
 */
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

/*
 * kill by name and by default, bg, and the reports in jobs.  A stopped
 * job that is killed by default is continued so that it terminates.
 */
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
    {},
};

/* A missing command is reported by the shell itself. */
static const struct step notfound[] = {
    {.expect = "tsh> "},
    {.send = "nosuchcmd\n", .expect = "command not found"},
    {.expect = "tsh> "},
    {},
};

static const struct scenario {
    const char *name;
    const struct step *steps;
} scenarios[] = {
    {"interrupt", interrupt}, {"suspend", suspend},   {"ttin", ttin},
    {"bgkill", bgkill},       {"notfound", notfound}, {},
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

/* Read what tsh prints within ms milliseconds; false once it is gone. */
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
        return false; /* EIO once tsh has exited */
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

/* In the child: make the pty our controlling terminal and run tsh. */
[[noreturn]] static void spawn_shell(const char *slave, const char *tsh,
                                     const char *helpers) {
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
    close(master);

    const char *path = getenv("PATH");
    char *newpath = nullptr;
    if (asprintf(&newpath, "%s:%s", helpers, path ? path : "") == -1) {
        err(1, nullptr);
    }
    if (setenv("PATH", newpath, 1) == -1) {
        err(1, "setenv");
    }
    execl(tsh, "tsh", nullptr);
    err(127, "%s", tsh);
}

/* Wait for tsh to exit, draining its output; return its wait status. */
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

/* Play the steps of sc; false at the first whose text never shows up. */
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

static bool run(const struct scenario *sc, const char *tsh,
                const char *helpers) {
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
        spawn_shell(slave, tsh, helpers);
    }

    bool ok = play(sc);
    if (ok) {
        type("exit 0\n");
    }
    int status = reap(pid);
    if (ok && status != 0) {
        warnx("%s: tsh did not exit with 0 (wait status %#x)", sc->name,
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
    if (argc != 4) {
        fprintf(stderr, "usage: pty tsh helper-dir scenario\n");
        return 2;
    }
    for (auto sc = scenarios; sc->name != nullptr; sc++) {
        if (strcmp(argv[3], sc->name) == 0) {
            return !run(sc, argv[1], argv[2]);
        }
    }
    errx(2, "%s: no such scenario", argv[3]);
}
