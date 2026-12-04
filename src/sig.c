/* Translate kill operands to the host's signal numbers. */

#include <signal.h>
#include <string.h>

#include "tsh.h"

static const char *const names[] = {
    [SIGHUP] = "HUP",   [SIGINT] = "INT",   [SIGQUIT] = "QUIT",
    [SIGABRT] = "ABRT", [SIGKILL] = "KILL", [SIGSEGV] = "SEGV",
    [SIGPIPE] = "PIPE", [SIGALRM] = "ALRM", [SIGTERM] = "TERM",
    [SIGUSR1] = "USR1", [SIGUSR2] = "USR2", [SIGCONT] = "CONT",
    [SIGSTOP] = "STOP", [SIGTSTP] = "TSTP", [SIGTTIN] = "TTIN",
    [SIGTTOU] = "TTOU",
};

/* Pass numeric values, including zero, to kill(2). Unknown names return -1. */
int parse_signal(const char *name) {
    int n = parse_number(name);
    if (n >= 0) {
        return n;
    }
    if (strncmp(name, "SIG", 3) == 0) {
        name += 3;
    }
    for (size_t i = 0; i < countof(names); i++) {
        if (names[i] != nullptr && strcmp(name, names[i]) == 0) {
            return (int)i;
        }
    }
    return -1;
}
