// types: i8 u8 i16 u16 i32 u32 i64 u64
#include "say.h"

#define ALL(op) \
    APART int op(T a, T b, T* r) { return __builtin_##op##_overflow(a, b, r); } \
    APART T op##_or(T a, T b) { T r; if (__builtin_##op##_overflow(a, b, &r)) return 77; return r; } \
    APART int op##_only(T a, T b) { T r; return __builtin_##op##_overflow(a, b, &r); } \
    APART int op##_to_int(T a, T b, int* r) { return __builtin_##op##_overflow(a, b, r); } \
    APART int op##_to_long(T a, T b, u64* r) { return __builtin_##op##_overflow(a, b, r); } \
    APART int op##_12(T a, T* r) { return __builtin_##op##_overflow(a, (T)12, r); }
ALL(add) ALL(sub) ALL(mul)
APART T limited(T a, T b) { return (T)(a + (u64)b) < a ? (T)-1 : (T)(a + (u64)b); }

int main(void) {
    for (int i = 0; i < COUNT(edge); ++i)
        for (int j = 0; j < COUNT(edge); ++j) {
            T a = edge[i], b = edge[j], r;
            int n;
            u64 m;
#define X(op) take(op(a, b, &r)), take(r), take(op##_or(a, b)), take(op##_only(a, b)), take(op##_to_int(a, b, &n)), take(n), take(op##_to_long(a, b, &m)), take(m), take(op##_12(a, &r)), take(r);
            X(add) X(sub) X(mul)
            take(limited(a, b));
        }
    say("overflow");
}
