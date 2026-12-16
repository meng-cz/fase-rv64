#include "check.h"
#include <pthread.h>
#include <stdint.h>

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static unsigned current;
static int rounds;

static void *thread_func(void *arg) {
    int id = (uintptr_t)arg;
    for (int i = 0; i < rounds; ++i) {
        CHECK(pthread_mutex_lock(&mutex) == 0);
        printf("Thread %d: %u\n", id, current++);
        CHECK(pthread_mutex_unlock(&mutex) == 0);
    }
    return NULL;
}

int main(int argc, char **argv) {
    CHECK(argc == 2 || argc == 3);
    CHECK(setvbuf(stdout, NULL, _IOLBF, 0) == 0);
    int count = positive_count(argv[1], 128);
    rounds = argc == 3 ? positive_count(argv[2], 100000) : 10;
    pthread_t threads[128];
    for (uintptr_t i = 0; i < count; ++i)
        CHECK(pthread_create(&threads[i], NULL, thread_func, (void *)i) == 0);
    for (int i = 0; i < count; ++i)
        CHECK(pthread_join(threads[i], NULL) == 0);
    CHECK(pthread_mutex_destroy(&mutex) == 0);
    CHECK(current == (unsigned)(count * rounds));
    printf("PASS mutex count=%u\n", current);
    return 0;
}
