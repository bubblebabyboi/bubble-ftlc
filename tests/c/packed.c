// types: u16 i16 u32 i32 u64 i64 float double
#include "say.h"
#include <string.h>

// Numbers at any address: the chip may not load them in one piece.
struct __attribute__((packed)) Tight { char a; T b; char c; T d[3]; };
typedef T __attribute__((aligned(1))) Loose;
struct __attribute__((packed)) Bytes { u8 a[3]; struct { short x; char y; } b; };
typedef struct { T a, b, c; char d; } Whole;
static u8 room[200], other[200];

APART T get(const struct Tight* p) { return p->b; }
APART T get_row(const struct Tight* p, int k) { return p->d[k]; }
APART void put(struct Tight* p, T v) { p->b = v, p->d[1] = v; }
APART T load(const Loose* p) { return *p; }
APART void store(Loose* p, T v) { *p = v; }
APART T load_copy(const void* p) { T v; memcpy(&v, p, sizeof v); return v; }
APART void store_copy(void* p, T v) { memcpy(p, &v, sizeof v); }
APART void add(Loose* p, int n) { for (int k = 0; k < n; ++k) p[k] = p[k] + 1; }
APART T sum(const Loose* p, int n) { T s = 0; for (int k = 0; k < n; ++k) s += p[k]; return s; }
APART void copy(struct Tight* p, const struct Tight* q) { *p = *q; }
APART void copy_whole(void* p, const void* q) { memcpy(p, q, sizeof(Whole)); }
APART Whole whole(const u8* p) { Whole w; memcpy(&w, p, sizeof w); return w; }
APART u32 from_bytes(const u8* p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
APART u32 from_bytes_big(const u8* p) { return (u32)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
APART u64 from_8_bytes(const u8* p) { u64 r = 0; for (int k = 8; k--;) r = r << 8 | p[k]; return r; }
APART void to_bytes(u8* p, u32 v) { p[0] = v, p[1] = v >> 8, p[2] = v >> 16, p[3] = v >> 24; }
APART void clear(u8* p) { p[0] = p[1] = p[2] = p[3] = p[4] = p[5] = p[6] = p[7] = 0; }
APART int equal(const u8* p, const u8* q) { return !memcmp(p, q, 4) + 2 * !memcmp(p, q, 7) + 4 * !memcmp(p, q, 16); }
APART short inner(const struct Bytes* p) { return p->b.x + p->b.y; }

int main(void) {
    for (int i = 0; i < 17; ++i) {
        for (int k = 0; k < 200; ++k) room[k] = k * 5 % 61, other[k] = 0;
        const T v = 100 + i;
        struct Tight* p = (void*)(room + i);
        put(p, v), take((i64)get(p)), take((i64)get_row(p, 1)), take(p->a + p->c), store((void*)(room + 60 + i), v), take((i64)load((void*)(room + 60 + i)));
        store_copy(room + 77 + i, v), take((i64)load_copy(room + 77 + i)), copy((void*)(other + i / 2), p), copy_whole(other + 40 + i / 3, room + i), take((i64)get((void*)(other + i / 2)));
        Whole w = whole(room + i);
        memcpy(other + 80, &w, sizeof w - 7);
        take(from_bytes(room + i)), take(from_bytes_big(room + i)), take(from_8_bytes(room + i)), to_bytes(other + 120 + i, 0x89ABCDEF), clear(other + 121 + i), take(equal(room + i, other + i / 2)), take(equal(room + i, room + i));
        take(inner((void*)(room + i)));
        for (int k = 0; k < 200; ++k) take(room[k]), take(other[k]);
        T row[9];
        for (int k = 0; k < 9; ++k) row[k] = k * i;
        memcpy(room + i, row, sizeof row), add((void*)(room + i), 9), take((i64)sum((void*)(room + i), 9));
    }
    take(sizeof(struct Tight)), take(sizeof(struct Bytes));
    say("packed");
}
