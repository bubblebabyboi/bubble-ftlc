#include "say.h"

struct Small { unsigned a : 1, b : 3; int c : 5; unsigned d : 7; int e : 16; };
struct Large { u64 a : 33; i64 b : 20; u64 c : 11; i64 d : 64; int : 0; u8 e : 4, f : 4; _Bool g : 1; };
struct __attribute__((packed)) Tight { char a; u32 b : 27; i32 c : 21; u64 d : 40; char e; };
static struct Small s;
static struct Large l;
static struct Tight t[3];

APART void set_small(struct Small* p, i64 v) { p->a = v, p->b = v, p->c = v, p->d = v >> 2, p->e = v; }
APART i64 get_small(const struct Small* p) { return p->a + 3 * p->b + 5 * p->c + 7 * p->d + 11 * p->e; }
APART void set_large(struct Large* p, i64 v) { p->a = v, p->b = v >> 3, p->c = v >> 5, p->d = v, p->e = v, p->f = v >> 4, p->g = v; }
APART u64 get_large(const struct Large* p) { return p->a ^ (u64)p->b << 3 ^ (u64)p->c << 20 ^ p->d ^ p->e ^ p->f ^ p->g; }
APART void set_tight(struct Tight* p, i64 v) { p->a = v, p->b = v, p->c = v >> 7, p->d = v, p->e = v; }
APART u64 get_tight(const struct Tight* p) { return p->a ^ p->b ^ (u64)p->c << 5 ^ (u64)p->d << 9 ^ p->e; }
APART int change(struct Small* p) { return p->b++ + --p->d + (p->c ^= 3) + (p->a ? 100 : 200); }
APART int compare(const struct Small* p, int v) { return p->c < v ? 1 : p->b == 5 ? 2 : p->d > 60u ? 3 : 4; }
APART struct Small copy(const struct Small* p) { return *p; }

int main(void) {
    for (int i = 0; i < COUNT(edge); ++i) {
        i64 v = edge[i];
        set_small(&s, v), take(get_small(&s)), take(change(&s)), take(compare(&s, v & 7));
        struct Small c = copy(&s);
        take(c.a), take(c.b), take(c.c), take(c.d), take(c.e);
        set_large(&l, v), take(get_large(&l)), take(l.b), take(l.c), take(l.g);
        set_tight(t + i % 3, v), take(get_tight(t + i % 3)), take(get_tight(t + 1)), take(t[1].c), take(t[2].d);
    }
    take(sizeof s), take(sizeof l), take(sizeof t);
    for (int k = 0; k < sizeof t; ++k) take(((u8*)t)[k]);
    say("fields");
}
