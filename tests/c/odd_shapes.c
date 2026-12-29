// Valid C in shapes that are easy to get wrong: what is known of an address or of a value's size must hold on every path.
#include "say.h"

struct Pair { i64 a, b; };
struct Large { i64 d[6]; };
static struct __attribute__((packed)) { char c; struct Pair p; struct Large l; } tight = {1, {2, 3}, {{4, 5, 6, 7, 8, 9}}};
static struct Pair loose = {10, 11};
static struct Large large = {{12, 13, 14, 15, 16, 17}};
APART i64 either(int k) { return (k ? tight.p : loose).b + (k ? tight.l : large).d[4]; }
APART i64 last_of(int k) { struct Pair p = (k, tight.p), q = ({ tight.p; }), r = tight.p = k ? loose : p; return p.a + q.b * 3 + r.a * 7; }

// The alignment is that of the array, not of each element.
static _Alignas(16) u8 bytes[32];
static __attribute__((aligned(8))) u16 shorts[8];
APART void neighbours(void) { bytes[1] = 1, bytes[2] = 2, bytes[3] = 3, bytes[4] = 4, shorts[1] = 5, shorts[2] = 6; }
APART u32 four(void) { return bytes[1] | bytes[2] << 8 | bytes[3] << 16 | (u32)bytes[4] << 24; }

APART u64 any_address(const void* p) { typedef __attribute__((aligned(1))) u64 loose_u64; return *(const loose_u64*)p; }

struct __attribute__((packed)) Device { char c; volatile int x; volatile short s; volatile i64 l; volatile double d; volatile float f; };
static struct Device device;
APART i64 drive(struct Device* v) {
    v->x = -5, v->x += 3, v->s = -9, v->l = v->x + v->s, v->d = 1.5, v->f = 2.5f, v->x;
    return v->l + (i64)(v->d * v->f);
}

// Like a CRC, but the value may have more bits than the first look says.
static volatile int moves;
APART u32 like_crc(int c1, int c2, u32 x, u32 y) {
    u32 p, v;
    if (c1) moves += 1, p = x & 0xFFF; else moves += 2, p = y & 0xFFF;
    if (c2) moves += 3, v = p >> 4; else moves += 4, v = p;
    for (int i = 0; i < 8; ++i) v = v & 1 ? v >> 1 ^ 0xA001 : v >> 1;
    return v;
}

// A state machine whose last block also jumps to itself.
APART u32 machine(const u8* p, u32 a) {
    u32 state = 0, x = a, k = 1;
    for (;;) {
        u32 c = *p++, next;
        switch (state) {
            case 0: x += c * 5; if (!c) return x + k; next = 1; break;
            case 1: x -= c * 4; if (!c) return x ^ k; next = 2; break;
            case 2: x ^= c * 3; if (!c) return x - k; next = 3; break;
            default: x ^= c * 9; if (!c) return x * 3; next = 0; break;
        }
        do state = next, next = 2, x = x * 5 + k; while (!(x & 8));
    }
}
APART u32 machine_back(const u8* p, u32 a) {
    u32 state = 0, x = a, k = 3;
    for (;;) {
        u32 c = *p++, next;
        if (!c) return x;
        switch (state) {
            case 0: x += c * 5; next = 1; break;
            case 1: x -= c * 4; next = 1; break;
            default: x ^= c * 9; next = 1; break;
        }
        do state = next, next = 0, x = x * 5 + k; while (!(x & 8));
    }
}

int main(void) {
    for (int k = 1; k >= 0; --k) take(either(k)), take(last_of(k));
    neighbours(), take(four()), take(shorts[1] + shorts[2]);
    for (int k = 0; k < 4; ++k) take(any_address("abcdefghijklmnop" + k));
    take(drive(&device)), take(device.x), take(device.s);
    for (int k = 0; k < 4; ++k) take(like_crc(k & 1, k >> 1, 0xFFF, 0xABC));
    static u8 text[1001];
    u32 v = 7;
    for (int k = 0; k < 1000; ++k) v = v * 1103515245 + 12345, text[k] = (v >> 16) | 1;
    for (int k = 0; k < 500; ++k) take(machine(text + k, k)), take(machine_back(text + k, k));
    say("odd_shapes");
}
