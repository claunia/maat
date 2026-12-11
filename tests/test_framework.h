/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef MAAT_TEST_FRAMEWORK_H
#define MAAT_TEST_FRAMEWORK_H

#include <stdio.h>

/* Minimal hand-rolled check macro: no third-party test framework, in
 * keeping with the firmware's "no external dependencies" spirit even
 * though these tests are host-side. Each test file defines its own
 * main(), calls a handful of static test functions, and returns the
 * failure count (0 = success, matching ctest's expectations). */

static int maat_test_failures;

#define CHECK(cond)                                                                                                    \
    do                                                                                                                 \
    {                                                                                                                  \
        if(!(cond))                                                                                                    \
        {                                                                                                              \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);                                   \
            maat_test_failures++;                                                                                      \
        }                                                                                                              \
    }                                                                                                                  \
    while(0)

#endif /* MAAT_TEST_FRAMEWORK_H */
