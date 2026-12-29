// types: i8 u8 i16 u16 i32 u32 i64 u64
#include "say.h"

#define TO(type) APART type to_##type(T a) { return a; } APART u64 through_##type(u64 a) { return (u64)(T)(type)a; } \
    APART type loaded_##type(const T* p) { return *p; } APART u64 back_##type(type a) { return (u64)(T)a; }
#define EACH X(i8) X(u8) X(i16) X(u16) X(i32) X(u32) X(i64) X(u64)
#define X TO
EACH
APART _Bool to_bool(T a) { return a; }
APART double to_double(T a) { return a; }
APART float to_float(T a) { return a; }
APART T from_double(double a) { return a; }
APART T from_float(float a) { return a; }
APART u64 sum_32(T a, T b) { return (u32)a + (u32)b; }
APART u64 index(const u8* p, T a) { return p[(u8)a]; }

int main(void) {
    static u8 table[256];
    for (int k = 0; k < 256; ++k) table[k] = 3 * k;
    for (int i = 0; i < COUNT(edge); ++i) {
        T a = edge[i];
#undef X
#define X(type) take(to_##type(a)), take(through_##type(edge[i])), take(loaded_##type(&a)), take(back_##type(edge[i]));
        EACH
        take(to_bool(a)), take(sum_32(a, a)), take(index(table, a));
        take((union { double d; u64 u; }){to_double(a)}.u), take((union { float f; u32 u; }){to_float(a)}.u);
    }
    say("integers");
    // Only numbers that fit: the others are not defined.
    static volatile double some[] = {0, -0.0, 0.5, 0.999, 1, 1.5, 2.5, 99.9, 126.99, 127, 255, 32767.5, 65535.9, 2147483520, 4294967040.0, 9007199254740993.0, 0x1p62, 0x1.FFFFFEp63};
    const double end = SIGNED(T) ? (double)((u64)1 << (8 * sizeof(T) - 1)) : 2.0 * ((u64)1 << (8 * sizeof(T) - 1));
    for (int i = 0; i < COUNT(some); ++i) {
        if (some[i] >= end) continue;
        take(from_double(some[i])), take(from_float(some[i] < 1e6 ? (int)(some[i] * 8) / 8.0f : some[i]));
        if (SIGNED(T)) take(from_double(-some[i])), take(from_float(-(some[i] < 1e6 ? (int)(some[i] * 8) / 8.0f : some[i])));
        else take(from_double(-some[i] / end));
    }
    say("floats");
}
