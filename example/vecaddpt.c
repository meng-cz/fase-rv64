#include "vecadd.h"
#include <pthread.h>

struct ThreadParam {
    int *a, *b, *c;
    int sz;
};

void *thread_func(void *param) {
    struct ThreadParam *p = (struct ThreadParam*)param;
    
    for(int i = 0; i < p->sz; i++) {
        p->c[i] = p->a[i] + p->b[i];
    }

    return 0;
}

#define CEIL_DIV(x,y) (((x) + (y) - 1) / (y))

int main(int argc, char* argv[]) {

    if(argc < 6) {
        printf("Usage: %s thnum num a.txt b.txt c.txt\n", argv[0]);
        return -1;
    }

    int tn = positive_count(argv[1], 128);
    int sz = positive_count(argv[2], 1 << 26);
    int *a = (int*)malloc(sizeof(int) * sz);
    int *b = (int*)malloc(sizeof(int) * sz);
    int *c = (int*)malloc(sizeof(int) * sz);
    int *ic = (int*)malloc(sizeof(int) * sz);

    CHECK(a && b && c && ic);
    printf("Init...\n");
    fflush(stdout);

    load_array(argv[3], a, sz);
    load_array(argv[4], b, sz);
    load_array(argv[5], ic, sz);

    printf("Start...\n");
    fflush(stdout);

    pthread_t *ths = (pthread_t*)malloc(sizeof(pthread_t) * tn);
    struct ThreadParam *tp = (struct ThreadParam *)malloc(sizeof(struct ThreadParam) * tn);

    CHECK(ths && tp);
    int cur = 0;
    int step = CEIL_DIV(sz, tn);
    for(int i = 0; i < tn; i++) {
        if(cur + step > sz) step = sz - cur;
        tp[i].a = a + cur;
        tp[i].b = b + cur;
        tp[i].c = c + cur;
        tp[i].sz = step;
        cur += step;
        CHECK(0 == pthread_create(ths + i, 0, thread_func, tp + i));
    }
    
    for(int i = 0; i < tn; i++) {
        CHECK(0 == pthread_join(ths[i], 0));
    }

    check_array(c, ic, sz);

    free(ths);
    free(tp);
    free(a);
    free(b);
    free(c);
    free(ic);

    return 0;
}
