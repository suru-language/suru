#ifndef SURU_TEST_H
#define SURU_TEST_H

#include <stdio.h>

#define SURU_CHECK(condition)                                                     \
    do {                                                                          \
        if (!(condition)) {                                                        \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__,     \
                    #condition);                                                   \
            return 1;                                                              \
        }                                                                         \
    } while (0)

#endif
