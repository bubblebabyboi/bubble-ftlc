#include "say.h"
#include <stdlib.h>

typedef i64 Two(i64, i64);
APART i64 add(i64 a, i64 b) { return a + b; }
APART i64 sub(i64 a, i64 b) { return a - b; }
static i64 mul(i64 a, i64 b) { return a * b; }
APART double half(double a) { return a / 2; }
static Two* const table[] = {add, sub, mul};
static struct { const char* name; Two* does; double (*other)(double); } named[] = {{"add", add, half}, {"sub", sub, 0}, {"mul", mul, half}};
APART Two* choose(int k) { return k == 0 ? add : k == 1 ? sub : k == 2 ? mul : 0; }
APART i64 apply(Two* f, i64 a, i64 b) { return f ? f(a, b) : -1; }
APART i64 fold(Two* f, const i64* p, int n) { i64 r = p[0]; for (int k = 1; k < n; ++k) r = f(r, p[k]); return r; }
APART i64 tail(int n, i64 a, i64 b) { return n ? tail(n - 1, b, a + b) : a; }
APART Two** place(Two** p) { return p + 1; }

APART int even(unsigned n);
APART int odd(unsigned n) { return n ? even(n - 1) : 0; }
int even(unsigned n) { return n ? odd(n - 1) : 1; }
APART int fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
APART int ack(int m, int n) { return !m ? n + 1 : !n ? ack(m - 1, 1) : ack(m - 1, ack(m, n - 1)); }
APART void hanoi(int n, int from, int to, int over) { if (n) hanoi(n - 1, from, over, to), take(from * 10 + to), hanoi(n - 1, over, to, from); }
APART int deep(int n, const int* before) { int here[20]; for (int k = 0; k < 20; ++k) here[k] = before[k] + k * n; return n ? deep(n - 1, here) + here[n % 20] : here[19]; }
APART i64 across(i64 a, i64 b, i64 c, i64 d, i64 e, i64 f, i64 g, i64 h, double x, double y) { // much stays alive across calls
    i64 r = add(a, b), s = sub(c, d), t = add(e, f), u = sub(g, h);
    double z = half(x), w = half(y), v = half(x + y);
    i64 q = add(r, s) + add(t, u);
    return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h + 9 * r + 10 * s + 11 * t + 12 * u + 13 * q + (i64)(x + y * z + w * v * 4);
}
static int by_value(const void* a, const void* b) { return (*(const int*)a > *(const int*)b) - (*(const int*)a < *(const int*)b); }
static int by_digit(const void* a, const void* b) { int c = *(const int*)a % 10 - *(const int*)b % 10; return c ? c : by_value(a, b); }

int main(void) {
    i64 numbers[] = {5, 7, -3, 11, 2};
    for (int k = 0; k < 4; ++k) {
        take(apply(choose(k), 20, 3)), take(k < 3 && choose(k) == table[k]), take(k < 3 && named[k].does == table[(k + 1) % 3]), take(!choose(k));
        if (k < 3) take(fold(table[k], numbers, 5)), take(named[k].does(k, 9)), take(named[k].other ? named[k].other(k * 6) : 77), take(named[k].name[1]);
    }
    Two* row[] = {sub, add, mul};
    take((*place(row))(3, 4)), take((*place(place(row)))(3, 4)), take(tail(60, 0, 1));
    take(odd(1001)), take(even(1001)), take(fib(20)), take(ack(2, 7)), hanoi(6, 1, 3, 2), take(deep(60, (int[20]){1, 2, 3}));
    take(across(1, 2, 3, 4, 5, 6, 7, 8, 10, 20)), take(across(-9, 8, -7, 6, -5, 4, -3, 2, 6, -4));
    int row_2[300];
    unsigned random = 1;
    for (int k = 0; k < 300; ++k) row_2[k] = (random = random * 1103515245 + 12345) >> 16 & 1023;
    qsort(row_2, 300, sizeof(int), by_value);
    for (int k = 0; k < 300; ++k) take(row_2[k]);
    int key = row_2[17], *found = bsearch(&key, row_2, 300, sizeof(int), by_value);
    take(found && *found == key);
    qsort(row_2, 300, sizeof(int), by_digit);
    for (int k = 0; k < 300; ++k) take(row_2[k]);
    say("call");
}
