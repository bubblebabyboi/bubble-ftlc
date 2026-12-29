#include "say.h"
#include <alloca.h>

APART void touch(void* p, int n) { u8* b = p; for (int k = 0; k < n; k += 1 + n / 50) b[k] = k * 7 + n; b[n - 1] = 99; }
APART u64 look(const void* p, int n) { const u8* b = p; u64 s = 0; for (int k = 0; k < n; k += 1 + n / 50) s = s * 31 + b[k]; return s + b[n - 1]; }
// Frames whose size and offsets do not fit into an instruction, with arguments on the stack behind them.
#define FRAME(size) APART u64 frame_##size(int a, int b, int c, int d, int e, int f, int g, int h, int i, i64 j) { \
    u64 first = a; char room[size]; int last = j; touch(room, size), touch(&last, 1); u64 s = look(room, size); room[a] = b, room[size - 1 - a] = c; \
    return s + room[a] + room[size - 1 - a] + first + d + e + f + g + h + i + j + (last & 0xFF00); }
#define EACH X(16) X(100) X(1000) X(1900) X(1980) X(2000) X(2032) X(2048) X(2100) X(4000) X(4096) X(5000) X(32768) X(65536) X(100000) X(1000000)
#define X FRAME
EACH
#undef X
APART u64 variable(int n) { u8 room[n]; touch(room, n); int two[n][3]; two[n - 1][2] = n, two[0][1] = 5; return look(room, n) + two[n - 1][2] + two[0][1] + sizeof two; }
APART u64 grows(int n) { u64 s = 0; for (int k = 1; k < n; ++k) { u8* p = alloca(k * 5); touch(p, k * 5), s += look(p, k * 5) + ((size_t)p % 16); } return s; }
APART u64 aligned(int n) {
    _Alignas(64) char a[70]; _Alignas(32) i64 b; char c; _Alignas(256) int d[3]; u8 v[n];
    touch(a, 70), touch(&b, 8), touch(&c, 1), touch(d, 12), touch(v, n);
    return ((size_t)a % 64) + ((size_t)&b % 32) + ((size_t)d % 256) + look(a, 70) + look(&b, 8) + look(&c, 1) + look(d, 12) + look(v, n);
}
APART u64 blocks(int n) { u64 s = 0; for (int k = 0; k < n; ++k) { { u8 a[3000]; touch(a, 3000 - k), s += look(a, 3000 - k); } { i64 b[300]; touch(b, 2400), s ^= look(b, 2400); } } return s; }
APART int leaf(int a) { int row[8]; for (int k = 0; k < 8; ++k) row[k] = a * k; return row[a & 7]; }

int main(void) {
#define X(size) take(frame_##size(3, 4, 5, 6, 7, 8, 9, 10, 11, 0x123456));
    EACH
    for (int n = 1; n < 5000; n += n / 2 + 1) take(variable(n));
    take(grows(40)), take(aligned(5)), take(aligned(300)), take(blocks(4)), take(leaf(5));
    say("frame");
}
