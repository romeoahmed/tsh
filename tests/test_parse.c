/*
 * Unit tests for parse.c and sig.c: splitting lines into words and
 * reading numbers and signal names.
 */

#include <limits.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "tsh.h"

/* Whether line splits into exactly the words of want. */
static bool splits(const char *line, const char *const want[], bool bg) {
    char *buf = must(strdup(line));
    struct cmd c = parse_line(buf);
    int n = 0;

    while (want[n] != nullptr) {
        n++;
    }
    bool ok = c.argc == n;
    if (c.argv[c.argc] != nullptr || c.bg != bg) {
        ok = false;
    }
    for (int i = 0; ok && i < n; i++) {
        ok = strcmp(c.argv[i], want[i]) == 0;
    }
    free(c.argv);
    free(buf);
    return ok;
}

static void test_split(void) {
    CHECK(splits("", (const char *[]){nullptr}, false));
    CHECK(splits(" \t\n", (const char *[]){nullptr}, false));
    CHECK(splits("ls\n", (const char *[]){"ls", nullptr}, false));
    CHECK(splits("  ls\t-l  /tmp \n",
                 (const char *[]){"ls", "-l", "/tmp", nullptr}, false));
    CHECK(splits("sleep 1 &\n", (const char *[]){"sleep", "1", nullptr}, true));
    CHECK(splits("sleep 1&", (const char *[]){"sleep", "1", nullptr}, true));
    CHECK(splits("&", (const char *[]){nullptr}, true));
    CHECK(splits("a & b", (const char *[]){"a", "&", "b", nullptr}, false));
}

static void test_number(void) {
    int n = -1;

    CHECK(parse_number("0", &n) && n == 0);
    CHECK(parse_number("42", &n) && n == 42);
    CHECK(parse_number("2147483647", &n) && n == INT_MAX);
    CHECK(!parse_number("2147483648", &n));
    CHECK(!parse_number("99999999999999999999", &n));
    CHECK(!parse_number("", &n));
    CHECK(!parse_number("-1", &n));
    CHECK(!parse_number("+1", &n));
    CHECK(!parse_number(" 1", &n));
    CHECK(!parse_number("1x", &n));
}

static void test_signal(void) {
    CHECK(sig_number("INT") == SIGINT);
    CHECK(sig_number("SIGTSTP") == SIGTSTP);
    CHECK(sig_number("9") == 9);
    CHECK(sig_number("0") == 0);
    CHECK(sig_number("int") == -1);
    CHECK(sig_number("SIG") == -1);
    CHECK(sig_number("NOPE") == -1);
    CHECK(strcmp(sig_text(SIGTERM), "Terminated") == 0);
    CHECK(strcmp(sig_text(SIGTTIN), "Stopped (tty input)") == 0);
    CHECK(sig_text(0) == nullptr);
    CHECK(sig_text(-1) == nullptr);
    CHECK(sig_text(1000) == nullptr);
}

int main(void) {
    test_split();
    test_number();
    test_signal();
    return check_status();
}
