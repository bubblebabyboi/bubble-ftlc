// types: __int128 unsigned__int128
#include "say.h"
#define unsigned__int128 unsigned __int128

typedef unsigned __int128 U;
APART void see(T v) { take(v), take((U)v >> 64); }
APART T plus(T a, T b) { return (U)a + (U)b; }
APART T minus(T a, T b) { return (U)a - (U)b; }
APART T times(T a, T b) { return (U)a * (U)b; }
APART T over(T a, T b) { return a / b; }
APART T rest(T a, T b) { return a % b; }
APART T left(T a, int n) { return (U)a << n; }
APART T right(T a, int n) { return a >> n; }
APART T logic(T a, T b) { return (a & b) ^ (a | ~b); }
APART T negative(T a) { return -(U)a; }
APART int order(T a, T b) { return (a < b) + 2 * (a == b) + 4 * (a >= b) + 8 * (a != b) + 16 * (a > 0) + 32 * !a; }
APART T smaller(T a, T b) { return a < b ? a : b; }
APART T left_9(T a) { return (U)a << 9; }
APART T right_70(T a) { return a >> 70; }
APART T by_10(T a) { return a / 10; }
APART T by_minus_7(T a) { return a % 7; }
APART T many(int a, T b, int c, T d, i64 e, i64 f, T g, T h) { return (U)b + 2 * (U)d + 3 * (U)g + 4 * (U)h + a + c + e + f; }
APART double to_double(T a) { return a; }
APART float to_float(T a) { return a; }
APART T from_double(double a) { return a; }
APART u64 to_long(T a) { return a; }
APART T from_int(i32 a) { return a; }
static T row[4];
APART void change(int k, T v) { row[k] = v, row[k + 1] += v, ++row[k]; }

int main(void) {
    for (int i = 0; i < COUNT(edge); ++i)
        for (int j = 0; j < COUNT(edge); ++j) {
            T a = (U)edge[i] << 64 | edge[j], b = (U)(i % 5 - 2) * edge[(i * 7 + j) % COUNT(edge)] + (U)(j % 3) * edge[i];
            see(plus(a, b)), see(minus(a, b)), see(times(a, b)), see(logic(a, b)), see(smaller(a, b)), take(order(a, b)), take(order(a, a)), see(negative(b));
            if (b != 0 && !(SIGNED(T) && b == (T)-1)) see(over(a, b)), see(rest(a, b)), see(over(a, b >> 40 | 1));
            for (int n = 0; n < 128; n += 21) see(left(a, n)), see(right(a, n));
            see(left_9(a)), see(right_70(a)), see(by_10(a)), see(by_minus_7(a)), see(many(1, a, 2, b, 3, 4, a, b)), take(to_long(a)), see(from_int(edge[j]));
            take((union { double d; u64 u; }){to_double(a)}.u), take((union { float f; u32 u; }){to_float(b)}.u);
            row[i % 3 + 1] = 0, change(i % 3, b), see(row[i % 3]), see(row[i % 3 + 1]);
        }
    for (int e = 0; e < 126; ++e) { double d = 1.25; for (int k = 0; k < e; ++k) d *= 2; see(from_double(d)); if (SIGNED(T)) see(from_double(-d)); }
    say("128 bits");
}
