#pragma once

#include <stdio.h>
#include <stdlib.h>

// Keep calls such as pthread_create and fgets active in release builds.
#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

static inline int positive_count(const char *text, int limit) {
    char *end;
    long value = strtol(text, &end, 10);
    CHECK(*end == '\0' && value > 0 && value <= limit);
    return (int)value;
}
