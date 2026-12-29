// types: i8 u8 i16 u16 i32 u32 i64 u64
#include "say.h"

typedef typeof(_Generic((T)0, i8: (u8)0, i16: (u16)0, i32: (u32)0, i64: (u64)0, default: (T)0)) U;
static T a[203], b[203], c[203];

APART T sum(const T* p, int n) { U s = 0; for (int k = 0; k < n; ++k) s += (U)p[k]; return s; }
APART u64 wide_sum(const T* p, int n) { u64 s = 0; for (int k = 0; k < n; ++k) s += p[k]; return s; }
APART u64 dot(const T* p, const T* q, int n) { u64 s = 0; for (int k = 0; k < n; ++k) s += (u64)p[k] * q[k]; return s; }
APART void combine(T* restrict r, const T* p, const T* q, int n) { for (int k = 0; k < n; ++k) r[k] = (U)p[k] + (U)q[k]; }
APART void overlap(T* p, int n) { for (int k = 1; k < n; ++k) p[k] = (U)p[k] + (U)p[k - 1]; }
APART void backwards(T* p, int n) { for (int k = 0; k < n / 2; ++k) { T t = p[k]; p[k] = p[n - 1 - k], p[n - 1 - k] = t; } }
APART int find(const T* p, int n, T v) { for (int k = 0; k < n; ++k) if (p[k] == v) return k; return -1; }
APART int count(const T* p, int n, T v) { int c = 0; while (n--) c += *p++ > v; return c; }
APART T most(const T* p, int n) { T m = p[0]; for (int k = 1; k < n; ++k) if (p[k] > m) m = p[k]; return m; }
APART T least(const T* p, int n) { T m = p[0]; for (int k = 1; k < n; ++k) m = p[k] < m ? p[k] : m; return m; }
APART U hash(const T* p, const T* end) { U h = 7; do h = (u64)h * 31 + *p; while (++p != end); return h; }
APART void fill(T* p, int n, T v) { while (n > 0) p[--n] = v; }
APART void copy(T* p, const T* q, int n) { for (int k = 0; k < n; ++k) p[k] = q[k]; }
APART void by_threes(T* p, int n) { for (int k = 0; k < n; k += 3) p[k] ^= k; }
APART U nested(int n, int m) { U s = 0; for (int i = 0; i < n; ++i) for (int j = i; j < m; ++j) if ((i ^ j) & 1) s += (U)(i * j); else --s; return s; }
APART int steps(T from, T to) { int n = 0; for (T k = from; k < to; ++k) ++n; return n; }
APART int steps_down(U from) { int n = 0; for (U k = from; k--;) ++n; return n; }

int main(void) {
    for (int n = 1; n < 203; n += n < 20 ? 1 : 23) {
        for (int k = 0; k < 203; ++k) a[k] = edge[(k * 7 + n) % COUNT(edge)], b[k] = k * n, c[k] = k;
        take(sum(a, n)), take(wide_sum(a, n)), take(dot(a, b, n));
        combine(c, a, b, n), take(hash(c, c + 203)), overlap(c, n), take(hash(c, c + 203)), backwards(c, n), take(hash(c, c + 203));
        take(find(b, n, b[n - 1])), take(find(b, n, 77)), take(count(a, n, 5)), take(most(a, n)), take(least(a, n));
        fill(c + 1, n - 1, n), take(hash(c, c + 203)), copy(c + 2, a, n - 1), by_threes(c, n), take(hash(c, c + 203));
        take(nested(n % 50, n)), take(steps(3, n % 120)), take(steps_down(n));
    }
    say("loop");
}
