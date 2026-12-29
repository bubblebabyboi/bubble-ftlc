#include "say.h"

// Loops that only pass values on from one variable to the next. The registers change places at the end, next to the branch, and
// after the loop the values are used in another order.
struct pair { u64 hi, lo; };
APART struct pair shift(struct pair a, long n, int* rest) {
    u64 out = 0, below = 0;
    if (n > 192) n = 192;
    for (; n >= 64; n -= 64) below |= out, out = a.lo, a.lo = a.hi, a.hi = 0;
    if (n) {
        below |= out << (64 - n), out = out >> n | a.lo << (64 - n);
        a.lo = a.lo >> n | a.hi << (64 - n), a.hi >>= n;
    }
    *rest = (int)(out >> 63) << 1 | ((out << 1 | below) != 0);
    return a;
}
APART u64 swap_until(u64 a, u64 b, double most) { u64 r = 0; double s = 0; do { r = r * 3 + a; u64 t = a; a = b, b = t; s += 1; } while (s < most); return r; }
APART u64 swap_down(u64 a, u64 b, long n) { u64 r = 0; do { r = r * 3 + a; u64 t = a; a = b, b = t; n -= 3; } while (n > 5); return r; }
APART double swap_floats(double a, double b, double most) { double r = 0, s = 0; do { r = r * 3 + a; double t = a; a = b, b = t; s += 1; } while (s < most); return r; }
APART u64 turn(u64 a, u64 b, u64 c, double most) { u64 r = 0; double s = 0; do { r = r * 3 + a; u64 t = a; a = b, b = c, c = t; s += 1; } while (s < most); return r + b; }
APART u64 turn_out(u64 a, u64 b, u64 c, long n) { do { u64 t = a; a = b, b = c, c = t + n; } while (--n > 0); return a * 3 + b * 5 + c * 7; }

int main(void) {
    for (int n = 0; n < 230; n += 13) {
        int rest = 0;
        struct pair p = shift((struct pair){0x123456789abcdef, 0xfedcba9876543210}, n, &rest);
        take(p.hi), take(p.lo), take(rest);
        take(swap_until(5, n, n)), take(swap_down(5, n, n)), take(swap_floats(5, n, n % 20)), take(turn(5, 7, n, n)), take(turn_out(5, 7, n, n));
    }
    say("turn");
}
