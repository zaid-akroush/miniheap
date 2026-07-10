#ifndef TEST_FRAMEWORK_H
#define TEST_FRAMEWORK_H

#include <stdio.h>

static int tests_run = 0;
static int tests_failed = 0;
static const char *current_test = NULL;

#define TEST(name) static void name(void)

#define RUN_TEST(name)                                                       \
    do {                                                                     \
        current_test = #name;                                                \
        tests_run++;                                                         \
        name();                                                              \
        printf("  ok  %s\n", #name);                                        \
    } while (0)

#define ASSERT_TRUE(cond)                                                    \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "FAIL %s: %s:%d: assertion failed: %s\n",        \
                    current_test, __FILE__, __LINE__, #cond);                \
            tests_failed++;                                                  \
            return;                                                          \
        }                                                                    \
    } while (0)

#define ASSERT_EQ_SIZE(a, b)                                                 \
    do {                                                                     \
        size_t _a = (size_t)(a), _b = (size_t)(b);                           \
        if (_a != _b) {                                                      \
            fprintf(stderr,                                                  \
                    "FAIL %s: %s:%d: expected %zu, got %zu (%s vs %s)\n",    \
                    current_test, __FILE__, __LINE__, _b, _a, #a, #b);       \
            tests_failed++;                                                  \
            return;                                                          \
        }                                                                    \
    } while (0)

#define TEST_SUMMARY()                                                       \
    do {                                                                     \
        printf("\n%d/%d tests passed\n", tests_run - tests_failed, tests_run); \
        if (tests_failed > 0) return 1;                                      \
    } while (0)

#endif /* TEST_FRAMEWORK_H */
