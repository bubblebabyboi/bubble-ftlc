// types: i8 u8 i16 u16 i32 u32 i64 u64
#include "say.h"

APART T times(T a, T b) { return a * b; }
APART T square_plus(T a, T b, T c) { return a * b + c; }
APART i64 wide(i32 a, i32 b) { return (i64)a * b; }
APART u64 wide_u(u32 a, u32 b) { return (u64)a * b; }
APART i64 high(i64 a, i64 b) { return (__int128)a * b >> 64; }
APART u64 high_u(u64 a, u64 b) { return (unsigned __int128)a * b >> 64; }

#define CONSTANTS X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7) X(9) X(10) X(12) X(15) X(17) X(24) X(25) X(31) X(33) X(37) X(60) X(63) X(64) X(65) X(72) X(100) X(255) X(256) X(1000) X(1024) X(4097) X(65535) X(65537) X(1000003) X(0x7FFFFFFF)
#define X(k) APART T by_##k(T a) { return a * (T)k; } APART T by_minus_##k(T a) { return a * -(T)k; }
CONSTANTS
#undef X

int main(void) {
    for (int i = 0; i < COUNT(edge); ++i)
        for (int j = 0; j < COUNT(edge); ++j) {
            T a = edge[i], b = edge[j];
            if (FINE(mul, a, b)) take(times(a, b));
            if (FINE(mul, a, b) && FINE(add, a * b, a)) take(square_plus(a, b, a));
            take(wide(edge[i], edge[j])), take(wide_u(edge[i], edge[j])), take(high(edge[i], edge[j])), take(high_u(edge[i], edge[j]));
        }
    say("two numbers");
    for (int i = 0; i < COUNT(edge); ++i) {
        T a = edge[i];
#define X(k) if (FINE(mul, a, (T)k)) take(by_##k(a)); if (FINE(mul, a, -(T)k)) take(by_minus_##k(a));
        CONSTANTS
    }
    say("constants");
}
