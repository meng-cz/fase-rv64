#include "check.h"
#include <pthread.h>
#include <stdint.h>
#include <stdatomic.h>

static pthread_barrier_t start;
static _Alignas(64) atomic_uint tickets;
static _Alignas(64) atomic_uint_fast64_t total = 0xfffffff0UL;
static unsigned *seen;
static int workers, rounds;

static void *worker(void *arg) {
    uintptr_t id = (uintptr_t)arg;
    int ret = pthread_barrier_wait(&start);
    CHECK(ret == 0 || ret == PTHREAD_BARRIER_SERIAL_THREAD);
    for (int i = 0; i < rounds; ++i) {
        // Each 32-bit AMO must return a distinct old value.
        unsigned ticket = atomic_fetch_add(&tickets, 1);
        CHECK(ticket < (unsigned)(workers * rounds));
        seen[id * rounds + i] = ticket;

        // Contend on a second cache line using a 64-bit LR/SC loop.
        uint_fast64_t old = atomic_load(&total);
        while (!atomic_compare_exchange_weak(&total, &old, old + id + 1)) {}
    }
    return arg;
}

int main(int argc, char **argv) {
    CHECK(argc == 3);
    workers = positive_count(argv[1], 32);
    rounds = positive_count(argv[2], 100000);
    unsigned n = workers * rounds;
    seen = calloc(n, sizeof(*seen));
    unsigned char *used = calloc(n, 1);
    CHECK(seen && used);
    pthread_t threads[32];
    CHECK(pthread_barrier_init(&start, NULL, workers) == 0);
    for (uintptr_t i = 0; i < workers; ++i)
        CHECK(pthread_create(&threads[i], NULL, worker, (void *)i) == 0);
    for (uintptr_t i = 0; i < workers; ++i) {
        void *result;
        CHECK(pthread_join(threads[i], &result) == 0 && (uintptr_t)result == i);
    }
    CHECK(pthread_barrier_destroy(&start) == 0);
    CHECK(tickets == n);
    CHECK(total == 0xfffffff0UL + (uint64_t)n * (workers + 1) / 2);
    for (unsigned i = 0; i < n; ++i) {
        CHECK(seen[i] < n && !used[seen[i]]);
        used[seen[i]] = 1;
    }
    printf("PASS atomic tickets=%u total=%lu\n", n, (unsigned long)total);
    free(used);
    free(seen);
    return 0;
}
