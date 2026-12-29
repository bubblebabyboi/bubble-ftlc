// types: i32 u32 i64 u64 double
#include "say.h"

// Values that depend on a condition, which a compiler can make without a branch.
APART T zero_or(int c, T a) { return c ? a : 0; }
APART T or_zero(int c, T a) { return c ? 0 : a; }
APART T either(int c, T a, T b) { return c ? a : b; }
APART T one_or_two(int c) { return c ? 1 : 2; }
APART T numbers(int c) { return c ? 1000 : -1000; }
APART T plus_if(int c, T a, T b) { return c ? a + b : a; }
APART T minus_if(int c, T a, T b) { return c ? a - b : a; }
APART T times_if(int c, T a) { return c ? a * 2 : a; }
APART T if_less(T a, T b, T c, T d) { return a < b ? c : d; }
APART T if_same(T a, T b, T c, T d) { return a == b ? c : d; }
APART T if_zero(T a, T b) { return a ? b : 7; }
APART T two_ways(int c, int d, T a, T b, T e) { return c ? a : d ? b : e; }
APART T both(int c, int d, T a, T b) { return c && d ? a : b; }
APART T any(int c, int d, T a, T b) { return c || d ? a : b; }
APART void two_values(int c, T* p, T* q) { T a = *p, b = *q; if (c) { T t = a; a = b, b = t; } *p = a, *q = b; }
APART T clamp(T a, T low, T high) { if (a < low) a = low; if (a > high) a = high; return a; }
APART T count_if(const T* p, int n, T v) { T s = 0; for (int k = 0; k < n; ++k) if (p[k] > v) s += p[k]; return s; }
APART int position(const T* p, int n) { int best = 0; for (int k = 1; k < n; ++k) if (p[k] > p[best]) best = k; return best; }
APART T* pointer(int c, T* p, T* q) { return c ? p : q; }
APART T loaded(int c, const T* p) { return c ? *p : -1; }

int main(void) {
    for (int i = 0; i < 60; ++i) {
        int c = i & 1, d = i & 2;
        T a = i * 7 % 23, b = i * 5 % 19, e = i, f, g, row[6] = {a, b, e, 5, 9, 4};
        take(zero_or(c, a)), take(or_zero(c, a)), take(either(c, a, b)), take(one_or_two(c)), take((i64)numbers(c)), take(plus_if(d, a, b)), take((i64)minus_if(d, a, b)), take(times_if(c, a));
        take(if_less(a, b, e, 3)), take(if_same(a, b, e, 3)), take(if_zero(c, e)), take(two_ways(c, d, a, b, e)), take(both(c, d, a, b)), take(any(c, d, a, b));
        f = a, g = b, two_values(c, &f, &g), take(f), take(g), take(clamp(a, 5, 15)), take(count_if(row, 6, 6)), take(position(row, 6)), take(*pointer(c, &a, &b)), take((i64)loaded(c, c ? row : 0));
    }
    say("select");
}
