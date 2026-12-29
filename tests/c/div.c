// types: i8 u8 i16 u16 i32 u32 i64 u64
#include "say.h"

APART T over(T a, T b) { return a / b; }
APART T rest(T a, T b) { return a % b; }
APART T both(T a, T b) { return a / b * 3 + a % b; }

// 0 is not among them, and the smallest number divided by -1 does not fit.
#define CONSTANTS X(1) X(2) X(3) X(4) X(5) X(6) X(7) X(8) X(9) X(10) X(11) X(12) X(13) X(16) X(25) X(28) X(60) X(64) X(97) X(100) X(125) X(127)
#define MORE X(128) X(255) X(256) X(641) X(1000) X(1024) X(3600) X(10000) X(32767)
#define LARGE X(65536) X(65537) X(86400) X(1000000) X(1000000007) X(0x40000000) X(0x7FFFFFFF)
#define X(k) APART T by_##k(T a) { return a / (T)k; } APART T rest_##k(T a) { return a % (T)k; } APART int even_##k(T a) { return a % (T)k == 0; }
CONSTANTS MORE LARGE
#undef X
#define X(k) APART T by_minus_##k(T a) { return a / (T)-k; } APART T rest_minus_##k(T a) { return a % (T)-k; }
CONSTANTS
#undef X

int main(void) {
    const T least = SIGNED(T) ? (T)((u64)1 << (8 * sizeof(T) - 1)) : 0;
    for (int i = 0; i < COUNT(edge); ++i)
        for (int j = 0; j < COUNT(edge); ++j) {
            T a = edge[i], b = edge[j];
            if (!b || (SIGNED(T) && a == least && b == (T)-1)) continue;
            take(over(a, b)), take(rest(a, b)), take((u8)both((T)(a & 15), b));
        }
    say("two numbers");
    for (int i = 0; i < 3 * COUNT(edge); ++i) {
        T a = edge[i / 3] + i % 3 - 1;
#define X(k) take(by_##k(a)), take(rest_##k(a)), take(even_##k(a));
        CONSTANTS
        if (sizeof(T) > 1) { MORE }
        if (sizeof(T) > 2) { LARGE }
#undef X
#define X(k) if (a != least) take(by_minus_##k(a)), take(rest_minus_##k(a));
        CONSTANTS
    }
    say("constants");
}
