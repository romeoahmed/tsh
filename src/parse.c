/* Split command lines and parse decimal operands and signal names. */

#include <limits.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>

#include "tsh.h"

/*
 * Count the arguments before allocating argv. Leave the original line
 * intact for job reports and omit the final background marker from argv.
 */
struct cmd parse_line(const char *line) {
    static constexpr char whitespace[] = " \t\n\v\f\r";
    struct cmd c = {.line = line};

    line += strspn(line, whitespace);
    const char *last_word = line;
    const char *end = line;
    for (const char *word = line; *word != '\0';
         word = end + strspn(end, whitespace)) {
        last_word = word;
        end = word + strcspn(word, whitespace);
        c.argc++;
    }

    if (end != line && end[-1] == '&') {
        c.bg = true;
        end--;
        if (end == last_word) {
            c.argc--;
        }
    }

    c.words = must(strndup(line, (size_t)(end - line)));
    c.argv = must(calloc(c.argc + 1, sizeof(*c.argv)));
    char *save = nullptr;
    for (size_t i = 0; i < c.argc; i++) {
        c.argv[i] = strtok_r(i == 0 ? c.words : nullptr, whitespace, &save);
    }
    return c;
}

/* Return a nonnegative decimal int, or -1 for an invalid operand. */
int parse_number(const char *s) {
    if (*s < '0' || *s > '9') {
        return -1;
    }

    char *end = nullptr;
    unsigned long value = strtoul(s, &end, 10);
    return *end == '\0' && value <= INT_MAX ? (int)value : -1;
}

static const char *const signal_names[] = {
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
    for (size_t i = 0; i < countof(signal_names); i++) {
        if (signal_names[i] != nullptr && strcmp(name, signal_names[i]) == 0) {
            return (int)i;
        }
    }
    return -1;
}
