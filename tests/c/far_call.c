#include "say.h"

// Calls out of a function of more than 1 MB, further than one RISC-V instruction reaches: near its start, in its middle and at its end, to
// functions before and behind it, to itself, through a pointer and as the last thing it does.
#define A(x) x x x x x x x x x x x x x x x x
#define FILL if (a == 77) { A(A(A(A(__asm__ volatile("nop");)))) A(A(A(A(__asm__ volatile("nop");)))) }
#define BEFORE(n) APART i64 before##n(i64 x, i64 y) { __asm__ volatile(""); return x * 3 + n - y; }
#define BEHIND(n) APART i64 behind##n(i64 x, i64 y, double z) { __asm__ volatile(""); return x * 5 + n + y * (i64)z; }
BEFORE(0) BEFORE(1) BEFORE(2) BEFORE(3) BEFORE(4)
APART i64 behind0(i64, i64, double), behind1(i64, i64, double), behind2(i64, i64, double), behind3(i64, i64, double), behind4(i64, i64, double);
static i64 (*volatile pointer)(i64, i64) = before3;

APART i64 big(i64 a, i64 n, double d) {
    i64 z = before0(a, n) + behind0(n, a, d);
    FILL
    z = z * 7 + before1(z, 2) + behind1(z, 5, d + 1);
    if (n > 0) z += big(z & 0xFFFF, n - 1, d * 2);
    FILL
    for (int k = 0; k < 3; ++k) z += before2(z, k), z ^= behind2(k, z, d), z += pointer(z, k);
    FILL
    if (z & 1) z += before4(z, 1); else z -= behind4(z, 1, d);
    if (n == 2) return before3(z, a);
    FILL
    z += behind3(z, 1, d) + before0(z, 3) + behind0(z, 4, d) + (n > 0 ? big(z & 0xFF, -1, d) : 0);
    if (n < 0) return z;
    return before4(z, n);
}
BEHIND(0) BEHIND(1) BEHIND(2) BEHIND(3) BEHIND(4)

int main(void) {
    for (int k = 0; k < 4; ++k) take(big(k * 5 + 1, k, k + 0.5));
    say("far_call");
}
