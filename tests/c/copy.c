// Structs, tables and cleared memory, copied through pointers: right for every alignment, and with whole words where the type allows it.
#include "say.h"
#include <string.h>

#if defined __riscv && defined __OPTIMIZE__ // counts instructions; other processors do not mind the alignment
static u64 steps(void) { u64 n; __asm__ volatile("csrr %0, instret" : "=r"(n)); return n; }
#else
static u64 steps(void) { return 0; }
#endif
#define FAST(most, work) ({ u64 from = steps(); for (int round = 0; round < 100; ++round) work; take(steps() - from < 100 * (most)); })

typedef struct { i64 a, b, c; } Long;
typedef struct { i32 a, b, c; } Int;
typedef struct { double a, b, c; } Real;
typedef struct { float a, b, c, d; } Four;
typedef struct { i64 a, b; } Two;
typedef struct { union { i64 i; double d; void* p; } value; u8 tag; } Value;
typedef struct __attribute__((packed)) { u8 t; Long a; Int b; Two c; Four d; Value v; i64 q[8]; } Low;

#define COPIES(T) \
    APART void next##T(T* p) { p[0] = p[1]; } \
    APART void swap##T(T* p, T* q) { T t = *p; *p = *q, *q = t; } \
    APART T get##T(T* p) { return *p; } \
    APART void put##T(T* p, T x) { *p = x; } \
    APART void clear##T(T* p) { *p = (T){0}; } \
    APART void either##T(T* p, int c) { *p = c ? p[1] : p[2]; } \
    APART void move##T(T* p, int n) { for (int i = 0; i < n; ++i) p[i] = p[i + 1]; }
COPIES(Long) COPIES(Int) COPIES(Real) COPIES(Four) COPIES(Two) COPIES(Value)
APART i64 sum(Long* p) { return ({ Long x = getLong(p); x.a + x.b * 3 + x.c * 5; }); }
APART void clear_most(i64* q) { memset(q, 0, 64), q[0] = 1, q[7] = 2; }
APART void clear_low_most(Low* p) { memset(p->q, 0, 64), p->q[0] = 1, p->q[7] = 2; }
APART void low_long(Low* p, Low* q) { p->a = q->a, q->a.b ^= 5; }
APART void low_rest(Low* p, Low* q) { p->b = q->b, p->c = q->c, p->d = q->d, p->v = q->v; }
APART void out_of_low(Low* p, Long* a, Two* c, Value* v) { *a = p->a, *c = p->c, *v = p->v; }
APART void into_low(Low* p, Long* a, Two* c, Value* v) { p->a = *a, p->c = *c, p->v = *v; }
APART i64 low_by_value(Low* p) { Two c = getTwo(&(Two){p->c.a, 1}); return sum(&(Long){p->a.a, p->a.b, c.a}) + ({ Two x = p->c; x.b; }); }
APART void low_result(Low* p, Long* a) { p->a = getLong(a), p->b = getInt((Int*)a); }
APART i64 count_low(Low* p, int n) { i64 r = 0; for (int i = 0; i < n; ++i) if ((r += p->a.a + p->c.b) & 1) r += p->a.c; return r; }
APART i64 count(Long* p, int n) { i64 r = 0; for (int i = 0; i < n; ++i) if ((r += p->a + p->b) & 1) r += p->c; return r; }
APART void carry(i64* p, int n) { for (int i = 1; i < n; ++i) p[i] = p[i - 1] * 3 + p[i]; }
APART int table(int k) { switch (k) { case 0: return 700; case 1: return -900; case 2: return 31000; case 3: return 5; case 4: return 77; case 5: return 1234; case 6: return 9; } return 1; }
APART i64 long_table(int k) { switch (k) { case 0: return 7000000000; case 1: return -9; case 2: return 1; case 3: return 5; case 4: return 77; case 5: return 1234; case 6: return 9; } return 1; }

static u8 room[2 * sizeof(Low) + 16];
static u64 store[40];
static void bytes(const void* p, size_t n) { for (size_t k = 0; k < n; ++k) take(((const u8*)p)[k]); }
static void* fresh(void) { u8* p = (u8*)store; for (int k = 0; k < sizeof store; ++k) p[k] = k * 7 + 3; return p; }

#define USE(T, most) ({ \
    T* p = fresh(); \
    next##T(p), swap##T(p + 1, p + 2), put##T(p + 3, get##T(p + 4)), either##T(p, 0), move##T(p, 4), clear##T(p + 2), bytes(p, 6 * sizeof(T)); \
    FAST(most, next##T(p)), FAST(2 * (most), swap##T(p, p + 1)), FAST(2 * (most), put##T(p, get##T(p + 1))), FAST(2 * (most), either##T(p, round & 1)); })

int main(void) {
    USE(Long, 50), USE(Int, 50), USE(Real, 50), USE(Four, 60), USE(Two, 50), USE(Value, 50);
    say("structs");
    for (int at = 0; at < 8; ++at) {
        for (int k = 0; k < sizeof room; ++k) room[k] = k * 11 + at;
        Low *p = (Low*)(room + at), *q = p + 1;
        Long a; Two c; Value v;
        low_long(p, q), low_rest(p, q), out_of_low(q, &a, &c, &v), take(a.a), take(c.b), take(v.tag), a.a += 9, into_low(p, &a, &c, &v), clear_low_most(q);
        take(low_by_value(p)), take(count_low(p, 9)), low_result(q, &a), bytes(room, sizeof room);
    }
    say("packed");
    i64* p = fresh();
    clear_most(p + 3), take(count((Long*)p, 9)), carry(p + 10, 9), bytes(store, sizeof store);
    for (int k = -1; k < 8; ++k) take(table(k)), take(long_table(k));
    FAST(60, clear_most(p)), FAST(120, count((Long*)p, 4)), FAST(120, carry(p, 5)), FAST(50, table(round & 7)), FAST(50, long_table(round & 7));
    say("memory");
}
