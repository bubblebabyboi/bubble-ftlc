#include "say.h"
#include <setjmp.h>
#include <stdlib.h>

static jmp_buf place, outer;
static volatile int tries;
APART void leave(int n, int v) { char room[100]; room[n % 100] = v; if (n) leave(n - 1, v + room[n % 100] * 0); else longjmp(place, v); }
APART int back(int v) { int r = setjmp(place); if (!r) leave(20, v); return r; }
APART i64 kept(i64 a, i64 b, double c) { // registers that calls must keep come back
    i64 d = a * 3, e = b * 5, f = a ^ b;
    double g = c * 2, h = c + 1;
    int r = setjmp(place);
    if (r < 3) take(a + b + d + e + f + (i64)(c + g + h) + r), leave(r + 2, r + 1);
    return a + 2 * b + 3 * d + 4 * e + 5 * f + (i64)(c + g + h);
}
APART int nested(void) {
    if (setjmp(outer)) return 100 + tries;
    for (;;) {
        ++tries;
        int r = setjmp(place);
        if (r == 0) leave(3, 9);
        take(r);
        if (tries == 4) longjmp(outer, 1);
    }
}
static int left;
static void at_end(void) { left = left * 10 + 1, line("left", left); }
static void at_end_too(void) { left = left * 10 + 2; }

int main(void) {
    take(back(5)), take(back(-1)), take(back(1000)), take(kept(1, 2, 3)), take(kept(-100, (i64)1 << 40, 0.5)), take(nested());
    int zero = setjmp(place);
    if (!zero) longjmp(place, 0);
    take(zero); // 0 becomes 1
    volatile int count = 0;
    if (setjmp(place) < 5) count = count + 1, longjmp(place, count);
    take(count);
    say("jump");
    atexit(at_end), atexit(at_end_too), atexit(at_end_too);
    exit(7);
}
