#include "say.h"

// Numbers that a RISC machine has to put together, each as a value, in a sum, in a comparison and stored.
#define EACH(X) X(0) X(1) X(0x7FF) X(0x800) X(0x801) X(0xFFF) X(0x1000) X(0x12345) X(0x7FFFF7FF) X(0x7FFFF800) X(0x7FFFFFFF) X(0x80000000) X(0x80000001) X(0xFFFFF7FF) X(0xFFFFFFFF) \
    X(0x100000000) X(0x100000800) X(0x180000000) X(0x1FFFFFFFF) X(0x7FFFFFFFFFF) X(0x80000000000) X(0xFFFFFFFFFFFF) X(0x1000000000000) X(0x0123456789ABCDEF) X(0xFEDCBA9876543210) \
    X(0x5555555555555555) X(0xAAAAAAAAAAAAAAAA) X(0x3333333333333333) X(0x0101010101010101) X(0x8080808080808080) X(0x00FF00FF00FF00FF) X(0xFFFF0000FFFF0000) X(0x7FFFFFFFFFFFFFFF) \
    X(0x8000000000000000) X(0x8000000000000001) X(0xFFFFFFFFFFFFFFFF) X(0xFFFFFFFFFFFFF800) X(0xFFFFFFFFFFFFF7FF) X(0xFFFFFFFF80000000) X(0xFFFFFFFF7FFFFFFF) X(0xFFFFFFFF00000000) \
    X(0x7FFFFFFF00000000) X(0x9E3779B97F4A7C15) X(0x5851F42D4C957F2D) X(0x3FF0000000000000) X(0x400921FB54442D18) X(0xCBF29CE484222325) X(0x100000001B3) X(0x7FF0000000000000) X(0x000FFFFFFFFFFFFF) \
    X(0x1234567800000000) X(0x0000123456780000) X(0xFFFF123456780000) X(0x0800000000000800) X(0x7FFFFFFFFFFFF800) X(0x20000001) X(0xDEADBEEF) X(0xDEADBEEFCAFEBABE)
#define X(k) APART u64 is_##k(void) { return k##u; } APART i32 word_##k(void) { return (i32)k##u; } APART u64 plus_##k(u64 a) { return a + k##u; } APART u64 mask_##k(u64 a) { return a & k##u; } \
    APART int equals_##k(u64 a) { return a == k##u; } APART int below_##k(u64 a) { return a < k##u; } APART int under_##k(i64 a) { return a <= (i64)k##u; } APART void store_##k(u64* p, u32* q) { *p = k##u, *q = k##u; }
EACH(X)
#undef X
APART double number(int k) {
    switch (k) { case 0: return 0; case 1: return -0.0; case 2: return 1; case 3: return -1; case 4: return 0.1; case 5: return 1e300; case 6: return 5e-324; case 7: return 123456789; case 8: return 1 / 3.0; case 9: return 0x1p-1022; }
    return 3.5;
}
APART float number_f(int k) { switch (k) { case 0: return 0; case 1: return -0.0f; case 2: return 1; case 3: return 0.1f; case 4: return 1e-45f; case 5: return 3.4e38f; case 6: return -2.5f; } return 7; }
APART void many(u64* p) { p[0] = 0x1111111111111111, p[1] = 0x1111111111111112, p[2] = 0x1111111111111011, p[3] = 0x111111111111, p[4] = -0x1111111111111111, p[5] = 0x2222222222222222; }

int main(void) {
    for (int i = 0; i < COUNT(edge); ++i) {
        u64 a = edge[i], to = 0;
        u32 half = 0;
#define X(k) take(is_##k()), take(word_##k()), take(plus_##k(a)), take(mask_##k(a)), take(equals_##k(a)), take(equals_##k(k##u)), take(below_##k(a)), take(under_##k(a)), store_##k(&to, &half), take(to), take(half);
        EACH(X)
    }
    for (int k = 0; k < 11; ++k) take((union { double d; u64 u; }){number(k)}.u), take((union { float f; u32 u; }){number_f(k)}.u);
    u64 p[6];
    many(p);
    for (int k = 0; k < 6; ++k) take(p[k]);
    say("constant");
}
