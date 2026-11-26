/* Stop at the first failed check, including in release builds. */

#pragma once

#include <err.h>

#define CHECK(expr)                                                            \
    ((expr) ? (void)0 : errx(1, "%s:%d: %s", __FILE__, __LINE__, #expr))
