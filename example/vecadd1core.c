#include "vecadd.h"

int main(int argc, char* argv[]) {

    if(argc < 5) {
        printf("Usage: %s num a.txt b.txt c.txt\n", argv[0]);
        return -1;
    }

    printf("Start: %s %s\n", argv[0], argv[1]);
    fflush(stdout);

    int sz = positive_count(argv[1], 1 << 26);
    int *a = (int*)malloc(sizeof(int) * sz);
    int *b = (int*)malloc(sizeof(int) * sz);
    int *c = (int*)malloc(sizeof(int) * sz);
    int *ic = (int*)malloc(sizeof(int) * sz);

    CHECK(a && b && c && ic);
    printf("Init...\n");
    fflush(stdout);

    load_array(argv[2], a, sz);
    load_array(argv[3], b, sz);
    load_array(argv[4], ic, sz);

    printf("Start...\n");
    fflush(stdout);

    for(int i = 0; i < sz; i++) {
        c[i] = a[i] + b[i];
    }

    check_array(c, ic, sz);

    free(a);
    free(b);
    free(c);
    free(ic);
    return 0;
}
