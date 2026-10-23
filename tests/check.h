/*
 * Minimal assertions for the unit tests.
 *
 * A failed CHECK reports itself and the test goes on, so one run shows
 * every failure.  main() returns check_status() for CTest to read.
 */

#pragma once

#include <stdio.h>

static int check_failures;

static inline void check_fail(const char *file, int line, const char *expr) {
    fprintf(stderr, "%s:%d: CHECK(%s) failed\n", file, line, expr);
    check_failures++;
}

static inline int check_status(void) { return check_failures == 0 ? 0 : 1; }

#define CHECK(expr) ((expr) ? (void)0 : check_fail(__FILE__, __LINE__, #expr))
