#include "say.h"
#include <string.h>

// Small pieces of work as they are found in real programs.
APART u32 crc(const u8* p, size_t n) {
    static u32 table[256];
    if (!table[1]) for (u32 k = 0; k < 256; ++k) { u32 c = k; for (int j = 0; j < 8; ++j) c = c & 1 ? c >> 1 ^ 0xEDB88320 : c >> 1; table[k] = c; }
    u32 c = ~0u;
    while (n--) c = table[(c ^ *p++) & 255] ^ c >> 8;
    return ~c;
}
#define TURN(v, n) ((v) >> (n) | (v) << (32 - (n)))
APART void sha256(const u8* p, size_t n, u32* h) {
    static u32 k[64];
    static const u32 start[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    if (!k[0]) for (int c = 2, m = 0; m < 64; ++c) { // the first 32 bits of the cube roots of the primes
        int prime = 1;
        for (int d = 2; d * d <= c; ++d) if (c % d == 0) prime = 0;
        if (!prime) continue;
        u64 low = 0, high = (u64)8 << 32;
        while (high - low > 1) { u64 mid = (low + high) / 2; if ((unsigned __int128)mid * mid * mid >> 96 >= (unsigned)c) high = mid; else low = mid; }
        k[m++] = low;
    }
    memcpy(h, start, 32);
    u8 block[64];
    for (size_t at = 0, end = 0; !end || at <= n + 8; at += 64) {
        for (int j = 0; j < 64; ++j) block[j] = at + j < n ? p[at + j] : at + j == n ? 0x80 : 0;
        if (at + 64 >= n + 9) { end = 1; for (int j = 0; j < 8; ++j) block[63 - j] = (u64)n * 8 >> 8 * j; }
        u32 w[64], s[8];
        for (int j = 0; j < 16; ++j) w[j] = (u32)block[4 * j] << 24 | block[4 * j + 1] << 16 | block[4 * j + 2] << 8 | block[4 * j + 3];
        for (int j = 16; j < 64; ++j) w[j] = w[j - 16] + w[j - 7] + (TURN(w[j - 15], 7) ^ TURN(w[j - 15], 18) ^ w[j - 15] >> 3) + (TURN(w[j - 2], 17) ^ TURN(w[j - 2], 19) ^ w[j - 2] >> 10);
        memcpy(s, h, 32);
        for (int j = 0; j < 64; ++j) {
            u32 a = s[7] + (TURN(s[4], 6) ^ TURN(s[4], 11) ^ TURN(s[4], 25)) + ((s[4] & s[5]) ^ (~s[4] & s[6])) + k[j] + w[j];
            u32 b = (TURN(s[0], 2) ^ TURN(s[0], 13) ^ TURN(s[0], 22)) + ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
            memmove(s + 1, s, 28), s[4] += a, s[0] = a + b;
        }
        for (int j = 0; j < 8; ++j) h[j] += s[j];
        if (end) break;
    }
}
APART int sieve(int n) { static char no[20000]; int count = 0; for (int k = 2; k < n; ++k) if (!no[k]) { ++count; for (int j = k * 2; j < n; j += k) no[j] = 1; } return count; }
APART int factorial(int n, u32* digits) { int size = 1; digits[0] = 1; for (int k = 2; k <= n; ++k) { u64 over = 0; for (int j = 0; j < size; ++j) over += (u64)digits[j] * k, digits[j] = over % 1000000000, over /= 1000000000; while (over) digits[size++] = over % 1000000000, over /= 1000000000; } return size; }
APART int distance(const char* a, const char* b) { int n = strlen(b), row[n + 1]; for (int k = 0; k <= n; ++k) row[k] = k; for (int i = 1; *a; ++a, ++i) { int corner = row[0]; row[0] = i; for (int j = 1; j <= n; ++j) { int up = row[j], best = corner + (*a != b[j - 1]); if (up + 1 < best) best = up + 1; if (row[j - 1] + 1 < best) best = row[j - 1] + 1; row[j] = best, corner = up; } } return row[n]; }
APART void matrix(int n, const int a[n][n], const int b[n][n], int r[n][n]) { for (int i = 0; i < n; ++i) for (int j = 0; j < n; ++j) { int s = 0; for (int k = 0; k < n; ++k) s += a[i][k] * b[k][j]; r[i][j] = s; } }
APART void heap_sort(int* p, int n) { for (int from = n / 2, end = n; end > 1;) { int v; if (from) v = p[--from]; else v = p[--end], p[end] = p[0]; int k = from; for (int c; (c = 2 * k + 1) < end; k = c) { if (c + 1 < end && p[c + 1] > p[c]) ++c; if (p[c] <= v) break; p[k] = p[c]; } p[k] = v; } }
APART int pack(const u8* p, int n, u8* to) { // pieces that were there before: distance and length
    int size = 0;
    for (int k = 0; k < n;) {
        int best = 0, where = 0;
        for (int j = k > 200 ? k - 200 : 0; j < k; ++j) { int l = 0; while (k + l < n && l < 100 && p[j + l] == p[k + l]) ++l; if (l > best) best = l, where = k - j; }
        if (best > 2) to[size++] = 128 + best, to[size++] = where, k += best; else to[size++] = p[k++] & 127;
    }
    return size;
}
APART int unpack(const u8* p, int n, u8* to) { int size = 0; for (int k = 0; k < n;) if (p[k] & 128) { int l = p[k++] - 128, d = p[k++]; while (l--) to[size] = to[size - d], ++size; } else to[size++] = p[k++]; return size; }
APART int life(int rounds) { static u8 now[34][34], next[34][34]; memset(now, 0, sizeof now); now[10][11] = now[11][12] = now[12][10] = now[12][11] = now[12][12] = now[20][20] = now[20][21] = now[20][22] = 1; int alive = 0; while (rounds--) { alive = 0; for (int i = 1; i < 33; ++i) for (int j = 1; j < 33; ++j) { int c = -now[i][j]; for (int k = 0; k < 9; ++k) c += now[i - 1 + k / 3][j - 1 + k % 3]; next[i][j] = c == 3 || (c == 2 && now[i][j]), alive += next[i][j] * i; } memcpy(now, next, sizeof now); } return alive; }
APART int mandelbrot(void) { int s = 0; for (int y = -20; y < 20; ++y) for (int x = -40; x < 20; ++x) { i64 a = 0, b = 0; int n = 0; while (n < 60 && a * a + b * b < (i64)4 << 32) { i64 t = ((a * a - b * b) >> 16) + x * 3000; b = (a * b >> 15) + y * 3000, a = t, ++n; } s = s * 3 + n & 0xFFFFFF; } return s; }
APART int words(const char* s) { struct { char name[12]; int count; } table[64] = {}; int r = 0; while (*s) { char w[12] = {}; int n = 0; u32 h = 5381; while (*s && *s != ' ') { if (n < 11) w[n++] = *s | 32; h = h * 33 + (*s++ | 32); } while (*s == ' ') ++s; for (h &= 63; table[h].count && strcmp(table[h].name, w); h = (h + 1) & 63); strcpy(table[h].name, w), r += ++table[h].count * (h + 1); } return r; }

int main(void) {
    static const char text[] = "the quick brown fox jumps over the lazy dog and the dog jumps over the Quick brown fox, which is lazy and the other is the quick one";
    take(crc((const u8*)text, sizeof text - 1)), take(crc((const u8*)"123456789", 9));
    u32 h[8], digits[60];
    for (int n = 0; n < sizeof text; n += 11) { sha256((const u8*)text, n, h); for (int k = 0; k < 8; ++k) take(h[k]); }
    take(sieve(20000));
    for (int k = factorial(100, digits); k--;) take(digits[k]);
    take(distance("intention of the test", "execution of a text"));
    int a[12][12], b[12][12], r[12][12], *flat = &r[0][0];
    for (int k = 0; k < 144; ++k) a[k / 12][k % 12] = k * 7 % 13, b[k / 12][k % 12] = k * 5 % 11 - 5;
    matrix(12, a, b, r);
    for (int k = 0; k < 144; ++k) take(flat[k]);
    int numbers[500];
    for (int k = 0; k < 500; ++k) numbers[k] = k * 7919 % 1009 - 400;
    heap_sort(numbers, 500);
    for (int k = 0; k < 500; ++k) take(numbers[k]);
    u8 small[300], back[300];
    int n = pack((const u8*)text, sizeof text, small);
    take(n), take(unpack(small, n, back)), take(!memcmp(back, text, sizeof text)), take(life(50)), take(mandelbrot()), take(words(text));
    line("crc 123456789", crc((const u8*)"123456789", 9)), sha256((const u8*)"abc", 3, h), line("sha256 abc", (u64)h[0] << 32 | h[1]);
    say("programs");
}
