/*
 * Use the same signal names for kill and the same job descriptions on
 * both platforms.  strsignal(3) wording varies across systems and locales.
 */

#include <signal.h>
#include <string.h>

#include "tsh.h"

static const struct {
    const char *name;
    const char *text;
} sigtab[] = {
    [SIGHUP] = {"HUP", "Hangup"},
    [SIGINT] = {"INT", "Interrupt"},
    [SIGQUIT] = {"QUIT", "Quit"},
    [SIGABRT] = {"ABRT", "Aborted"},
    [SIGKILL] = {"KILL", "Killed"},
    [SIGSEGV] = {"SEGV", "Segmentation fault"},
    [SIGPIPE] = {"PIPE", "Broken pipe"},
    [SIGALRM] = {"ALRM", "Alarm clock"},
    [SIGTERM] = {"TERM", "Terminated"},
    [SIGUSR1] = {"USR1", "User signal 1"},
    [SIGUSR2] = {"USR2", "User signal 2"},
    [SIGCONT] = {"CONT", "Continued"},
    [SIGSTOP] = {"STOP", "Stopped (signal)"},
    [SIGTSTP] = {"TSTP", "Stopped"},
    [SIGTTIN] = {"TTIN", "Stopped (tty input)"},
    [SIGTTOU] = {"TTOU", "Stopped (tty output)"},
};

/* Return the signal named by a number or a name, "SIG" optional, or -1. */
int sig_number(const char *name) {
    int n = 0;

    if (parse_number(name, &n)) {
        return n;
    }
    if (strncmp(name, "SIG", 3) == 0) {
        name += 3;
    }
    for (size_t i = 0; i < countof(sigtab); i++) {
        if (sigtab[i].name != nullptr && strcmp(name, sigtab[i].name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

const char *sig_text(int sig) {
    return sig >= 0 && (size_t)sig < countof(sigtab) ? sigtab[sig].text
                                                     : nullptr;
}
