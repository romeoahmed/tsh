/* Split command lines into words and read decimal operands. */

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#include "tsh.h"

/*
 * Count the arguments before allocating argv. Leave the original line
 * intact for job reports and omit the final background marker from argv.
 */
struct cmd parse_line(const char *line) {
    static constexpr char whitespace[] = " \t\n\v\f\r";
    line += strspn(line, whitespace);
    struct cmd c = {};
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
