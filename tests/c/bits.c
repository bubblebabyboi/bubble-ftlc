// types: u32 u64
#include "say.h"

enum { BITS = 8 * sizeof(T) };
#define PICK(name) (BITS == 32 ? __builtin_##name(a) : __builtin_##name##ll(a))
APART int leading(T a) { return PICK(clz); }
APART int trailing(T a) { return PICK(ctz); }
APART int ones(T a) { return PICK(popcount); }
APART int odd(T a) { return PICK(parity); }
APART int first(T a) { return PICK(ffs); }
APART int signs(T a) { return PICK(clrsb); }
APART int length(T a) { return a ? BITS - PICK(clz) : 0; }
APART int next_power(T a) { return a <= 1 ? 0 : BITS - PICK(clz); }
APART T swap(T a) { return BITS == 32 ? __builtin_bswap32(a) : __builtin_bswap64(a); }
APART u16 swap_16(u16 a) { return __builtin_bswap16(a); }
APART T swap_by_hand(T a) { T r = 0; for (int k = 0; k < BITS; k += 8) r = r << 8 | (a >> k & 255); return r; }
APART int ones_by_hand(T a) { int n = 0; for (; a; a &= a - 1) ++n; return n; }
APART T lowest(T a) { return a & -a; }
APART T no_lowest(T a) { return a & (a - 1); }
APART T below(T a) { return a ^ (a - 1); }
APART int power(T a) { return a && !(a & (a - 1)); }
APART int test(T a, int n) { return a >> n & 1; }
APART int branch(T a, int n) { if (a & (T)1 << n) return write(-1, "", 0) + 5; return 3; }
APART T set(T a, int n) { return a | (T)1 << n; }
APART T clear(T a, int n) { return a & ~((T)1 << n); }
APART T flip(T a, int n) { return a ^ (T)1 << n; }
APART T put(T a, T v, int n) { return (a & ~((T)255 << n)) | (v & 255) << n; }
APART T mirror(T a) {
    a = (a >> 1 & (T)0x5555555555555555) | (a & (T)0x5555555555555555) << 1;
    a = (a >> 2 & (T)0x3333333333333333) | (a & (T)0x3333333333333333) << 2;
    a = (a >> 4 & (T)0x0F0F0F0F0F0F0F0F) | (a & (T)0x0F0F0F0F0F0F0F0F) << 4;
    return swap(a);
}
APART int has_zero_byte(T a) { return ((a - (T)0x0101010101010101) & ~a & (T)0x8080808080808080) != 0; }
#define FIXED(k) APART int test_##k(T a) { return a >> k & 1; } APART T set_##k(T a) { return a | (T)1 << k; } APART T clear_##k(T a) { return a & ~((T)1 << k); } \
    APART T flip_##k(T a) { return a ^ (T)1 << k; } APART int branch_##k(T a) { if (a & (T)1 << k) return write(-1, "", 0) + 5; return 3; }
#define EACH X(0) X(3) X(10) X(11) X(12) X(30) X(31)
#define X FIXED
EACH
#undef X
#define X(k) take(test_##k(a)), take(set_##k(a)), take(clear_##k(a)), take(flip_##k(a)), take(branch_##k(a));

int main(void) {
    u64 random = 1;
    for (int i = 0; i < 4 * COUNT(edge); ++i) {
        random = random * 6364136223846793005 + 1442695040888963407;
        T a = i < COUNT(edge) ? edge[i] : random >> i % 60;
        if (a) take(leading(a)), take(trailing(a));
        take(ones(a)), take(odd(a)), take(first(a)), take(signs(a)), take(length(a)), take(next_power(a)), take(swap(a)), take(swap_16(a)), take(swap_by_hand(a));
        take(ones_by_hand(a)), take(lowest(a)), take(no_lowest(a)), take(below(a)), take(power(a)), take(mirror(a)), take(has_zero_byte(a));
        for (int n = 0; n < BITS; n += 5) take(test(a, n)), take(branch(a, n)), take(set(a, n)), take(clear(a, n)), take(flip(a, n)), take(put(a, n, n % (BITS - 7)));
        EACH
    }
    say("bits");
}
