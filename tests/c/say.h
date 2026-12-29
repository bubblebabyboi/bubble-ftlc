// What the programs in this directory share. They print with write() alone, so they work before printf does.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <unistd.h>

typedef int8_t i8;
typedef uint8_t u8;
typedef int16_t i16;
typedef uint16_t u16;
typedef int32_t i32;
typedef uint32_t u32;
typedef int64_t i64;
typedef uint64_t u64;

#define APART __attribute__((noinline))
#define COUNT(array) (sizeof(array) / sizeof *(array))

static APART void line(const char* what, u64 v) {
    char text[80];
    int n = 0;
    while (what[n] && n < 60) text[n] = what[n], ++n;
    text[n++] = ' ';
    for (int shift = 60; shift >= 0; shift -= 4) text[n++] = "0123456789abcdef"[v >> shift & 15];
    text[n++] = '\n';
    if (write(1, text, n) != n) _exit(3);
}

// take() collects results, say() prints one number for all of them.
static u64 all;
static APART void take(u64 v) {
    all = (all ^ v) * 0x9E3779B97F4A7C15;
    all ^= all >> 32;
}
static APART void say(const char* what) {
    line(what, all);
    all = 0;
}
#ifdef SHOW // prints each result, to find the first wrong one
#define take(v) ({ u64 value = (v); line(#v, value); (take)(value); })
#endif

// Numbers at the edges of things. They are volatile: the compiler must not know them.
static volatile u64 edge[] = {0, 1, 2, 3, 5, 7, 8, 10, 31, 32, 63, 64, 100, 127, 128, 255, 256, 1000, 2047, 2048, 4095, 4096, 0x7FFF, 0x8000, 0xFFFF,
    0x10000, 0x12345678, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF, 0x100000000, 0x123456789ABCDEF0, 0x7FFFFFFFFFFFFFFF, 0x8000000000000000,
    -1, -2, -100, -128, -129, -2048, -2049, -32768, -0x80000000, -0x80000001};

// Whether a OP b is defined: a signed number must not overflow. OP is add, sub or mul.
#define FINE(op, a, b) ((typeof((a) + (b)))-1 > 0 || !__builtin_##op##_overflow(a, b, &(typeof((a) + (b))){0}))
#define SIGNED(type) ((type)-1 < 0)
