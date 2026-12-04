/* Check command words, background markers, numbers and signal names. */

#undef NDEBUG
#include <assert.h>
#include <limits.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>

#include "tsh.h"

static void check_split(const char *line, const char *const want[], bool bg) {
    struct cmd c = parse_line(line);
    assert(c.bg == bg);
    for (size_t i = 0; i < c.argc; i++) {
        assert(want[i] != nullptr);
        assert(strcmp(c.argv[i], want[i]) == 0);
    }
    assert(want[c.argc] == nullptr);
    assert(c.argv[c.argc] == nullptr);
    free(c.argv);
    free(c.words);
}

static void test_split(void) {
    check_split(" \t\n", (const char *[]){nullptr}, false);
    check_split("  ls\t-l  /tmp \n",
                (const char *[]){"ls", "-l", "/tmp", nullptr}, false);
    check_split("sleep 1 &\n", (const char *[]){"sleep", "1", nullptr}, true);
    check_split("sleep 1&", (const char *[]){"sleep", "1", nullptr}, true);
    check_split(" \t&\r\n", (const char *[]){nullptr}, true);
    check_split("a & b", (const char *[]){"a", "&", "b", nullptr}, false);
}

static void test_number(void) {
    assert(parse_number("0") == 0);
    assert(parse_number("2147483647") == INT_MAX);
    assert(parse_number("2147483648") == -1);
    assert(parse_number("99999999999999999999") == -1);
    assert(parse_number("") == -1);
    assert(parse_number("-1") == -1);
    assert(parse_number("+1") == -1);
    assert(parse_number(" 1") == -1);
    assert(parse_number("1x") == -1);
}

static void test_signal(void) {
    assert(parse_signal("INT") == SIGINT);
    assert(parse_signal("SIGTSTP") == SIGTSTP);
    assert(parse_signal("0") == 0);
    assert(parse_signal("int") == -1);
    assert(parse_signal("SIG") == -1);
}

int main(void) {
    test_split();
    test_number();
    test_signal();
    return 0;
}
