#include <math.h>
#include <stdio.h>

// long double has 64 bits here and 128 there: only results that are exact in both.
#define APART __attribute__((noinline))
typedef long double L;
APART L plus(L a, L b) { return a + b; }
APART L times(L a, L b) { return a * b; }
APART L over(L a, L b) { return a / b; }
APART int order(L a, L b) { return (a < b) + 2 * (a <= b) + 4 * (a == b) + 8 * (a != b) + 16 * (a > b) + 32 * (a >= b); }
APART L many(int a, L b, double c, L d, L e, L f, L g, L h, L i, L j, L k, int l) { return a + b + c + d + e + f + g + h + i + j + k + l; }
APART L from_int(int a) { return a; }
APART L from_unsigned(unsigned long a) { return a; }
APART long to_long(L a) { return a; }
APART unsigned to_unsigned(L a) { return a; }
APART double to_double(L a) { return a; }
APART float to_float(L a) { return a; }
APART L negative(L a) { return -a; }
struct Two { L a; int b; L c; };
APART struct Two two(L a) { return (struct Two){a, 5, a + 1}; }
static L row[3] = {1.5L, -2.25L, 1e3L};

int main(void) {
    for (int k = 0; k < 6; ++k) {
        L a = row[k % 3] * (k + 1), b = k - 2.5L;
        printf("%Lg %Lg %Lg %d %d %g %g %ld %u\n", plus(a, b), times(a, b), over(a, 0.25L), order(a, b), order(a, a), to_double(a), to_float(b), to_long(a), to_unsigned(k + 0.5L));
        struct Two t = two(a);
        printf("%Lf %d %Lf %Lg %Lg\n", t.a, t.b, t.c, negative(a), from_int(-k));
    }
    printf("%Lg %.1Lf %Lg %Lg\n", many(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12), from_unsigned(1ul << 63), sqrtl(2.25L), fabsl(-3.5L));
    printf("%Lg %Lg %d\n", floorl(-2.5L), over(1, 0), order(over(0, plus(0, 0)), 1));
}
