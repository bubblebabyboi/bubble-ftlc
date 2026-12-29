// types: i8 u8 i16 u16 i32 u32 i64 u64
#include "say.h"

#define TWO(name, value) APART T name(T a, T b) { return value; }
TWO(and, a & b) TWO(or, a | b) TWO(xor, a ^ b) TWO(without, a & ~b) TWO(or_not, a | ~b) TWO(same, ~(a ^ b)) TWO(not_and, ~(a & b)) TWO(not_or, ~(a | b))
TWO(merge, (a & 0xF0) | (b & 0x0F)) TWO(swapped, a ^ (a ^ b)) TWO(none, a & ~a) TWO(as_bool, !a + !!b)
APART T choose(T a, T b, T m) { return (a & m) | (b & ~m); }

#define CONSTANTS X(1) X(7) X(0x55) X(0x80) X(0xFF) X(0x100) X(0x7FF) X(0x800) X(0xFFF) X(0x1000) X(0xFF00) X(0xFFFF) X(0x10000) X(0x7FFFFFFF) X(0x80000000) X(0xFFFFFFFF) \
    X(0x100000000) X(0xFFFFFFFF00000000) X(0x00FF00FF00FF00FF) X(0x5555555555555555) X(0x7FFFFFFFFFFFFFFF) X(0x8000000000000000) X(0xFFFFFFFFFFFFF800) X(0xFFFFFFFFFFFFF7FF)
#define X(k) APART T and_##k(T a) { return a & (T)k; } APART T or_##k(T a) { return a | (T)k; } APART T xor_##k(T a) { return a ^ (T)k; } APART T without_##k(T a) { return a & (T)~k; } \
    APART int any_##k(T a) { return (a & (T)k) != 0; } APART int branch_##k(T a) { if (a & (T)k) return 5; return 9; } APART int every_##k(T a) { return (a & (T)k) == (T)k; }
CONSTANTS
#undef X

int main(void) {
    for (int i = 0; i < COUNT(edge); ++i)
        for (int j = 0; j < COUNT(edge); ++j) {
            T a = edge[i], b = edge[j];
            take(and(a, b)), take(or(a, b)), take(xor(a, b)), take(without(a, b)), take(or_not(a, b)), take(same(a, b)), take(not_and(a, b));
            take(not_or(a, b)), take(merge(a, b)), take(swapped(a, b)), take(none(a, b)), take(as_bool(a, b)), take(choose(a, b, a >> 1));
        }
    say("two numbers");
    for (int i = 0; i < COUNT(edge); ++i) {
        T a = edge[i];
#define X(k) take(and_##k(a)), take(or_##k(a)), take(xor_##k(a)), take(without_##k(a)), take(any_##k(a)), take(branch_##k(a)), take(every_##k(a));
        CONSTANTS
    }
    say("constants");
}
