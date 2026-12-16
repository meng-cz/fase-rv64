#include "check.h"
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

int main(int argc, char **argv) {
    CHECK(argc == 3);
    int children = positive_count(argv[1], 16);
    int pages = positive_count(argv[2], 128);
    size_t bytes = pages * 4096;
    int *shared = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    int *private = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHECK(shared != MAP_FAILED && private != MAP_FAILED);
    // Only the first shared page exists at fork. The others fault in the children.
    shared[0] = 42;
    for (int page = 0; page < pages; ++page)
        private[page * 1024] = page + 100;

    pid_t pids[16];
    for (int id = 0; id < children; ++id) {
        pid_t pid = fork();
        CHECK(pid >= 0);
        if (pid == 0) {
            CHECK(shared[0] == 42);
            int *scratch = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
            CHECK(scratch != MAP_FAILED);
            scratch[0] = id + 1;
            for (int page = 0; page < pages; ++page) {
                int base = page * 1024;
                CHECK(private[base] == page + 100);
                private[base] += scratch[0];
                shared[base + 1 + id] = private[base];
            }
            CHECK(munmap(scratch, 4096) == 0);
            _exit(17 + id);
        }
        pids[id] = pid;
    }

    for (int id = children - 1; id >= 0; --id) {
        int status = -1;
        CHECK(waitpid(pids[id], &status, 0) == pids[id]);
        CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 17 + id);
    }
    for (int page = 0; page < pages; ++page) {
        int base = page * 1024;
        CHECK(private[base] == page + 100);
        for (int id = 0; id < children; ++id)
            CHECK(shared[base + 1 + id] == page + 101 + id);
    }
    CHECK(munmap(shared, bytes) == 0);
    CHECK(munmap(private, bytes) == 0);
    printf("PASS fork children=%d pages=%d\n", children, pages);
    return 0;
}
