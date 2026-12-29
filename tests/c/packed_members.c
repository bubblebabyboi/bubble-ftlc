// Members of packed structs next to each other and in assignments that read and write: none may count as aligned.
#include "say.h"

struct __attribute__((packed)) Row { i64 d[3]; float f; };
struct __attribute__((packed)) Bits { u16 low : 13; u8 five[5], two[2]; i64 last; };
struct __attribute__((packed)) Mixed { u8 a; int b, c; short d, e; int f; i64 g, h; };
static struct Row rows[4];
static struct Bits bits[4];
static u8 room[80];

APART void change(int i, unsigned k) {
    rows[i].d[k % 3] |= 5, rows[i].d[k % 3] <<= 2, rows[i].d[k % 3] += k, rows[i].d[k % 3]++, rows[i].f += 1.5f;
    bits[i].last ^= 77, bits[i].last -= k, --bits[i].last, bits[i].low += 3;
}
APART void fill(struct Bits* p) {
    p->five[0] = 1, p->five[1] = 2, p->five[2] = 3, p->five[3] = 4, p->five[4] = 5, p->two[0] = 6, p->two[1] = 7, p->last = 8;
}
APART void set(struct Mixed* p) { p->a = 1, p->b = 2, p->c = 3, p->d = 4, p->e = 5, p->f = 6, p->g = 7, p->h = 8; }
APART void same_bytes(struct Mixed* p) { p->b = 0, p->c = 0, p->g = -1, p->h = -1; }
APART void some(struct Mixed* p, const struct Mixed* q) { p->b = q->b, p->c = q->c, p->g = q->g, p->h = q->h; }
APART i64 on_stack(int i) {
    struct Bits b = {0};
    fill(&b), b.five[i] = 9, b.last *= i;
    return b.last + b.five[1];
}

int main(void) {
    for (int i = 0; i < 4; ++i) {
        for (unsigned k = 0; k < 5; ++k) change(i, k);
        for (int k = 0; k < 3; ++k) take(rows[i].d[k]);
        take((i64)rows[i].f), take(bits[i].last), take(bits[i].low), fill(&bits[i]), take(bits[i].last), take(on_stack(i));
    }
    for (int i = 0; i < 8; ++i) {
        set((void*)(room + i)), some((void*)(room + 40 + i), (void*)(room + i));
        for (int k = 0; k < 80; ++k) take(room[k]);
        same_bytes((void*)(room + i));
        for (int k = 0; k < 80; ++k) take(room[k]);
    }
    say("packed_members");
}
