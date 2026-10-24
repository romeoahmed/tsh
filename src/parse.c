/*
 * Parsing of command lines and numbers.
 *
 * A command line is a sequence of words separated by blanks.  There is
 * no quoting and no expansion.  A trailing "&", alone or stuck to the
 * last word, asks for the command to run in the background.
 *
 * Words are split in place, so the argument vector points into the line.
 * Every word but the last takes at least two bytes of the line, itself
 * and a blank, which bounds the vector and spares us from growing it.
 */

#include <stdckdint.h>
#include <stdlib.h>
#include <string.h>

#include "tsh.h"

struct cmd parse_line(char line[static 1]) {
    static constexpr char blanks[] = " \t\n\v\f\r";
    size_t max = (strlen(line) / 2) + 2;
    struct cmd c = {.argv = must(calloc(max, sizeof(char *)))};
    char *save = nullptr;

    for (char *w = strtok_r(line, blanks, &save); w != nullptr;
         w = strtok_r(nullptr, blanks, &save)) {
        c.argv[c.argc++] = w;
    }
    if (c.argc == 0) {
        return c;
    }

    char *last = c.argv[c.argc - 1];
    char *amp = last + strlen(last) - 1;
    if (*amp == '&') {
        c.bg = true;
        if (amp == last) {
            c.argv[--c.argc] = nullptr;
        } else {
            *amp = '\0';
        }
    }
    return c;
}

/*
 * Parse a decimal number without sign or blanks, as used for job numbers,
 * process ids, signal numbers and exit statuses.
 */
bool parse_number(const char s[static 1], int *n) {
    int v = 0;

    if (*s == '\0') {
        return false;
    }
    for (; *s != '\0'; s++) {
        if (*s < '0' || *s > '9' || ckd_mul(&v, v, 10) ||
            ckd_add(&v, v, *s - '0')) {
            return false;
        }
    }
    *n = v;
    return true;
}
