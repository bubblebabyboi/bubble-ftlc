// types: i8 u8 i16 u16 i32 u32 i64 u64
#include "say.h"

typedef typeof(_Generic((T)0, i8: (u8)0, i16: (u16)0, i32: (u32)0, i64: (u64)0, default: (T)0)) U;
enum { BITS = 8 * sizeof(T) };

APART T left(U a, int n) { return a << n; }
APART T right(T a, int n) { return a >> n; }
APART T right_long(T a, u64 n) { return a >> n; }
APART T left_wrapped(U a, unsigned n) { return a << (n & (BITS - 1)); }
APART T right_wrapped(T a, unsigned n) { return a >> (n & (BITS - 1)); }
APART T turn_left(U a, unsigned n) { return a << (n & (BITS - 1)) | a >> (-n & (BITS - 1)); }
APART T turn_right(U a, unsigned n) { return a >> (n & (BITS - 1)) | a << (-n & (BITS - 1)); }
APART T top_first(T a, int n) { return a >> (BITS - 1 - n); }
APART u64 bit(int n) { return (u64)1 << n; }
APART u64 low_bits(int n) { return ((u64)1 << n) - 1; }

#define CONSTANTS X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7)
#define MORE X(8) X(9) X(12) X(15)
#define LARGE X(16) X(17) X(24) X(31)
#define X(k) APART T left_##k(U a) { return a << k; } APART T right_##k(T a) { return a >> k; } APART T turn_##k(U a) { return a << k | a >> (BITS - k) % BITS; } \
    APART T middle_##k(U a) { return (U)(a << k) >> 3; } APART T part_##k(U a) { return a >> k & 31; } APART T sum_##k(U a, U b) { return a + (b << k); }
CONSTANTS MORE LARGE
#undef X

int main(void) {
    for (int i = 0; i < COUNT(edge); ++i)
        for (int n = 0; n < BITS; ++n) {
            T a = edge[i];
            if (BITS >= 32 || n < 16) take(left(a, n));
            take(right(a, n)), take(right_long(a, n)), take(top_first(a, n)), take(bit(n)), take(low_bits(n));
            take(left_wrapped(a, n + BITS)), take(right_wrapped(a, n + BITS)), take(turn_left(a, n)), take(turn_right(a, n));
        }
    say("by a number");
    for (int i = 0; i < COUNT(edge); ++i) {
        T a = edge[i];
#define X(k) take(left_##k(a)), take(right_##k(a)), take(turn_##k(a)), take(middle_##k(a)), take(part_##k(a)), take(sum_##k(a, 3 * i));
        CONSTANTS
        if (BITS > 8) { MORE }
        if (BITS > 16) { LARGE }
    }
    say("by a constant");
}
