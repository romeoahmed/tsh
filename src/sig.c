/*
 * Signal names and descriptions.
 *
 * kill takes signals by name, and job reports say how a job stopped or
 * died.  The table is ours rather than strsignal(3) or sig2str(3):
 * strsignal wording differs between systems and sig2str is too new to be
 * everywhere, while a shell wants short messages that read the same on
 * every system.  It is indexed by signal number.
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

/*
 * Return the signal called name, which is a number or a name with or
 * without "SIG", or -1 if there is no such signal.
 */
int sig_number(const char name[static 1]) {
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
