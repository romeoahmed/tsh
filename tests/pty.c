/* Run shell job-control tests on a pseudo-terminal. */

#include <err.h>
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#ifdef __APPLE__
#include <util.h>
#else
#include <pty.h>
#endif

#define NUMBER_(n) #n
#define NUMBER(n) NUMBER_(n)
#define STOPPED(sig) "stopped by signal " NUMBER(sig) "\r\n"
#define TERMINATED(sig) "terminated by signal " NUMBER(sig) "\r\n"

/*
 * Each match consumes its part of the transcript. Choose output that
 * distinguishes the program's reply from input echoed by the terminal.
 */
struct step {
    const char *send;
    const char *expect;
    int signal;
};

/* Wait for both the terminal's echo and cat's copy before typing ^C. */
static const struct step interrupt[] = {
    {.send = "garbage", .expect = "garbage"},
    {.send = "\x03", .expect = "tsh> "},
    {.send = "cat\n"},
    {.send = "ping\n", .expect = "ping\r\nping\r\n"},
    {.send = "\x03", .expect = TERMINATED(SIGINT)},
    {.expect = "tsh> "},
    {.send = "exit\n"},
    {},
};

/* Check signal forwarding after fg and terminal settings across bg and fg. */
static const struct step suspend[] = {
    {.send = "trapsig\n", .expect = "ready"},
    {.send = "\x1a", .expect = "caught SIGTSTP"},
    {.expect = STOPPED(SIGTSTP)},
    {.send = "fg\n", .expect = "caught SIGCONT"},
    {.send = "pong\n", .expect = "got pong"},
    {.signal = SIGINT, .expect = "caught SIGINT"},
    {.expect = "tsh> "},
    {.send = "trapsig modes\n", .expect = STOPPED(SIGSTOP)},
    {.send = "bg\n", .expect = "echo on\r\n"},
    {.send = "jobs\n", .expect = "Running trapsig modes"},
    {.send = "fg\n", .expect = "echo off\r\n"},
    {.expect = "tsh> "},
    {.send = "quit\n"},
    {},
};

/* The shell must report the background reader's stop while idle. */
static const struct step ttin[] = {
    {.send = "trapsig &\n", .expect = STOPPED(SIGTTIN)},
    {.send = "jobs\n", .expect = "Stopped trapsig &"},
    {.send = "fg\n", .expect = "caught SIGCONT"},
    {.send = "pong\n", .expect = "got pong"},
    {.send = "\x04", .expect = "tsh> "},
    {.send = "quit\n"},
    {},
};

/* Preserve the command's spacing and deliver SIGTERM to a stopped job. */
static const struct step bgkill[] = {
    {.send = "sleep  100 &\n", .expect = ") sleep  100 &"},
    {.send = "kill -STOP %1\n", .expect = STOPPED(SIGSTOP)},
    {.send = "bg %1\n", .expect = ") sleep  100 &"},
    {.send = "jobs\n", .expect = "Running sleep  100 &"},
    {.send = "kill -STOP %1\n", .expect = STOPPED(SIGSTOP)},
    {.send = "kill %1\n", .expect = TERMINATED(SIGTERM)},
    {.send = "bg extra args\n", .expect = "usage: bg"},
    {.send = "exit\n"},
    {},
};

/* SIGTTIN may already be pending when fg takes over the reader. */
static const struct step reader[] = {
    {.send = "trapsig &\n", .expect = "ready"},
    {.send = "fg %1\n"},
    {.send = "pong\n", .expect = "got pong"},
    {.send = "\x04", .expect = "tsh> "},
    {.send = "quit\n"},
    {},
};

/* With a script on stdin, the terminal sends ^Z and ^C to tsh. */
static const struct step batch[] = {
    {.expect = "batch ready"},
    {.send = "\x1a", .expect = "caught SIGTSTP"},
    {.expect = STOPPED(SIGTSTP)},
    {.expect = "caught SIGCONT"},
    {.send = "\x03", .expect = "caught SIGINT"},
    {},
};

/* The nested echo prints one space where the terminal echoes four. */
static const struct step startup[] = {
    {.send = "trapsig shell &\n", .expect = STOPPED(SIGTTIN)},
    {.send = "fg\n"},
    {.send = "/bin/echo nested    shell\n", .expect = "nested shell\r\n"},
    {.expect = "tsh> "},
    {.send = "exit 37\n", .expect = "tsh> "},
    {.send = "exit\n"},
    {},
};

static const struct scenario {
    const char *name;
    const struct step *steps;
    int status;
} scenarios[] = {
    {"interrupt", interrupt, 128 + SIGINT},
    {"suspend", suspend, 0},
    {"ttin", ttin, 0},
    {"bgkill", bgkill, 2},
    {"reader", reader, 0},
    {"batch", batch, 0},
    {"startup", startup, 37},
    {},
};

static int master = -1;
static char out[64 * 1024];
static size_t outlen;
static const char *unread = out;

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

/* Closing the slave gives the master EOF on macOS and may give EIO on Linux. */
static bool read_output(const char *want) {
    struct pollfd pfd = {.fd = master, .events = POLLIN};
    int ready = poll(&pfd, 1, 10'000);
    if (ready == -1) {
        err(1, "poll");
    }
    if (ready == 0) {
        errx(1, "timed out waiting for \"%s\"; output:\n%s", want, out);
    }
    if (outlen == sizeof(out) - 1) {
        errx(1, "too much output");
    }
    ssize_t n = read(master, out + outlen, sizeof(out) - 1 - outlen);
    if (n == -1 && errno != EIO) {
        err(1, "read");
    }
    if (n <= 0) {
        return false;
    }
    outlen += (size_t)n;
    out[outlen] = '\0';
    return true;
}

static void expect(const char *s) {
    const char *hit = nullptr;
    while ((hit = strstr(unread, s)) == nullptr) {
        if (!read_output(s)) {
            errx(1, "expected \"%s\"; output:\n%s", s, out);
        }
    }
    unread = hit + strlen(s);
}

/* tsh must reap children with SIGCHLD ignored and keep SIGUSR1 blocked. */
static void batch_input(void) {
    FILE *file = tmpfile();
    if (file == nullptr ||
        fputs("cat &\nfg %1\ntrapsig batch\nfg %1\nexit\n", file) == EOF ||
        fseek(file, 0, SEEK_SET) != 0 ||
        dup2(fileno(file), STDIN_FILENO) == -1) {
        err(1, "script");
    }
    fclose(file);
    struct sigaction sa = {.sa_handler = SIG_IGN};
    sigemptyset(&sa.sa_mask);
    if (sigaction(SIGCHLD, &sa, nullptr) == -1) {
        err(1, "sigaction");
    }
    sigset_t mask = {};
    sigemptyset(&mask);
    sigaddset(&mask, SIGUSR1);
    sigprocmask(SIG_BLOCK, &mask, nullptr);
}

static void run_steps(const struct step *steps, pid_t pid) {
    for (auto s = steps; s->send != nullptr || s->expect != nullptr; s++) {
        if (s->send != nullptr) {
            type(s->send);
        }
        if (s->signal != 0 && kill(pid, s->signal) == -1) {
            err(1, "kill");
        }
        if (s->expect != nullptr) {
            expect(s->expect);
        }
    }
}

static int run(const struct scenario *sc, const char *tsh) {
    pid_t pid = forkpty(&master, nullptr, nullptr, nullptr);
    if (pid == -1) {
        err(1, "forkpty");
    }
    if (pid == 0) {
        if (sc->steps == batch) {
            batch_input();
        }
        if (setenv("TEST_TSH", tsh, 1) == -1) {
            err(1, "setenv");
        }
        execl(tsh, "tsh", nullptr);
        err(127, "%s", tsh);
    }
    if (sc->steps != batch) {
        expect("tsh> ");
    }
    run_steps(sc->steps, pid);
    while (read_output("end of output")) {
    }
    int status = 0;
    if (waitpid(pid, &status, 0) == -1) {
        err(1, "waitpid");
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != sc->status) {
        errx(1, "%s: expected exit %d (wait status %#x); output:\n%s", sc->name,
             sc->status, status, out);
    }
    return 0;
}

int main(int argc, char *argv[]) {
    if (argc != 3) {
        errx(2, "usage: pty tsh scenario");
    }
    for (auto sc = scenarios; sc->name != nullptr; sc++) {
        if (strcmp(argv[2], sc->name) == 0) {
            return run(sc, argv[1]);
        }
    }
    errx(2, "%s: no such scenario", argv[2]);
}
