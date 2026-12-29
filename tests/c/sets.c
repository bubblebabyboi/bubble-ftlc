// types: int unsigned i64 u64
// One of several values, one bit of a word, and the smaller or larger of a value and a constant.
#include "say.h"

APART int space(T c) { return c == ' ' || c == '\n' || c == '\t' || c == '\r' || c == '\f'; }
APART int mark(T c) { return c == '!' || c == '#' || c == '%' || c == '~' || c == '^' || c == '\\' || c == '&' || c == '|'; }
APART int high(T c) { return c == 100 || c == 103 || c == 107 || c == 111 || c == 140; }
APART int branch(T c) { if (c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u') return write(-1, "", 0) + 7; return 9; }
APART int third(T c) { return c >> 3 & 1; }
APART int top(T c) { return c >> (8 * sizeof(T) - 1) & 1; }
APART int bit(T c, int n) { return c >> n & 1; }
APART int bit_20(T c) { if (c & 0x100000) return write(-1, "", 0) + 7; return 9; }
APART int bit_31(T c) { return (c & 0x80000000) == 0; }
APART int twice(T c) { T t = c & 0x4000; return (t ? 3 : 4) + (int)(t >> 7); }
APART T least(T c) { return c < 100 ? c : 100; }
APART T most(T c) { return c > 100 ? c : 100; }
APART u64 least_wide(T c) { u64 v = (u32)c; return v < 100 ? v : 100; }
APART u64 most_wide(T c) { u64 v = (u32)c; return v > 100 ? v : 100; }
APART u64 masks(u64 a, u64 b) { return (a & 0xFF00FF00FF00FF00) >> 8 | (b & 0xFF00FF00FF00FF00) | (a & 0xFFFFFFFFFFFFF); }

int main(void) {
    for (T c = 0; c < 300; ++c) take(space(c)), take(mark(c)), take(high(c)), take(branch(c));
    say("sets");
    for (int i = 0; i < COUNT(edge); ++i) {
        T c = (T)edge[i];
        take(space(c)), take(mark(c)), take(high(c)), take(branch(c)), take(third(c)), take(top(c)), take(bit_20(c)), take(bit_31(c)), take(twice(c));
        for (int n = 0; n < 8 * sizeof(T); n += 5) take(bit(c, n));
        take(least(c)), take(most(c)), take(least_wide(c)), take(most_wide(c)), take(masks(edge[i], c));
    }
    say("bits");
}
