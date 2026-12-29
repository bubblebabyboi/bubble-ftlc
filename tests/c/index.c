// types: i8 i16 i32 i64 double
#include "say.h"

struct Item { T a; T b[3]; i64 c; };
static T row[1000];
static struct Item items[40];
APART T by_int(const T* p, int i, int j) { return p[i] + p[i + 1] + p[i - j] + p[i * 2]; }
APART T by_unsigned(const T* p, unsigned i, unsigned j) { return p[i] + p[i + 1] + p[i - j] + p[i + (i64)j]; }
APART T by_long(const T* p, i64 i, u64 j) { return p[i] + p[i + 1] + p[i - 3] + p[j] + p[i + (i64)j]; }
APART T by_short(const T* p, short i, u8 j) { return p[i] + p[j] + p[i + (i64)j]; }
APART T by_masked(const T* p, u64 i) { return p[i & 127] + p[i >> 58] + p[(u32)i >> 25]; }
APART T in_items(const struct Item* p, int i, int j) { return p[i].a + p[i].b[j] + p[i + 1].b[2] + p[j].c; }
APART T* moved(T* p, int i) { return p + i - 1; }
APART T* moved_u(T* p, unsigned i) { return p + (i - 1); }
APART T walk(const T* p, const T* end, int step) { T s = 0; for (; p < end; p += step) s += *p; return s; }
APART void set(T* p, i64 i, T v) { p[i] = v, p[i + 1] = v, p[2 * i] = v; }
APART T global(int i) { return row[i] + row[i + 7] + items[i & 31].b[i & 1]; }
APART i64 difference(const struct Item* p, const struct Item* q) { return p - q; }
APART T two(T (*p)[10], int i, int j) { return p[i][j] + p[j][i]; }

int main(void) {
    for (int k = 0; k < 1000; ++k) row[k] = k % 11;
    for (int k = 0; k < 40; ++k) items[k] = (struct Item){k % 5, {k % 3, k % 4, k % 7}, k % 6};
    for (int k = 5; k < 100; ++k) {
        take(by_int(row, k, 5)), take(by_int(row + 300, -k, -k)), take(by_unsigned(row, k, 5)), take(by_long(row, k, k * 2)), take(by_long(row + 300, -k, 3)), take(by_short(row + 200, -k, k)), take(by_masked(row, k * 0x9E3779B97F4A7C15));
        take(in_items(items, k & 31, k % 3)), take(moved(row, k) - row), take(moved_u(row, k) - row), take(walk(row, row + 900, k)), set(row, k, k % 13), take(global(k)), take(difference(items + k % 40, items)), take(two((void*)row, k % 10, k % 7));
    }
    say("index");
}
