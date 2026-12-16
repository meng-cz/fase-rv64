#include "check.h"
#include <errno.h>
#include <linux/futex.h>
#include <pthread.h>
#include <stdatomic.h>
#include <sys/syscall.h>
#include <unistd.h>

static atomic_int turn;
static int payload, rounds;

static int wait_turn(int expected) {
    return syscall(SYS_futex, &turn, FUTEX_WAIT_PRIVATE, expected, NULL, NULL, 0);
}

static void exchange(int id) {
    for (int i = 0; i < rounds; ++i) {
        while (atomic_load_explicit(&turn, memory_order_acquire) != id) {
            int ret = wait_turn(1 - id);
            CHECK(ret == 0 || (ret == -1 && errno == EAGAIN));
        }
        CHECK(payload == 2 * i + id);
        ++payload;
        atomic_store_explicit(&turn, 1 - id, memory_order_release);
        long woken = syscall(SYS_futex, &turn, FUTEX_WAKE_PRIVATE, 1, NULL, NULL, 0);
        CHECK(woken == 0 || woken == 1);
    }
}

static void *peer(void *unused) {
    exchange(1);
    return NULL;
}

int main(int argc, char **argv) {
    CHECK(argc == 2);
    rounds = positive_count(argv[1], 100000);
    CHECK(wait_turn(1) == -1 && errno == EAGAIN);
    pthread_t thread;
    CHECK(pthread_create(&thread, NULL, peer, NULL) == 0);
    exchange(0);
    CHECK(pthread_join(thread, NULL) == 0);
    CHECK(payload == 2 * rounds && turn == 0);
    printf("PASS futex exchanges=%d\n", payload);
    return 0;
}
