// types: i8 u8 i16 u16 i32 u32 i64 u64
#include "say.h"

#define ALL(name, op) \
    APART int name(T a, T b) { return a op b; } \
    APART int name##_branch(T a, T b) { if (a op b) return write(-1, "", 0) + 7; return 4; } \
    APART T name##_choose(T a, T b, T c, T d) { return a op b ? c : d; } \
    APART T name##_or_zero(T a, T b, T c) { return a op b ? c : 0; } \
    APART int name##_zero(T a) { return a op 0; } \
    APART int name##_one(T a) { return a op 1; } \
    APART int name##_minus_one(T a) { return a op (T)-1; } \
    APART int name##_100(T a) { return a op 100; } \
    APART int name##_2047(T a) { return a op 2047; } \
    APART int name##_2048(T a) { return a op 2048; } \
    APART int name##_large(T a) { return a op 0x7FFFF000; } \
    APART int name##_branch_zero(T a) { if (a op 0) return write(-1, "", 0) + 8; return 6; }
#define EACH(X) X(equal) X(unequal) X(less) X(at_most) X(more) X(at_least)
ALL(equal, ==) ALL(unequal, !=) ALL(less, <) ALL(at_most, <=) ALL(more, >) ALL(at_least, >=)

APART T smaller(T a, T b) { return a < b ? a : b; }
APART T larger(T a, T b) { return a > b ? a : b; }
APART T between(T a) { return a < 10 ? 10 : a > 100 ? 100 : a; }
APART int inside(T a) { return a >= 'a' && a <= 'z'; }
APART int order(T a, T b) { return (a > b) - (a < b); }
APART T size(T a) { return a < 0 ? -a : a; }
APART int both(T a, T b, T c) { return a < b && b < c; }
APART int either(T a, T b, T c) { return a < b || b == c; }
APART T one_more(T a, T b, T c) { return a < b ? c + 1 : c; }

int main(void) {
    for (int i = 0; i < COUNT(edge); ++i)
        for (int j = 0; j < COUNT(edge); ++j) {
            T a = edge[i], b = edge[j], c = edge[(i + j) % COUNT(edge)];
#define X(name) take(name(a, b)), take(name##_branch(a, b)), take(name##_choose(a, b, 11, c)), take(name##_or_zero(a, b, c));
            EACH(X)
            take(smaller(a, b)), take(larger(a, b)), take(order(a, b)), take(both(a, b, c)), take(either(a, b, c)), take(one_more(a, b, 55));
        }
    say("two numbers");
    for (int i = 0; i < COUNT(edge); ++i) {
        T a = edge[i];
#undef X
#define X(name) take(name##_zero(a)), take(name##_one(a)), take(name##_minus_one(a)), take(name##_100(a)), take(name##_2047(a)), take(name##_2048(a)), take(name##_large(a)), take(name##_branch_zero(a));
        EACH(X)
        take(between(a)), take(inside(a));
        if (FINE(sub, (T)0, a)) take(size(a));
    }
    say("constants");
}
