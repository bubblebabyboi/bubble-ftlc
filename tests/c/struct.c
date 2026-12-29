#include "say.h"
#include <string.h>

// Structs of all sizes and mixes, given to functions and returned by them: in registers, in memory, among other arguments.
struct S1 { char a; };
struct S2 { short a; };
struct S3 { char a[3]; };
struct S4 { int a; };
struct S5 { char a[5]; };
struct S8 { int a, b; };
struct S9 { char a[9]; };
struct S12 { int a, b, c; };
struct S16 { i64 a, b; };
struct S17 { char a[17]; };
struct S24 { i64 a, b, c; };
struct S40 { i64 a; char b[27]; };
struct S200 { i64 a[25]; };
struct F1 { float a; };
struct F2 { float a, b; };
struct F3 { float a, b, c; };
struct D1 { double a; };
struct D2 { double a, b; };
struct D4 { double a, b, c, d; };
struct FI { float a; int b; };
struct IF { int a; float b; };
struct DI { double a; char b; };
struct LD { i64 a; double b; };
struct FD { float a; double b; };
struct FII { float a; int b, c; };
struct Deep { struct { struct { double a; } b; } c[1]; struct { short d; } e; };
struct Fields { unsigned a : 5; float b; };
union U8 { double a; i64 b; };
union U12 { float a[3]; int b; };
struct Aligned { _Alignas(16) i64 a; int b; };

static u8 pattern[256];
static int calls;
APART void see(const void* p, size_t n) { for (size_t k = 0; k < n; ++k) take(((const u8*)p)[k]); }

#define TEST(type, n) \
    APART type give##n(int k) { type s; memset(&s, 0, sizeof s); memcpy(&s, pattern + k, sizeof s); return s; } \
    APART type pass##n(type s) { ++calls; return s; } \
    APART void look##n(int before, type s, double d, type t, int after) { take(before), see(&s, sizeof s), take(d), see(&t, sizeof t), take(after); } \
    APART void late##n(i64 a, i64 b, i64 c, i64 d, i64 e, i64 f, i64 g, type s, double h, double i, double j, double k, double l, double m, double n_, type t, i64 o, type u) \
        { take(a + b + c + d + e + f + g + o), take(h + i + j + k + l + m + n_), see(&s, sizeof s), see(&t, sizeof t), see(&u, sizeof u); } \
    APART type change##n(type s) { *(u8*)&s ^= 1; return s; } \
    APART void all##n(void) { \
        type a = give##n(1), b = pass##n(a), c[3] = {a, b, give##n(30)}, *p = c; \
        look##n(5, a, 2.0, c[2], 6), late##n(1, 2, 3, 4, 5, 6, 7, a, 1, 2, 3, 4, 5, 6, 7, c[2], 8, p[1]); \
        type d = change##n(c[2]); see(&c[2], sizeof d), see(&d, sizeof d); \
        type (*volatile f)(type) = pass##n; d = f(f(a)), see(&d, sizeof d); \
        c[0] = c[2], c[1] = d, see(c, sizeof c); }

TEST(struct S1, 1) TEST(struct S2, 2) TEST(struct S3, 3) TEST(struct S4, 4) TEST(struct S5, 5) TEST(struct S8, 6) TEST(struct S9, 7) TEST(struct S12, 8) TEST(struct S16, 9)
TEST(struct S17, 10) TEST(struct S24, 11) TEST(struct S40, 12) TEST(struct S200, 13) TEST(struct F1, 14) TEST(struct F2, 15) TEST(struct F3, 16) TEST(struct D1, 17)
TEST(struct D2, 18) TEST(struct D4, 19) TEST(struct S16, 20) TEST(union U8, 21) TEST(union U12, 22)

// These have gaps, whose bytes may be anything: they are looked at field by field.
#define WITH_GAP(type, n, ...) \
    APART type give##n(int v) { type s = __VA_ARGS__; return s; } \
    APART void look##n(int before, type s, double d, type t) { take(before), FIELDS(s), take(d), FIELDS(t); } \
    APART type pass##n(type s) { ++calls; return s; } \
    APART void late##n(i64 a, i64 b, i64 c, i64 d, i64 e, i64 f, i64 g, type s, double h, double i, double j, double k, double l, double m, double n_, type t, i64 o) \
        { take(a + b + c + d + e + f + g + o), take(h + i + j + k + l + m + n_), FIELDS(s), FIELDS(t); } \
    APART void all##n(void) { type a = give##n(5), b = pass##n(give##n(9)); look##n(1, a, 3.0, b), late##n(1, 2, 3, 4, 5, 6, 7, b, 1, 2, 3, 4, 5, 6, 7, a, 8); }
#define FIELDS(s) take(s.a), take(s.b)
WITH_GAP(struct FI, 30, {v, -v}) WITH_GAP(struct IF, 31, {-v, v}) WITH_GAP(struct DI, 32, {v, v + 1}) WITH_GAP(struct LD, 33, {v, v + 2}) WITH_GAP(struct FD, 34, {v, v + 3})
WITH_GAP(struct Fields, 35, {v, v + 4}) WITH_GAP(struct Aligned, 36, {v, v + 5})
#undef FIELDS
#define FIELDS(s) take(s.a), take(s.b), take(s.c)
WITH_GAP(struct FII, 37, {v, -v, 3})
#undef FIELDS
#define FIELDS(s) take(s.c[0].b.a), take(s.e.d)
WITH_GAP(struct Deep, 38, {{{{v}}}, {-v}})

int main(void) {
    for (int k = 0; k < 256; ++k) pattern[k] = 37 * k + 11 & 0x7F;
    all1(), all2(), all3(), all4(), all5(), all6(), all7(), all8(), all9(), all10(), all11(), all12(), all13();
    say("integers");
    all14(), all15(), all16(), all17(), all18(), all19(), all20(), all21(), all22();
    say("floats");
    all30(), all31(), all32(), all33(), all34(), all35(), all36(), all37(), all38(), take(calls);
    say("mixed");
}
