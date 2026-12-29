#include "say.h"
#include <pthread.h>
#include <stdatomic.h>

enum { THREADS = 4, ROUNDS = 2000 };
static atomic_int total;
static _Atomic u8 small;
static int guarded, turn;
static unsigned stops[THREADS];
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t moved = PTHREAD_COND_INITIALIZER;
static _Thread_local int mine = 5;
static pthread_once_t once = PTHREAD_ONCE_INIT;
static int begun;
static void begin(void) { ++begun; }

static void* work(void* p) {
    int me = (int)(size_t)p;
    pthread_once(&once, begin);
    for (int k = 0; k < ROUNDS; ++k) {
        ++total, atomic_fetch_add_explicit(&small, 3, memory_order_relaxed), ++mine;
        pthread_mutex_lock(&lock), ++guarded, pthread_mutex_unlock(&lock);
    }
    for (int k = 0; k < 20; ++k) { // one after the other
        pthread_mutex_lock(&lock);
        while (turn % THREADS != me) pthread_cond_wait(&moved, &lock);
        stops[me] = stops[me] * 3 + turn++;
        pthread_cond_broadcast(&moved), pthread_mutex_unlock(&lock);
    }
    return (void*)(size_t)(mine + me);
}

int main(void) {
    pthread_t t[THREADS];
    void* result;
    for (int k = 0; k < THREADS; ++k) if (pthread_create(t + k, 0, work, (void*)(size_t)k)) return 1;
    for (int k = 0; k < THREADS; ++k) pthread_join(t[k], &result), take((size_t)result);
    take(total), take(small), take(guarded), take(turn), take(mine), take(begun);
    for (int k = 0; k < THREADS; ++k) take(stops[k]);
    say("threads");
}
