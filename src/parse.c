/*
 * Split a line in place.  The caller owns the argv array.  Its words
 * borrow storage from the line.  Each word except the last needs at least
 * two bytes (a character and a separator), which bounds the array size.
 */

#include <stdckdint.h>
#include <stdlib.h>
#include <string.h>

#include "tsh.h"

struct cmd parse_line(char *line) {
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

/* Store *n only if the entire decimal string fits in an int. */
bool parse_number(const char *s, int *n) {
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
