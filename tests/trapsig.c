/*
 * trapsig: a test job that catches its own signals and echoes its input.
 *
 * It prints "ready", then "got <line>" for each line read, and reports
 * each SIGINT, SIGTSTP and SIGCONT it catches.  SIGINT makes it exit.
 * SIGTSTP stops it the way full-screen programs do: restore the default
 * action and raise the signal, which takes effect as the handler returns.
 * SIGCONT reinstalls the SIGTSTP handler.
 *
 * Reads and writes are retried on EINTR.  Caught signals cause it, and so
 * does a stopped and continued terminal read on macOS, which is why cat(1)
 * cannot be resumed there.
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
