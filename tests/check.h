/* Minimal test harness. */
#ifndef CHECK_H
#define CHECK_H

#include <stdio.h>
#include <string.h>

extern int g_checks, g_failures;

#define CHECK(cond) do { \
    ++g_checks; \
    if (!(cond)) { ++g_failures; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while (0)

#define CHECK_EQ(a, b) do { \
    long long a_ = (long long)(a), b_ = (long long)(b); \
    ++g_checks; \
    if (a_ != b_) { ++g_failures; printf("FAIL %s:%d: %s == %s (%lld vs %lld)\n", \
                                         __FILE__, __LINE__, #a, #b, a_, b_); } \
} while (0)

#define CHECK_STR(a, b) do { \
    const char *a_ = (a), *b_ = (b); \
    ++g_checks; \
    if (strcmp(a_, b_) != 0) { ++g_failures; printf("FAIL %s:%d: %s == \"%s\" (got \"%s\")\n", \
                                                    __FILE__, __LINE__, #a, b_, a_); } \
} while (0)

#endif
