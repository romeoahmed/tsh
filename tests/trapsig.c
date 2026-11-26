/*
 * A terminal reader for the pty scenarios.  It reports signals and
 * retries interrupted I/O, including the read interrupted by a stop
 * and continue on macOS.  To suspend like a full-screen program it
 * restores SIGTSTP's default action and raises it before returning.
 *
 * Batch mode checks the inherited mask before waiting for SIGINT.
 * Shell mode starts tsh with SIGTTIN both ignored and blocked.
 */

#include <err.h>
#include <errno.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void put(const char *s, size_t len) {
    while (len > 0) {
        ssize_t n = write(STDOUT_FILENO, s, len);
        if (n == -1 && errno == EINTR) {
            continue;
        }
        if (n <= 0) {
            return;
        }
        s += n;
        len -= (size_t)n;
    }
}

static void say(const char *s) { put(s, strlen(s)); }

static void trap(int sig, void (*fn)(int)) {
    struct sigaction sa = {.sa_handler = fn};

    sigemptyset(&sa.sa_mask);
    sigaction(sig, &sa, nullptr);
}

static void handler(int sig) {
    int saved = errno;

    switch (sig) {
    case SIGINT:
        say("caught SIGINT\n");
        _exit(0);
    case SIGTSTP:
        say("caught SIGTSTP\n");
        trap(SIGTSTP, SIG_DFL);
        raise(SIGTSTP);
        break;
    case SIGCONT:
        say("caught SIGCONT\n");
        trap(SIGTSTP, handler);
        break;
    default:
        break;
    }
    errno = saved;
}

[[noreturn]] static void nested_shell(void) {
    trap(SIGTTIN, SIG_IGN);
    sigset_t mask = {};
    sigemptyset(&mask);
    sigaddset(&mask, SIGTTIN);
    sigprocmask(SIG_BLOCK, &mask, nullptr);
    const char *tsh = getenv("TEST_TSH");
    if (tsh == nullptr) {
        errx(1, "TEST_TSH not set");
    }
    execl(tsh, "tsh", nullptr);
    err(1, "%s", tsh);
}

int main(int argc, char *argv[]) {
    const char *mode = argc == 2 ? argv[1] : "";
    if (strcmp(mode, "shell") == 0) {
        nested_shell();
    }
    trap(SIGINT, handler);
    trap(SIGTSTP, handler);
    trap(SIGCONT, handler);
    if (strcmp(mode, "batch") == 0) {
        sigset_t mask = {};
        sigprocmask(SIG_BLOCK, nullptr, &mask);
        if (sigismember(&mask, SIGUSR1) != 1) {
            return 1;
        }
        say("batch ready\n");
        for (;;) {
            pause();
        }
    }
    say("ready\n");
    char buf[256] = {};
    for (;;) {
        ssize_t n = read(STDIN_FILENO, buf, sizeof(buf));
        if (n == -1 && errno == EINTR) {
            continue;
        }
        if (n <= 0) {
            return 0;
        }
        say("got ");
        put(buf, (size_t)n);
    }
}
