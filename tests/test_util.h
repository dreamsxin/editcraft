/* A minimal check framework for the EditCraft unit tests. */
#ifndef EC_TEST_UTIL_H
#define EC_TEST_UTIL_H

#include <stdio.h>
#include <string.h>

static int ec_test_failures;

#define CHECK(cond) do { \
    if (!(cond)) { ec_test_failures++; fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); } \
} while (0)

#define CHECK_STR(got, want) do { \
    const char *g_ = (got), *w_ = (want); \
    if (!g_ || strcmp(g_, w_) != 0) { \
        ec_test_failures++; \
        fprintf(stderr, "%s:%d: CHECK_STR failed: got \"%s\", want \"%s\"\n", __FILE__, __LINE__, g_ ? g_ : "(null)", w_); \
    } \
} while (0)

#define TEST_RESULT(name) (fprintf(stderr, "%s: %s (%d failure%s)\n", (name), ec_test_failures ? "FAILED" : "ok", \
                                 ec_test_failures, ec_test_failures == 1 ? "" : "s"), ec_test_failures ? 1 : 0)

/* a small deterministic generator, so a failing run can be repeated */
static unsigned int ec_test_seed = 12345u;
static unsigned int ec_test_rand(void) {
    ec_test_seed = ec_test_seed * 1103515245u + 12345u;
    return ec_test_seed >> 8;
}
static unsigned int ec_test_range(unsigned int n) { return n ? ec_test_rand() % n : 0; }

/* Call first in main. Under the MSVC debug runtime a damaged heap or a bad
 * parameter would otherwise raise a dialog box and the test would seem to
 * hang; this sends the report to stderr instead and reports leaks when the
 * process ends. (The debug heap already checks a block's guard bytes when it
 * is freed; checking the whole heap on every allocation makes the randomised
 * tests a hundred times slower.) */
#if defined(_MSC_VER) && defined(_DEBUG)
#include <crtdbg.h>
static void ec_test_start(void) {
    _CrtSetReportMode(_CRT_WARN, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_WARN, _CRTDBG_FILE_STDERR);
    _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
    _CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF);
}
#else
static void ec_test_start(void) {}
#endif

#endif
