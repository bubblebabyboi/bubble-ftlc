// Functions whose callers all pass the address of the same variable.
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define NI __attribute__((noinline))
struct state { int64_t stack[16]; unsigned top; uint64_t ticks; char name[9]; };
static struct state one, two;
static int table[40], other[40];
static const short fixed[6] = {3, 1, 4, 1, 5, 9};
static _Thread_local int mine[4];

NI static void count(struct state *s, const uint8_t *p, int n) { for (int i = 0; i < n; i++) { s->ticks++; s->stack[(s->top + p[i]) & 15] ^= i; if (p[i] & 1) s->top++; } }
NI static int both(int *p, int i) { p[i] = 7; table[3] += 5; return p[i] + p[3]; } // the variable by its name as well
NI static int part(int *p, int n) { int s = 0; for (int i = -2; i < n; i++) s = (s & 0xFFFFF) * 3 + p[i]; return s; }
NI static int differs(int *p, int n) { int s = 0; for (int i = 0; i < n; i++) s += p[i] * i; return s; }
NI static int deep(int *p, int n) { if (!n) return p[0]; p[n] += n; return deep(p, n - 1) + p[n]; }
NI static int turns(int *p, int *q, int n) { return n ? turns(q, p, n - 1) * 3 + *p : *q; } // not the same ones
NI static int pointed(int *p, int k) { return p[k] + 1; }
NI static int reads(const short *p, int k) { return p[k] * 2; }
NI static int thread(int *p, int k) { p[k & 3] += k; return p[0] + p[k & 3]; }
NI static int moves(int *p, int n) { int s = 0; for (int i = 0; i < n; i++) s += *p++; return s * (p == table + n); }
NI static uint64_t large(struct state *s, int k) { char b[3000]; memset(b, k, sizeof b); s->ticks += b[2999]; memcpy(s->name, "somebody", 9); return s->ticks + s->name[k & 7]; }

int main(void) {
  uint8_t d[50];
  for (int i = 0; i < 50; i++) d[i] = i * 29 + 3;
  for (int i = 0; i < 40; i++) table[i] = i * i - 30, other[i] = 100 - i;
  for (int i = 0; i < 5; i++) count(&one, d + i, 40);
  for (int i = 0; i < 16; i++) printf("%lld ", (long long)one.stack[i]);
  printf("%u %llu\n", one.top, (unsigned long long)one.ticks);
  int (*volatile f)(int *, int) = pointed;
  for (int i = 2; i < 5; i++) {
    printf("%d %d ", both(table, i), part(table + 5, i * 4));
    printf("%d %d %d ", differs(table, i * 5), differs(other, i), deep(table, i * 3));
    printf("%d %d %d ", turns(table + 1, other, i), pointed(table, i), f(other, i));
    printf("%d %d %d ", reads(fixed, i), thread(mine, i), moves(table, i * 2));
    printf("%llu %llu\n", (unsigned long long)large(&two, i), (unsigned long long)two.ticks);
  }
}
