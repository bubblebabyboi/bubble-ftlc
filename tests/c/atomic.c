// types: i8 u8 i16 u16 i32 u32 i64 u64
#include "say.h"
#include <stdatomic.h>

typedef typeof(_Generic((T)0, i8: (u8)0, i16: (u16)0, i32: (u32)0, i64: (u64)0, default: (T)0)) U;
static struct { T before; _Atomic T at; T after; } a[3];
static T plain[5];

#define DO(name) APART T name(_Atomic T* p, T v) { return atomic_##name(p, v); } APART void name##_only(_Atomic T* p, T v) { atomic_##name##_explicit(p, v, memory_order_relaxed); }
#define EACH X(fetch_add) X(fetch_sub) X(fetch_and) X(fetch_or) X(fetch_xor) X(exchange)
#define X DO
EACH
#undef X
APART T get(_Atomic T* p) { return *p; }
APART void set(_Atomic T* p, T v) { *p = v; }
APART T plus(_Atomic T* p, T v) { return *p += v; }
APART T before(_Atomic T* p) { return --*p; }
APART T after(_Atomic T* p) { return (*p)++; }
APART T times(_Atomic T* p, T v) { return *p *= v; }
APART int swap(T* p, T* want, T v) { return __atomic_compare_exchange_n(p, want, v, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE); }
APART int swap_loop(T* p, T v) {
    T old = __atomic_load_n(p, __ATOMIC_RELAXED);
    int rounds = 0;
    while (!__atomic_compare_exchange_n(p, &old, (T)(old ^ v), 1, __ATOMIC_SEQ_CST, __ATOMIC_RELAXED))
        if (++rounds > 1000) return -1;
    return 1;
}
APART T add_get(T* p, T v) { return __atomic_add_fetch(p, v, __ATOMIC_RELEASE); }
APART T nand_get(T* p, T v) { return __atomic_nand_fetch(p, v, __ATOMIC_ACQUIRE); }
APART int once(char* p) { return __atomic_test_and_set(p, __ATOMIC_ACQUIRE); }

int main(void) {
    char flag = 0;
    for (int i = 0; i < COUNT(edge); ++i)
        for (int j = 0; j < COUNT(edge); ++j) {
            T v = edge[i], w = edge[j];
            _Atomic T* p = &a[1].at;
            set(p, v), a[1].before = 1, a[1].after = 2;
#define X(name) take(name(p, w)), take(get(p)), name##_only(p, v), take(get(p));
            EACH
            // Atomic arithmetic wraps, but C's own + on a number that is not atomic would not.
            if (!SIGNED(T)) take(plus(p, w)), take(before(p)), take(after(p));
            set(p, 5), take(times(p, 3)), take(get(p)), take(a[1].before + a[1].after);
            T* q = plain + 1 + i % 3;
            *q = v;
            T want = j & 1 ? v : w;
            take(swap(q, &want, w)), take(want), take(*q), take(swap_loop(q, w)), take(*q);
            if (FINE(add, *q, w)) take(add_get(q, w));
            take(nand_get(q, v)), take(plain[0] + plain[4]);
        }
    take(once(&flag)), take(once(&flag)), __atomic_clear(&flag, __ATOMIC_RELEASE), take(once(&flag));
    __atomic_thread_fence(__ATOMIC_SEQ_CST), __atomic_signal_fence(__ATOMIC_SEQ_CST);
    say("atomic");
}
