// Minimal test harness: no dependencies, one binary, non-zero exit on failure.
#pragma once

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

extern int kt_test_failures;
extern int kt_test_checks;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        kt_test_checks++;                                                              \
        if (!(cond)) {                                                                 \
            kt_test_failures++;                                                        \
            printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                   \
        }                                                                              \
    } while (0)

#define CHECK_EQ(a, b)                                                                 \
    do {                                                                               \
        kt_test_checks++;                                                              \
        long long _a = (long long)(a), _b = (long long)(b);                            \
        if (_a != _b) {                                                                \
            kt_test_failures++;                                                        \
            printf("  FAIL %s:%d: %s == %s (%lld vs %lld)\n", __FILE__, __LINE__, #a,  \
                   #b, _a, _b);                                                        \
        }                                                                              \
    } while (0)

#define CHECK_STR(a, b)                                                                \
    do {                                                                               \
        kt_test_checks++;                                                              \
        if (strcmp((a), (b)) != 0) {                                                   \
            kt_test_failures++;                                                        \
            printf("  FAIL %s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, (a), (b));  \
        }                                                                              \
    } while (0)

#define RUN(test)                                                                      \
    do {                                                                               \
        int _before = kt_test_failures;                                                \
        test();                                                                        \
        printf("%s %s\n", kt_test_failures == _before ? "ok  " : "FAIL", #test);       \
    } while (0)
