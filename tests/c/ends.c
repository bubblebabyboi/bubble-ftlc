// Loops whose counter is only there to end them, with ends that a pointer in its place must not get wrong.
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#define NI __attribute__((noinline))

static int a[80];
static unsigned char s[80];
static long big = LONG_MAX, low = LONG_MIN;
static size_t all = SIZE_MAX;

NI static long upto(const int *p, long n) { long t = 0; for (long i = 0; i < n; i++) t = t * 3 + p[i]; return t; }
NI static long from(const int *p, long i, long n) { long t = 0; for (; i < n; i++) t = t * 3 + p[i]; return t; }
NI static long once(const int *p, long i, long n) { long t = 0; do t = t * 3 + p[i]; while (++i < n); return t; }
NI static unsigned long onceu(const int *p, unsigned long i, unsigned long n) { unsigned long t = 0; do t = t * 3 + p[i]; while (++i < n); return t; }
NI static long find(const unsigned char *p, long n, int c) { long i = 0; for (; i < n; i++) if (p[i] == c) break; return i; }
NI static size_t findu(const unsigned char *p, size_t n, int c) { size_t i = 0; for (; i < n; i++) if (p[i] == c) return i; return n; }
NI static long threes(const int *p, long n) { long t = 0; for (long i = 0; i < n; i += 3) { t = t * 5 + p[i]; if (p[i] == 71) break; } return t; }
NI static long threesi(const int *p, int n) { long t = 0; for (int i = 0; i < n; i += 3) t = t * 5 + p[i]; return t; }
NI static long down(const int *p, long n) { long t = 0; for (long i = n; i >= 0; i--) t = t * 3 + p[i]; return t; }
NI static long downu(const int *p, unsigned n) { long t = 0; while (n-- > 0) t = t * 3 + p[n]; return t; }
NI static long apart(const int *p, long k, long n) { long t = 1; for (long i = 0; i < n; i++) { t += i; if (k < 40) t += p[i + k]; } return t; } // k may lead anywhere
NI static long guarded(const int *p, long k, long n) { long t = 1; for (long i = 0; i < n; i++) if (k < 40) t = t * 3 + p[i + k]; else t++; return t; }
NI static long seldom(const int *p, long k, int n, long x) { long t = 1; for (int i = 0; i < n; i++) { t = t * 5 + 3; if (t < x) t += p[i + k] + p[i + k + 1] * 3 + p[i + k + 2] * 5 + p[i + k + 3] * 7 + p[i + k + 4] * 9; } return t; }
NI static long leave(const int *p, long i, long n, int x) { long t = 0; do { t = t * 3 + p[i]; if (p[i] == x) break; } while (++i < n); return t; }
NI static long after(int *p, long n) { long i; for (i = 0; i < n; i++) p[i] ^= 1; return i * 1000 + p[0]; }
NI static long afteri(int *p, int n) { int i = 5; for (; i < n; i++) p[i] ^= 1; return i * 1000L + p[6]; }
NI static int two(const int *p, const int *q, int n) { int t = 0; for (int i = 0; i < n; i++) { if (p[i] > 90) continue; if (q[i] & 1) t += p[i]; else t -= q[i]; } return t; }
NI static long pairs(const int *p, int n) { long t = 0; for (int i = 0; i < n; i++) for (int j = i + 1; j < n; j++) t = t * 3 + p[j] - p[i]; return t; }
NI static int same(const int *p, long n) { long i = 0; while (i != n && p[i] == p[i + 1] - 1) i++; return (int)i; }
struct wide { char c[24]; int v; int w; };
NI static long wides(const struct wide *p, int n) { long t = 0; for (int i = 0; i < n; i++) t = t * 3 + p[i].v; return t; }
NI static void backwards(unsigned char *d, const unsigned char *p, int n) { for (int i = 0; i < n; i++) d[n - 1 - i] = p[i]; }

int main(void) {
  for (int i = 0; i < 80; i++) a[i] = i * 7 % 101, s[i] = (unsigned char)(i * 5 + 1);
  a[63] = 71;
  for (long n = -3; n < 12; n++) printf("%ld %ld %ld %ld %ld\n", upto(a, n), from(a, 4, n), once(a, 4, n), threes(a, n), threesi(a, (int)n));
  printf("%ld %ld %ld\n", from(a, 7, low), once(a, 7, low), once(a, 7, -big));
  printf("%lu %lu %lu\n", onceu(a, 7, 0), onceu(a, 7, 3), onceu(a, 7, 20));
  printf("%ld %ld %ld\n", find(s, big, 101), find(s, big - 1, 1), find(s, low, 1));
  printf("%zu %zu %zu %zu\n", findu(s, all, 101), findu(s, all / 2 + 9, 201), findu(s, 0, 1), findu(s, 9, 0));
  printf("%ld %ld\n", threes(a, big), threes(a, big - 5));
  printf("%ld %ld %ld %ld %ld\n", down(a, -1), down(a, 0), down(a, 9), downu(a, 0), downu(a, 13));
  printf("%ld %ld %ld %ld\n", apart(a, 3, 20), apart(a, big / 4, 20), apart(a, big / 4 * 3, 7), apart(a, 1, low));
  printf("%ld %ld %ld %ld\n", guarded(a, 3, 20), guarded(a, big / 4 + 1, 20), guarded(a, big - 3, 7), guarded(a, 0, -5));
  printf("%ld %ld %ld %ld\n", seldom(a, 2, 9, 43), seldom(a, big / 4, 9, 7), seldom(a, big / 4 - 0x101000, 9, 7), seldom(a, low / 4, 9, 7));
  printf("%ld %ld %ld %ld\n", leave(a, 0, 9, 200), leave(a, 5, 5, 200), leave(a, 30, 2, 71), leave(a, 60, big, 71));
  printf("%ld %ld %ld %ld\n", after(a, 0), after(a, 9), after(a, -4), after(a, 64));
  printf("%ld %ld %ld\n", afteri(a, 0), afteri(a, INT_MIN), afteri(a, 9));
  printf("%d %d %d\n", two(a, a + 1, 60), two(a, a + 3, 0), two(a + 5, a, -9));
  printf("%ld %ld %ld\n", pairs(a, 9), pairs(a, 1), pairs(a, -1));
  for (int i = 20; i < 40; i++) a[i] = i;
  printf("%d %d %d\n", same(a + 20, big), same(a + 20, 5), same(a + 20, 0));
  static struct wide w[20];
  for (int i = 0; i < 20; i++) w[i].v = i * i;
  printf("%ld %ld %ld\n", wides(w, 20), wides(w, 1), wides(w, -2));
  unsigned char d[12] = {0};
  backwards(d, s, 11), backwards(d, s, 0), backwards(d, s, -3);
  for (int i = 0; i < 12; i++) printf("%d ", d[i]);
  puts("");
}
