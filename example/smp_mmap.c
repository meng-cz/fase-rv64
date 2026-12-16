#include "check.h"
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <sys/mman.h>
#include <unistd.h>

// Process two pages of a scratch file, leaving its first page untouched.
enum { WORDS = 2048 };
static uint32_t *shared, *original;
static int workers;

static void *update(void *arg) {
    int id = (uintptr_t)arg;
    for (int i = id; i < WORDS; i += workers) {
        CHECK(shared[i] == original[i]);
        shared[i] += i + 1;
    }
    return NULL;
}

int main(int argc, char **argv) {
    CHECK(argc == 3);
    workers = positive_count(argv[1], 32);
    int fd = open(argv[2], O_RDWR);
    CHECK(fd >= 0);
    size_t bytes = WORDS * sizeof(*shared);
    original = malloc(bytes);
    CHECK(original);
    CHECK(lseek(fd, 4096, SEEK_SET) == 4096);
    CHECK(read(fd, original, bytes) == (ssize_t)bytes);
    shared = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 4096);
    CHECK(shared != MAP_FAILED);

    pthread_t threads[32];
    for (uintptr_t i = 0; i < workers; ++i)
        CHECK(pthread_create(&threads[i], NULL, update, (void *)i) == 0);
    for (int i = 0; i < workers; ++i)
        CHECK(pthread_join(threads[i], NULL) == 0);
    for (int i = 0; i < WORDS; ++i)
        CHECK(shared[i] == original[i] + i + 1);
    CHECK(munmap(shared, bytes) == 0);
    CHECK(close(fd) == 0);
    free(original);
    printf("PASS mmap workers=%d words=%d\n", workers, WORDS);
    return 0;
}
