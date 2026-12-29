// types: i8 u8 i16 u16 i32 u32 i64 u64
#include "say.h"

APART T plus(T a, T b) { return a + b; }
APART T minus(T a, T b) { return a - b; }
APART T three(T a, T b, T c) { return a - b + c; }
APART T negate(T a) { return -a; }
APART void in_place(T* p, T b) { *p += b, *p -= 3, ++*p, (*p)--; }

#define CONSTANTS X(1) X(2) X(31) X(127) X(128) X(255) X(2047) X(2048) X(2049) X(4094) X(4095) X(4096) X(65535) X(0x12345) X(0x7FFFF000) X(0x7FFFFFFF)
#define X(k) APART T plus_##k(T a) { return a + (T)k; } APART T minus_##k(T a) { return a - (T)k; } APART T from_##k(T a) { return (T)k - a; }
CONSTANTS
#undef X

int main(void) {
    for (int i = 0; i < COUNT(edge); ++i)
        for (int j = 0; j < COUNT(edge); ++j) {
            T a = edge[i], b = edge[j], c = b;
            if (FINE(add, a, b)) take(plus(a, b));
            if (FINE(sub, a, b)) take(minus(a, b)), take(three(a, b, c));
            if (a > 5 && a < 100 && b > 5 && b < 100) in_place(&a, b), take(a);
        }
    say("two numbers");
    for (int i = 0; i < COUNT(edge); ++i) {
        T a = edge[i];
        if (FINE(sub, (T)0, a)) take(negate(a));
#define X(k) if (FINE(add, a, (T)k)) take(plus_##k(a)); if (FINE(sub, a, (T)k)) take(minus_##k(a)); if (FINE(sub, (T)k, a)) take(from_##k(a));
        CONSTANTS
    }
    say("constants");
}
