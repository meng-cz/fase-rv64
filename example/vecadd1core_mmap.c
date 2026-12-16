#include "vecadd.h"
#include <fcntl.h>

#include <sys/mman.h>

int main(int argc, char* argv[]) {

    if(argc < 5) {
        printf("Usage: %s num a.bin b.bin c.bin\n", argv[0]);
        return -1;
    }

    printf("Start: %s %s\n", argv[0], argv[1]);
    fflush(stdout);

    int sz = positive_count(argv[1], 1 << 26);
    int *c = (int*)malloc(sizeof(int) * sz);

    CHECK(c);
    printf("Init...\n");
    fflush(stdout);

    FILE *fpa = fopen(argv[2], "r");
    CHECK(fpa);
    int *a = (int*) mmap (0, sz * sizeof(int), PROT_READ, MAP_PRIVATE, fileno(fpa), 0);
    CHECK(a != MAP_FAILED);
    fclose(fpa);
    FILE *fpb = fopen(argv[3], "r");
    CHECK(fpb);
    int *b = (int*) mmap (0, sz * sizeof(int), PROT_READ, MAP_PRIVATE, fileno(fpb), 0);
    CHECK(b != MAP_FAILED);
    fclose(fpb);
    FILE *fpc = fopen(argv[4], "r");
    CHECK(fpc);
    int *ic = (int*) mmap (0, sz * sizeof(int), PROT_READ, MAP_PRIVATE, fileno(fpc), 0);
    CHECK(ic != MAP_FAILED);
    fclose(fpc);

    printf("Start...\n");
    fflush(stdout);

    for(int i = 0; i < sz; i++) {
        c[i] = a[i] + b[i];
    }

    check_array(c, ic, sz);

    munmap(a, sz * sizeof(int));
    munmap(b, sz * sizeof(int));
    munmap(ic, sz * sizeof(int));
    free(c);

    return 0;
}
