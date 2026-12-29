// types: i8 u8 i16 u16 i32 u32 i64 u64 float double
#include "say.h"

static volatile T at, row[4];
static struct { volatile T a; T b; } pair;
static volatile const T fixed = 9;
APART T get(volatile T* p) { return *p; }
APART void write_it(volatile T* p, T v) { *p = v; }
APART T again(volatile T* p) { T a = *p; T b = *p; return a + b; }
APART void change(volatile T* p) { *p += 1, ++*p, *p = *p * 2, (*p)--; }
APART void drop(volatile T* p) { *p; (void)p[1]; *p = 1, *p = 2, *p = 3; }
APART int wait(volatile T* p) { int n = 0; while (*p) *p = *p - 1, ++n; return n; }
APART T fixed_value(void) { return fixed + at; }
APART T through(volatile T* restrict p, T* q) { *q = 1; *p = 2; return *q; }

int main(void) {
    for (int k = 0; k < 20; ++k) {
        write_it(&at, k), take(get(&at)), take(again(&at)), change(&at), take(at), take(fixed_value()), drop(row + k % 3), take(row[k % 3]);
        row[3] = k, take(wait(row + 3)), pair.a = k, pair.b = pair.a + 1, take(pair.a + pair.b), take(through(&at, (T*)&pair.b));
    }
    say("volatile");
}
