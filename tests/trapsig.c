/*
 * trapsig: a job that handles its own signals and echoes its input.
 *
 * It prints "ready" once its handlers are in place, then echoes each
 * line it reads as "got <line>" until end of file.  It catches SIGINT,
 * SIGTSTP and SIGCONT and says so.  On SIGINT it exits normally.  On
 * SIGTSTP it stops itself the way full-screen programs do after cleaning
 * up: it restores the default action and raises the signal again.  The
 * signal is blocked while the handler runs, so the stop happens as the
 * handler returns.  The SIGCONT handler installs the SIGTSTP handler
 * again.
 *
 * Reads and writes are retried after EINTR, and writes until all is
 * written.  Caught signals interrupt them, and on macOS a terminal read
 * that was stopped and continued fails with EINTR too, which is why
 * cat(1) cannot be resumed there.
 *
 * Handlers only use async-signal-safe functions.
 */

#include <errno.h>
#include <signal.h>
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

int main(void) {
    char buf[256] = {};

    trap(SIGINT, handler);
    trap(SIGTSTP, handler);
    trap(SIGCONT, handler);
    say("ready\n");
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
