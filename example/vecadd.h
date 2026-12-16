#pragma once

#include "check.h"

static inline void load_array(const char *filename, int *buf, int num) {
    FILE *fp = fopen(filename, "r");
    CHECK(fp);
    char line[256];
    for (int i = 0; i < num; ++i) {
        CHECK(fgets(line, sizeof(line), fp));
        buf[i] = atoi(line);
    }
    CHECK(fclose(fp) == 0);
}

static inline void check_array(const int *actual, const int *expected, int size) {
    for (int i = 0; i < size; ++i) {
        if (actual[i] != expected[i]) {
            fprintf(stderr, "FAIL index %d: expected %d, got %d\n", i, expected[i], actual[i]);
            exit(EXIT_FAILURE);
        }
    }
    printf("Success!! checked=%d\n", size);
}
