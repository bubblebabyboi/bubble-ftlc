#include "say.h"

// Small structs that come back in registers. Their bytes are stored one by one, and stores side by side become one.
#define PART(n) \
    struct part##n { u8 b[n]; }; \
    struct pair##n { double first; struct part##n part; }; \
    static APART u64 sum##n(const struct part##n* p, u64 x) { \
        for (int k = 0; k < n; ++k) x = x * 31 + p->b[k]; \
        return x; \
    } \
    static APART struct pair##n make##n(u64 x) { \
        struct pair##n p = {(double)(x % 100)}; \
        for (int k = 0; k < n; ++k) p.part.b[k] = (u8)(x >> 7 * k); \
        return p; \
    } \
    /* With more values than registers, the address of p.part is on the stack when the bytes are stored, and a call reads it later. */ \
    static APART u64 many##n(u64 s, int rounds) { \
        u64 a = s * 3, b = s * 5, c = s * 7, d = s * 9, e = s * 11, f = s * 13, g = s * 15, h = s * 17, i = s * 19, j = s * 21, k = s * 23, l = s * 25; \
        for (int r = 0; r < rounds; ++r) { \
            struct pair##n p = make##n(a); \
            a ^= p.first > 50 ? (u64)(p.first * 16) : 3; \
            a += sum##n(&p.part, (u64)r); \
            for (int t = 0; t < 2; ++t) \
                b = (b ^ a) + s, c = (c ^ b) + s, d = (d ^ c) + s, e = (e ^ d) + s, f = (f ^ e) + s, g = (g ^ f) + s, \
                h = (h ^ g) + s, i = (i ^ h) + s, j = (j ^ i) + s, k = (k ^ j) + s, l = (l ^ k) + s; \
        } \
        return a ^ b ^ c ^ d ^ e ^ f ^ g ^ h ^ i ^ j ^ k ^ l; \
    }
PART(1) PART(2) PART(3) PART(4) PART(5) PART(6) PART(7) PART(8)

int main() {
    for (size_t n = 0; n < COUNT(edge); ++n) {
        const int r = (int)(n % 9);
        take(many1(edge[n], r)), take(many2(edge[n], r)), take(many3(edge[n], r)), take(many4(edge[n], r));
        take(many5(edge[n], r)), take(many6(edge[n], r)), take(many7(edge[n], r)), take(many8(edge[n], r));
    }
    say("parts");
}
