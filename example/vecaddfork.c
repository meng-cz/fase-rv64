#include "vecadd.h"
#include <unistd.h>
#include <sys/mman.h>
#include <sys/wait.h>

int main(int argc, char* argv[]) {

    if(argc < 6) {
        printf("Usage: %s thnum num a.txt b.txt c.txt\n", argv[0]);
        return -1;
    }

    int tn = positive_count(argv[1], 128);
    int sz = positive_count(argv[2], 1 << 26);

    int *a = (int*)mmap(0, sizeof(int) * sz, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    int *b = (int*)mmap(0, sizeof(int) * sz, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    int *c = (int*)mmap(0, sizeof(int) * sz, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    int *ic = (int*)malloc(sizeof(int) * sz);

    CHECK(a != MAP_FAILED && b != MAP_FAILED && c != MAP_FAILED && ic);
    printf("Init...\n");
    fflush(stdout);

    load_array(argv[3], a, sz);
    load_array(argv[4], b, sz);
    load_array(argv[5], ic, sz);

    printf("Start...\n");
    fflush(stdout);

    pid_t pids[128];
    for (int i = 0; i < tn; ++i) {
        pid_t pid = fork();
        CHECK(pid >= 0);
        if (pid == 0) {
            int begin = (long)sz * i / tn;
            int end = (long)sz * (i + 1) / tn;
            for (int j = begin; j < end; ++j)
                c[j] = a[j] + b[j];
            _exit(0);
        }
        pids[i] = pid;
    }

    for (int i = 0; i < tn; ++i) {
        int status;
        CHECK(waitpid(pids[i], &status, 0) == pids[i]);
        CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    }

    check_array(c, ic, sz);

    free(ic);
    munmap(a, sizeof(int) * sz);
    munmap(b, sizeof(int) * sz);
    munmap(c, sizeof(int) * sz);

    return 0;
}
