// Calls through pointers to many functions of one type.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define NI __attribute__((noinline))
typedef long (*mix)(long, double, long);
typedef void (*change)(int *);
typedef double (*curve)(double);

#define F(n) static long f##n(long a, double d, long b) { return a * (n * 3 + 1) + (long)(d * (n % 7 + 1)) - b % (n + 2); }
#define TEN(X, n) X(n##0) X(n##1) X(n##2) X(n##3) X(n##4) X(n##5) X(n##6) X(n##7) X(n##8) X(n##9)
#define NAME(n) f##n,
TEN(F, 1) TEN(F, 2) TEN(F, 3) TEN(F, 4)
static mix mixes[] = {TEN(NAME, 1) TEN(NAME, 2) TEN(NAME, 3) TEN(NAME, 4)};
#define V(n) static void v##n(int *p) { *p = *p * (n + 2) + n; } static double d##n(double x) { return x * (n + 1) - 0.5; }
V(0) V(1) V(2) V(3) V(4) V(5)
static change changes[] = {v0, v1, v2, v3, v4, v5};

NI static long last(mix f, long a, double d, long b) { return f(a, d, b); }
NI static long twice(mix f, long a, double d, long b) { long x = f(a, d, b); return x + f(b, d + 1, a) * 3; }
NI static long large(mix f, long a) { char s[5000]; memset(s, (int)a, sizeof s); long r = f(a, s[4999], 3); return r + s[77]; }
NI static void each(int *p, int n, change f) { for (int i = 0; i < n; i++) f(p + i); }
NI static double chain(double x, const curve *t, int n) { for (int i = 0; i < n; i++) if (t[i]) x = t[i](x); return x; }
NI static mix pick(int i) { return i < 0 ? 0 : mixes[i]; }
static int up(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }
static int down(const void *a, const void *b) { return *(const int *)b - *(const int *)a; }

int main(void) {
  unsigned long s = 1;
  for (int i = 0; i < 40; i++) {
    s = s * 31 + (unsigned long)last(mixes[i], i, i * 0.5, 7) + (unsigned long)twice(mixes[39 - i], 3, 1.5, i) + (unsigned long)large(pick(i), i & 63);
    if (i % 8 == 7) printf("%lx\n", s);
  }
  int v[9] = {5, 3, 8, 1, 9, 2, 7, 4, 6};
  for (int i = 0; i < 6; i++) each(v, 9, changes[i]);
  for (int k = 0; k < 2; k++) {
    qsort(v, 9, sizeof v[0], k ? down : up);
    for (int i = 0; i < 9; i++) printf("%d ", v[i]);
    puts("");
  }
  curve t[8] = {d5, 0, d1, d2, 0, d0, d3, d4};
  printf("%.6f %d %d %d\n", chain(1.25, t, 8), pick(-1) == 0, pick(3) == f13, pick(3) == f14);
}
