#include "check.h"
#include <pthread.h>
#include <stdint.h>
#include <string.h>

// Double buffering keeps reads and writes disjoint during each time step.
enum { N = 257 };
static double grid[2][N + 2];
static int workers, steps;
static pthread_barrier_t barrier;
static _Thread_local volatile int completed;

static void *worker(void *arg) {
    int id = (uintptr_t)arg;
    int begin = 1 + N * id / workers;
    int end = 1 + N * (id + 1) / workers;
    CHECK(completed == 0);
    for (int t = 0; t < steps; ++t) {
        double *in = grid[t % 2], *out = grid[1 - t % 2];
        for (int i = begin; i < end; ++i)
            out[i] = (in[i - 1] + 2 * in[i] + in[i + 1]) * 0.25;
        ++completed;
        int ret = pthread_barrier_wait(&barrier);
        CHECK(ret == 0 || ret == PTHREAD_BARRIER_SERIAL_THREAD);
    }
    return (void *)(uintptr_t)completed;
}

int main(int argc, char **argv) {
    CHECK(argc == 3);
    workers = positive_count(argv[1], 32);
    steps = positive_count(argv[2], 10000);
    // Compute a serial reference with the same zero boundary conditions.
    double reference[2][N + 2] = {0};
    for (int i = 1; i <= N; ++i)
        reference[0][i] = grid[0][i] = (i * 37) % 101 - 50;
    pthread_t threads[32];
    CHECK(pthread_barrier_init(&barrier, NULL, workers) == 0);
    for (uintptr_t i = 0; i < workers; ++i)
        CHECK(pthread_create(&threads[i], NULL, worker, (void *)i) == 0);
    for (int i = 0; i < workers; ++i) {
        void *result;
        CHECK(pthread_join(threads[i], &result) == 0 && (uintptr_t)result == steps);
    }
    CHECK(completed == 0);
    CHECK(pthread_barrier_destroy(&barrier) == 0);
    for (int t = 0; t < steps; ++t) {
        double *in = reference[t % 2], *out = reference[1 - t % 2];
        for (int i = 1; i <= N; ++i)
            out[i] = (in[i - 1] + 2 * in[i] + in[i + 1]) * 0.25;
    }
    uint64_t checksum = 0;
    for (int i = 1; i <= N; ++i) {
        CHECK(grid[steps % 2][i] == reference[steps % 2][i]);
        uint64_t bits;
        memcpy(&bits, &grid[steps % 2][i], sizeof(bits));
        checksum = checksum * 31 + bits;
    }
    printf("PASS stencil workers=%d steps=%d checksum=%016lx\n",
           workers, steps, (unsigned long)checksum);
    return 0;
}
