#ifndef OHL_TEST_H
#define OHL_TEST_H

#include <stdio.h>

extern unsigned long ohl_checks;
extern unsigned long ohl_failures;

#define OHL_CHECK(cond, ...)                                             \
    do {                                                                 \
        ohl_checks++;                                                    \
        if (!(cond)) {                                                   \
            ohl_failures++;                                              \
            fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__);         \
            fprintf(stderr, __VA_ARGS__);                                \
            fputc('\n', stderr);                                         \
        }                                                                \
    } while (0)

#define OHL_EQ(got, want, label) \
    OHL_CHECK((got) == (want), "%s: got %d, want %d", (label), (int)(got), (int)(want))

#endif
