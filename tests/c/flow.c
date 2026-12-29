#include "say.h"

APART int yes(int v) { take(v); return v; }
APART int logic(int a, int b, int c) { return (yes(a) && yes(b)) || (!yes(c) && (a ? yes(b) : yes(c + 1))); }
APART int comma(int a) { int b = (take(1), a += 2, a * 3); return (b, a) + b; }
APART int skip(int n) { int s = 0; for (int i = 0; i < n; ++i) { if (i % 3 == 0) continue; if (i > 20) break; for (int j = 0;; ++j) { if (j == i) break; if (j & 1) continue; s += i * j; } } return s; }
APART int jumps(int n) { int s = 0; again: if (n <= 0) goto out; s += n; if (n % 5 == 0) goto five; n -= 1; goto again; five: s *= 2, n -= 2; goto again; out: return s; }
APART int until(int n) { int c = 0; do { n = n & 1 ? 3 * n + 1 : n / 2, ++c; } while (n > 1); return c; }
APART int chain(int a) { return a < 0 ? -1 : a == 0 ? 0 : a < 10 ? 1 : a < 100 ? 2 : a < 1000 ? 3 : 4; }
APART int early(int a, int b) { if (a > b) return 1; if (a == b) { if (a > 5) return 2; return 3; } while (a < b) { a += 3; if (a == 10) return 4; } return a; }
APART int out_of_two(int n) { for (int i = 1; i < n; ++i) for (int j = i; j < n; ++j) if (i * j == 91) { take(i), take(j); goto found; } return 0; found: return 1; }
APART i64 mixed(i64 a, int b, u8 c) { i64 r = 0; if (a && b) r |= 1; if (a || c) r |= 2; if (!a == !b) r |= 4; if ((a ^ b) & c) r |= 8; if (a & 1 && b & 2 && c & 4) r |= 16; if (!(a > 0 && b > 0)) r |= 32; return r; }
APART int same_ends(const char* s) { const char* e = s; while (*e) ++e; while (s < e) if (*s++ != *--e) return 0; return 1; }
APART void spiral(int n) { int x = 0, y = 0, dx = 0, dy = -1; for (int k = 0; k < n; ++k) { take(x * 100 + y); if (x == y || (x < 0 && x == -y) || (x > 0 && x == 1 - y)) { int t = dx; dx = -dy, dy = t; } x += dx, y += dy; } }
APART int queens(int n, int row, unsigned columns, unsigned left, unsigned right) {
    int count = 0;
    if (row == n) return 1;
    for (unsigned free = ~(columns | left | right) & ((1u << n) - 1); free;) { unsigned one = free & -free; free ^= one, count += queens(n, row + 1, columns | one, (left | one) << 1, (right | one) >> 1); }
    return count;
}
APART i64 many_values(const i64* p, int n) { // more numbers alive than there are registers
    i64 a = p[0], b = p[1], c = p[2], d = p[3], e = p[4], f = p[5], g = p[6], h = p[7], i = p[8], j = p[9], k = p[10], l = p[11], m = p[12], o = p[13], q = p[14], r = p[15], s = p[16], t = p[17], u = p[18],
        v = p[19], w = p[20], x = p[21], y = p[22], z = p[23], aa = p[24], bb = p[25], cc = p[26], dd = p[27], ee = p[28], ff = p[29], gg = p[30], hh = p[31];
    while (n--) {
        a += b ^ hh, b -= c, c ^= d + a, d += e, e = e * 3 + f, f ^= g, g += h, h -= i, i ^= j, j += k, k = k * 5 + l, l ^= m, m += o, o -= q, q ^= r, r += s, s = s * 7 + t, t ^= u, u += v, v -= w, w ^= x, x += y, y = y * 9 + z, z ^= aa;
        aa += bb, bb -= cc, cc ^= dd, dd += ee, ee = ee * 11 + ff, ff ^= gg, gg += hh, hh -= a;
        a &= 0xFFFFFFF, e &= 0xFFFFFFF, k &= 0xFFFFFFF, s &= 0xFFFFFFF, y &= 0xFFFFFFF, ee &= 0xFFFFFFF;
    }
    return a ^ b ^ c ^ d ^ e ^ f ^ g ^ h ^ i ^ j ^ k ^ l ^ m ^ o ^ q ^ r ^ s ^ t ^ u ^ v ^ w ^ x ^ y ^ z ^ aa ^ bb ^ cc ^ dd ^ ee ^ ff ^ gg ^ hh;
}
APART double many_floats(const double* p, int n) {
    double a = p[0], b = p[1], c = p[2], d = p[3], e = p[4], f = p[5], g = p[6], h = p[7], i = p[8], j = p[9], k = p[10], l = p[11], m = p[12], o = p[13], q = p[14], r = p[15], s = p[16], t = p[17], u = p[18],
        v = p[19], w = p[20], x = p[21], y = p[22], z = p[23], aa = p[24], bb = p[25], cc = p[26], dd = p[27], ee = p[28], ff = p[29], gg = p[30], hh = p[31], ii = p[32], jj = p[33], kk = p[34];
    while (n--) {
        double old = a;
        a = b, b = c, c = d, d = e, e = f, f = g, g = h, h = i, i = j, j = k, k = l, l = m, m = o, o = q, q = r, r = s, s = t, t = u, u = v, v = w, w = x, x = y, y = z, z = aa, aa = bb, bb = cc, cc = dd, dd = ee, ee = ff, ff = gg, gg = hh, hh = ii, ii = jj, jj = kk, kk = old + 1;
        a += kk, m -= 2, z += m;
        yes(3);
    }
    return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h + 9 * i + 10 * j + 11 * k + 12 * l + 13 * m + 14 * o + 15 * q + 16 * r + 17 * s + 18 * t + 19 * u + 20 * v + 21 * w + 22 * x + 23 * y + 24 * z + 25 * aa + 26 * bb + 27 * cc
        + 28 * dd + 29 * ee + 30 * ff + 31 * gg + 32 * hh + 33 * ii + 34 * jj + 35 * kk;
}

int main(void) {
    for (int k = 0; k < 8; ++k) take(logic(k & 1, k & 2, k & 4));
    for (int k = -5; k < 60; ++k) take(comma(k)), take(skip(k)), take(jumps(k)), take(chain(k * k * k)), take(early(k, 12)), take(early(12, k)), take(mixed(k, k >> 1, k * 5));
    for (int k = 1; k < 40; ++k) take(until(k)), take(out_of_two(k));
    take(same_ends("abcba")), take(same_ends("abca")), take(same_ends("")), spiral(60), take(queens(7, 0, 0, 0, 0));
    i64 numbers[32];
    double floats[35];
    for (int k = 0; k < 35; ++k) floats[k] = k * 0.5 - 3, k < 32 && (numbers[k] = k * k - 40);
    take(many_values(numbers, 12)), take((i64)many_floats(floats, 50));
    say("flow");
}
