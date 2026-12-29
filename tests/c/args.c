// types: i8 u8 i16 u16 i32 u32 i64 u64 float double
#include "say.h"

APART u64 many(T a, T b, T c, T d, T e, T f, T g, T h, T i, T j, T k, T l) {
    return (i64)a + 2 * (i64)b + 3 * (i64)c + 4 * (i64)d + 5 * (i64)e + 6 * (i64)f + 7 * (i64)g + 8 * (i64)h + 9 * (i64)i + 10 * (i64)j + 11 * (i64)k + 12 * (i64)l;
}
APART u64 mixed(T a, double b, i8 c, float d, T e, u64 f, double g, T h, i16 i, float j, T k, T l, double m, double n, double o, double p, float q, double r, T s, u32 t, T u) {
    return (i64)a + 2 * (i64)b + 3 * c + 4 * (i64)d + 5 * (i64)e + 6 * f + 7 * (i64)g + 8 * (i64)h + 9 * i + 10 * (i64)j + 11 * (i64)k + 12 * (i64)l + 13 * (i64)m + 14 * (i64)n
        + 15 * (i64)o + 16 * (i64)p + 17 * (i64)q + 18 * (i64)r + 19 * (i64)s + 20 * (u64)t + 21 * (i64)u;
}
APART T last(T a, T b, T c, T d, T e, T f, T g, T h, T i, T j) { return j; }
APART T turn(int n, T a, T b, T c) { return n ? turn(n - 1, c, a, b) : a; }
APART u64 pass_on(T a, T b, T c, T d, T e, T f, T g, T h, T i, T j) { return many(j, i, h, g, f, e, d, c, b, a, 1, 2) + many(b, a, c, d, e, f, g, h, j, i, a, b); }
APART void out(T a, T b, T* p, T* q, T c, T d, T e, T f, T g, T* r) { *p = a, *q = b, *r = g; }
APART T back(T v) { return v; }
APART T narrow(i64 v) { return (T)(i8)v; }

int main(void) {
    for (int n = 0; n < COUNT(edge); ++n) {
        T v[12], x, y, z;
        for (int k = 0; k < 12; ++k) v[k] = (T)0.5 ? (T)(i8)edge[(n + k) % COUNT(edge)] : (T)(i32)edge[(n + k) % COUNT(edge)];
        take(many(v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9], v[10], v[11]));
        take(mixed(v[0], n * 1.5, n, 2.5f, v[2], edge[n], -7.5, v[3], -n, 9, v[4], v[5], 1, 2, 3, 4, 5, 6, v[6], edge[n], v[7]));
        take((i64)last(1, 2, 3, 4, 5, 6, 7, 8, 9, v[n % 12])), take((i64)turn(n, v[0], v[1], v[2]));
        take(pass_on(v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9]));
        out(v[0], v[1], &x, &y, 3, 4, 5, 6, v[2], &z), take((i64)x), take((i64)y), take((i64)z);
        take((i64)back(v[3]) + (i64)back(v[4]) * 3), take((i64)narrow(edge[n]));
    }
    say("arguments");
}
