#include "say.h"

// Whoever keeps 32-bit numbers in 64-bit registers has to get their upper halves right.
APART u32 add(u32 a, u32 b) { return a + b; }
APART i32 add_i(i32 a, i32 b) { return (u32)a + (u32)b; }
APART u64 long_sum(u32 a, u32 b) { return a + b; }
APART i64 long_sum_i(i32 a, i32 b) { return (i32)((u32)a + (u32)b); }
APART u64 widen(u32 a) { return a; }
APART i64 widen_i(i32 a) { return a; }
APART u64 widen_mixed(i32 a) { return (u32)a; }
APART i64 widen_u(u32 a) { return (i32)a; }
APART int below(u32 a, u32 b) { return a + 1 < b; }
APART int below_long(u32 a, u64 b) { return a - 1 < b; }
APART int over(u32 a) { return a - 10 > 20; }
APART int same(u32 a, u64 b) { return a == b; }
APART int same_low(u64 a, u64 b) { return (u32)a == (u32)b; }
APART int less_low(u64 a, u64 b) { return (i32)a < (i32)b; }
APART int zero_low(u64 a) { return (u32)a == 0; }
APART int branch_low(u64 a) { if ((i32)a) return write(-1, "", 0) + 4; return 9; }
APART u32 low(u64 a) { return a; }
APART i32 low_i(u64 a) { return a; }
APART u32 high(u64 a) { return a >> 32; }
APART u64 join(u32 a, u32 b) { return (u64)a << 32 | b; }
APART u64 middle(u64 a) { return (u32)(a >> 13); }
APART u64 shifted(u32 a, int n) { return (u64)(a << n) + (a >> n); }
APART u64 not_u(u32 a) { return ~a; }
APART u64 minus_u(u32 a) { return -a; }
APART i64 less_one(u32 a) { return (i64)a - 1; }
APART u64 divide(u32 a, u32 b) { return a / b + (u64)(a % b); }
APART u64 product(u32 a, u32 b) { return (u32)(a * b); }
APART u64 choose(int k, u32 a, i32 b) { return k ? a : (u32)b; }
APART u64 half(u32 a) { return a >> 1; }
APART u64 wrap_index(const u8* p, u32 a, u32 b) { return p[a - b]; }
APART u64 wrap_index_i(const u8* p, i32 a) { return p[a - 5] + p[(u8)(a + 250)]; }
APART u64 bytes(u64 a) { return (u8)a + (u64)(i8)a + (u16)(a >> 8) + (u64)(i16)(a >> 3); }
APART u64 through(u64 a) { u32 b = a; b += 5, b ^= 0x80000000; i32 c = b; c >>= 3; u16 d = c; i8 e = d; return b + (u64)c + d + e; }
APART u64 loop(u32 from, u32 n) { u64 s = 0; for (u32 k = from; n--; ++k) s = s * 3 + k; return s; }
APART double real(u32 a, i32 b) { return (double)(a + 1) + (double)b; }
APART u64 in_memory(u32* p, u32 v) { *p = v - 1; return *p + (u64)1; }
struct Pair { u32 a; i32 b; };
APART struct Pair pair(u64 a) { return (struct Pair){a, a >> 32}; }
APART u64 both(struct Pair p) { return (u64)p.a + (i64)p.b; }
APART _Bool truth(u64 a) { return a; }
APART u64 from_truth(u32 a, u32 b) { return (a > b) + (u64)-(a < b); }

int main(void) {
    static u8 row[300];
    for (int k = 0; k < 300; ++k) row[k] = k * 3;
    for (int i = 0; i < COUNT(edge); ++i)
        for (int j = 0; j < COUNT(edge); ++j) {
            u64 a = edge[i], b = edge[j];
            u32 m;
            take(add(a, b)), take(add_i(a, b)), take(long_sum(a, b)), take(long_sum_i(a, b)), take(widen(a)), take(widen_i(a)), take(widen_mixed(a)), take(widen_u(a));
            take(below(a, b)), take(below_long(a, b)), take(over(a)), take(same(a, b)), take(same_low(a, b)), take(less_low(a, b)), take(zero_low(a)), take(branch_low(a));
            take(low(a)), take(low_i(a)), take(high(a)), take(join(a, b)), take(middle(a)), take(shifted(a, b & 31)), take(not_u(a)), take(minus_u(a)), take(less_one(a));
            if ((u32)b) take(divide(a, b));
            take(product(a, b)), take(choose(i & 1, a, b)), take(half(a)), take(wrap_index(row + 10, a, a - i)), take(wrap_index_i(row, 10 + i)), take(bytes(a)), take(through(a));
            take(loop(a, 5)), take((union { double d; u64 u; }){real(a, b)}.u), take(in_memory(&m, a)), take(both(pair(a))), take(truth(a)), take(from_truth(a, b));
        }
    say("extend");
}
