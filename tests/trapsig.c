/* Report the signals and terminal settings a job receives from tsh. */

#include <err.h>
#include <errno.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

static void put(const char *s, size_t len) {
    while (len > 0) {
        ssize_t n = write(STDOUT_FILENO, s, len);
        if (n == -1 && errno == EINTR) {
            continue;
        }
        if (n <= 0) {
            _exit(1);
        }
        s += n;
        len -= (size_t)n;
    }
}

static void say(const char *s) { put(s, strlen(s)); }

static void trap(int sig, void (*fn)(int)) {
    struct sigaction sa = {.sa_handler = fn};

    sigemptyset(&sa.sa_mask);
    if (sigaction(sig, &sa, nullptr) == -1) {
        _exit(1);
    }
}

/* Queue a default-action SIGTSTP so the process stops on return. */
static void handler(int sig) {
    int saved = errno;

    switch (sig) {
    case SIGINT:
        say("caught SIGINT\n");
        _exit(0);
    case SIGTSTP:
        say("caught SIGTSTP\n");
        trap(SIGTSTP, SIG_DFL);
        if (raise(SIGTSTP) != 0) {
            _exit(1);
        }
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

/*
 * Give the nested shell an ignored, blocked SIGTTIN to undo at startup.
 * The test driver sets TEST_TSH to the same executable as the outer shell.
 */
// NOLINTBEGIN(clang-analyzer-optin.taint.GenericTaint)
[[noreturn]] static void nested_shell(void) {
    trap(SIGTTIN, SIG_IGN);
    sigset_t mask = {};
    sigemptyset(&mask);
    sigaddset(&mask, SIGTTIN);
    if (sigprocmask(SIG_BLOCK, &mask, nullptr) == -1) {
        err(1, "sigprocmask");
    }

    const char *shell = getenv("TEST_TSH");
    if (shell == nullptr) {
        errx(1, "TEST_TSH not set");
    }
    execl(shell, "tsh", nullptr);
    err(1, "%s", shell);
}
// NOLINTEND(clang-analyzer-optin.taint.GenericTaint)

/*
 * Stop with echo off. Report the terminal settings after each SIGCONT,
 * first in the background and then in the foreground. Block SIGCONT
 * before stopping so sigwait() also sees a resume delivered early.
 */
static void report_echo(void) {
    struct termios tty = {};
    if (tcgetattr(STDIN_FILENO, &tty) == -1) {
        err(1, "tcgetattr");
    }
    tty.c_lflag &= ~(tcflag_t)ECHO;
    if (tcsetattr(STDIN_FILENO, TCSANOW, &tty) == -1) {
        err(1, "tcsetattr");
    }

    sigset_t cont = {};
    sigemptyset(&cont);
    sigaddset(&cont, SIGCONT);
    if (sigprocmask(SIG_BLOCK, &cont, nullptr) == -1) {
        err(1, "sigprocmask");
    }
    if (raise(SIGSTOP) != 0) {
        err(1, "raise SIGSTOP");
    }

    for (int i = 0; i < 2; i++) {
        int sig = 0;
        int error = sigwait(&cont, &sig);
        if (error != 0) {
            errx(1, "sigwait: %s", strerror(error));
        }
        if (tcgetattr(STDIN_FILENO, &tty) == -1) {
            err(1, "tcgetattr");
        }
        say((tty.c_lflag & ECHO) != 0 ? "echo on\n" : "echo off\n");
    }
}

/* On macOS a suspended read may return EINTR when the job resumes. */
static void read_terminal(void) {
    say("ready\n");
    char buf[256] = {};
    for (;;) {
        ssize_t n = read(STDIN_FILENO, buf, sizeof(buf));
        if (n == -1 && errno == EINTR) {
            continue;
        }
        if (n == -1) {
            err(1, "read");
        }
        if (n == 0) {
            return;
        }
        say("got ");
        put(buf, (size_t)n);
    }
}

int main(int argc, char *argv[]) {
    const char *mode = argc == 2 ? argv[1] : "";
    if (strcmp(mode, "shell") == 0) {
        nested_shell();
    }
    if (strcmp(mode, "modes") == 0) {
        report_echo();
        return 0;
    }

    trap(SIGINT, handler);
    trap(SIGTSTP, handler);
    trap(SIGCONT, handler);
    if (strcmp(mode, "batch") == 0) {
        sigset_t mask = {};
        if (sigprocmask(SIG_BLOCK, nullptr, &mask) == -1) {
            err(1, "sigprocmask");
        }
        if (sigismember(&mask, SIGUSR1) != 1) {
            return 1;
        }
        say("batch ready\n");
        for (;;) {
            pause();
        }
    }
    read_terminal();
    return 0;
}
