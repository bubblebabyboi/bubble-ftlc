// MIT License, see LICENSE
// Runs a static RV64 ELF program: Linux programs (their system calls go to this system) and those of the Slopcore SDK, which
// talk to a UART. For testing the rv64 back end. Like Slopcore it stops at a misaligned load or store.
// Usage: rv64_run [-c] [-t] program [arguments]     -c prints the number of instructions, -t every address that runs
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int32_t i32;
typedef int64_t i64;
typedef unsigned __int128 u128;
typedef __int128 i128;

static const u64 room = u64{1} << 33; // the program's addresses: 8 GiB, touched only where it uses them
static u8* ram;
static u64 x[32], f[32], pc, done, reserved = ~u64{0}, csr[4096], brk_at, map_at = 0x140000000;
static bool counts, traces;

static void finish(int code) {
    fflush(stdout);
    if (counts) fprintf(stderr, "instructions: %llu\n", (unsigned long long)done);
    _exit(code);
}
[[noreturn]] static void stop(const char* why, u64 v) {
    fflush(stdout);
    fprintf(stderr, "rv64_run: %s 0x%llx at pc 0x%llx, ra 0x%llx, sp 0x%llx, after %llu instructions\n", why, (unsigned long long)v,
            (unsigned long long)pc, (unsigned long long)x[1], (unsigned long long)x[2], (unsigned long long)done);
    _exit(125);
}
static u64 load(u64 a, u32 n) {
    if (a & (n - 1)) stop("misaligned load of", a);
    if (a - 0x10000000 < 0x100) return (a & 7) == 5 ? 0x60 : 0; // the UART is ready
    if (a - 0x02000000 < 0x10000) return done;                 // the timer
    if (a < 0x1000 || a >= room) stop("load of", a);
    u64 v = 0;
    memcpy(&v, ram + a, n);
    return v;
}
static void store(u64 a, u64 v, u32 n) {
    if (a & (n - 1)) stop("misaligned store to", a);
    if (a - 0x10000000 < 0x100) return void(a == 0x10000000 && putchar(int(v & 255)));
    if (a - 0x02000000 < 0x10000) return;
    if (a < 0x1000 || a >= room) stop("store to", a);
    memcpy(ram + a, &v, n);
}
static i64 sx(u64 v, u32 bits) { return i64(v << (64 - bits)) >> (64 - bits); }
static double D(u32 r) { double d; memcpy(&d, &f[r], 8); return d; }
static float S(u32 r) {
    if (f[r] >> 32 != 0xFFFFFFFF) return NAN; // not a boxed float
    float s; memcpy(&s, &f[r], 4); return s;
}
static void set(u32 r, double d) { memcpy(&f[r], &d, 8); if (d != d) f[r] = 0x7FF8000000000000; }
static void set(u32 r, float s) { u32 w; memcpy(&w, &s, 4); if (s != s) w = 0x7FC00000; f[r] = 0xFFFFFFFF00000000 | w; }
template <class T> static T rounded(T v, u32 rm) {
    if (rm == 7) rm = csr[3] >> 5 & 7;
    return rm == 0 ? T(rint(v)) : rm == 1 ? T(trunc(v)) : rm == 2 ? T(floor(v)) : rm == 3 ? T(ceil(v)) : T(round(v));
}
template <class T> static u64 to_int(T v, u32 kind, u32 rm) {
    if (v != v) return kind == 0 ? 0x7FFFFFFF : kind == 1 ? ~u64{0} : kind == 2 ? u64(INT64_MAX) : ~u64{0};
    v = rounded(v, rm);
    switch (kind) {
        case 0: return u64(i64(v >= T(2147483648.0) ? INT32_MAX : v < T(-2147483648.0) ? INT32_MIN : i32(v)));
        case 1: return u64(i64(i32(v >= T(4294967296.0) ? ~0u : v <= 0 ? 0u : u32(v))));
        case 2: return u64(v >= T(0x1p63) ? INT64_MAX : v < T(-0x1p63) ? INT64_MIN : i64(v));
        default: return v >= T(0x1p64) ? ~u64{0} : v <= 0 ? 0 : u64(v);
    }
}
template <class T> static u64 fclass(T v) {
    bool n = signbit(v);
    switch (fpclassify(v)) {
        case FP_INFINITE: return n ? 1 : 1 << 7;
        case FP_NORMAL: return n ? 1 << 1 : 1 << 6;
        case FP_SUBNORMAL: return n ? 1 << 2 : 1 << 5;
        case FP_ZERO: return n ? 1 << 3 : 1 << 4;
        default: return 1 << 9;
    }
}
template <class T> static void float_op(u32 w, T (*get)(u32)) {
    u32 d = w >> 7 & 31, a = w >> 15 & 31, b = w >> 20 & 31, rm = w >> 12 & 7;
    T p = get(a), q = get(b);
    const u64 sign = sizeof(T) == 8 ? u64{1} << 63 : u64{1} << 31;
    u64 fa = sizeof(T) == 8 || f[a] >> 32 == 0xFFFFFFFF ? f[a] : 0xFFFFFFFF7FC00000, fb = sizeof(T) == 8 || f[b] >> 32 == 0xFFFFFFFF ? f[b] : 0xFFFFFFFF7FC00000;
    u64 out = 0;
    switch (w >> 27) {
        case 0: return set(d, T(p + q));
        case 1: return set(d, T(p - q));
        case 2: return set(d, T(p * q));
        case 3: return set(d, T(p / q));
        case 11: return set(d, T(sizeof(T) == 8 ? sqrt(p) : sqrtf(float(p))));
        case 4: f[d] = (fa & ~sign) | ((rm == 0 ? fb : rm == 1 ? ~fb : fa ^ fb) & sign); return;
        case 5: {
            bool less = p < q || (p == q && signbit(p));
            if (p != p || q != q) return p != p && q != q ? set(d, T(NAN)) : void(f[d] = p != p ? fb : fa);
            f[d] = less == (rm == 0) ? fa : fb;
            if (p == q && signbit(p) == signbit(q)) f[d] = fa;
            return;
        }
        case 8: return sizeof(T) == 8 ? set(d, double(S(a))) : set(d, float(D(a)));
        case 20: out = rm == 2 ? p == q : rm == 1 ? p < q : p <= q; break;
        case 24: out = to_int(p, b, rm); break;
        case 26: return set(d, b == 0 ? T(i32(x[a])) : b == 1 ? T(u32(x[a])) : b == 2 ? T(i64(x[a])) : T(x[a]));
        case 28: out = rm == 1 ? fclass(p) : sizeof(T) == 8 ? f[a] : u64(i64(i32(f[a]))); break;
        case 30: f[d] = sizeof(T) == 8 ? x[a] : 0xFFFFFFFF00000000 | u32(x[a]); return;
        default: stop("unknown float instruction", w);
    }
    if (d) x[d] = out;
}

static u64 alu(u32 w, u64 a, u64 b, bool word) {
    u32 f3 = w >> 12 & 7, f7 = w >> 25, n = u32(b & (word ? 31 : 63)), bits = word ? 32 : 64;
    u64 r = 0;
    if (word && !(f7 == 4 || f7 == 16)) a = f3 == 5 && f7 == 32 ? u64(i64(i32(a))) : u32(a), b = f7 == 32 && f3 == 5 ? b : u32(b);
    switch (f7 << 3 | f3) {
        case 0: r = a + b; break;
        case 1: r = a << n; break;
        case 2: r = i64(a) < i64(b); break;
        case 3: r = a < b; break;
        case 4: r = a ^ b; break;
        case 5: r = a >> n; break;
        case 6: r = a | b; break;
        case 7: r = a & b; break;
        case 32 << 3 | 0: r = a - b; break;
        case 32 << 3 | 5: r = u64(i64(a) >> n); break;
        case 32 << 3 | 7: r = a & ~b; break;
        case 32 << 3 | 6: r = a | ~b; break;
        case 32 << 3 | 4: r = ~(a ^ b); break;
        case 1 << 3 | 0: r = a * b; break;
        case 1 << 3 | 1: r = u64(i128(i64(a)) * i64(b) >> 64); break;
        case 1 << 3 | 2: r = u64(i128(i64(a)) * i128(b) >> 64); break;
        case 1 << 3 | 3: r = u64(u128(a) * b >> 64); break;
        case 1 << 3 | 4: {
            i64 p = word ? i32(a) : i64(a), q = word ? i32(b) : i64(b);
            r = !q ? ~u64{0} : q == -1 ? 0 - u64(p) : u64(p / q);
            break;
        }
        case 1 << 3 | 5: r = b ? a / b : ~u64{0}; break;
        case 1 << 3 | 6: {
            i64 p = word ? i32(a) : i64(a), q = word ? i32(b) : i64(b);
            r = !q ? u64(p) : q == -1 ? 0 : u64(p % q);
            break;
        }
        case 1 << 3 | 7: r = b ? a % b : a; break;
        case 48 << 3 | 1: r = n ? a << n | (word ? u32(a) : a) >> (bits - n) : a; break;
        case 48 << 3 | 5: r = n ? a >> n | a << (bits - n) : a; break;
        case 5 << 3 | 1: case 5 << 3 | 2: case 5 << 3 | 3: {
            for (u32 k = 0; k < 64; ++k) r ^= f3 == 1 ? (b >> k & 1 ? a << k : 0) : f3 == 3 ? (b >> k & 1 && k ? a >> (64 - k) : 0) : (b >> k & 1 ? a >> (63 - k) : 0);
            break;
        }
        case 5 << 3 | 4: r = i64(a) < i64(b) ? a : b; break;
        case 5 << 3 | 5: r = a < b ? a : b; break;
        case 5 << 3 | 6: r = i64(a) > i64(b) ? a : b; break;
        case 5 << 3 | 7: r = a > b ? a : b; break;
        case 16 << 3 | 2: r = b + ((word ? u32(a) : a) << 1); break;
        case 16 << 3 | 4: r = b + ((word ? u32(a) : a) << 2); break;
        case 16 << 3 | 6: r = b + ((word ? u32(a) : a) << 3); break;
        case 36 << 3 | 1: r = a & ~(u64{1} << n); break;
        case 36 << 3 | 5: r = a >> n & 1; break;
        case 52 << 3 | 1: r = a ^ u64{1} << n; break;
        case 20 << 3 | 1: r = a | u64{1} << n; break;
        case 7 << 3 | 5: r = b ? a : 0; break;
        case 7 << 3 | 7: r = b ? 0 : a; break;
        case 4 << 3 | 0: if (word) return b + u32(a); [[fallthrough]];
        case 4 << 3 | 4:
            if (word) return u16(a); // zext.h
            [[fallthrough]];
        default: stop("unknown instruction", w);
    }
    return word && f7 != 16 ? u64(i64(i32(r))) : r;
}
static u64 alu_imm(u32 w, u64 a, bool word) {
    i64 k = i32(w) >> 20;
    u32 f3 = w >> 12 & 7, n = u32(k) & 63, kind = u32(k) >> 6 & 63;
    switch (f3) {
        case 0: return word ? u64(i64(i32(u32(a) + u32(k)))) : a + u64(k);
        case 2: return i64(a) < k;
        case 3: return a < u64(k);
        case 4: return a ^ u64(k);
        case 6: return a | u64(k);
        case 7: return a & u64(k);
        case 1:
            switch (kind) {
                case 0: return word ? u64(i64(i32(u32(a) << n))) : a << n;
                case 2: if (word) return u64(u32(a)) << n; break;
                case 10: return a | u64{1} << n;
                case 18: return a & ~(u64{1} << n);
                case 26: return a ^ u64{1} << n;
                case 24:
                    if (n == 4) return u64(sx(a, 8));
                    if (n == 5) return u64(sx(a, 16));
                    if (word) return n == 0 ? (u32(a) ? __builtin_clz(u32(a)) : 32) : n == 1 ? (u32(a) ? __builtin_ctz(u32(a)) : 32) : __builtin_popcount(u32(a));
                    return n == 0 ? (a ? __builtin_clzll(a) : 64) : n == 1 ? (a ? __builtin_ctzll(a) : 64) : __builtin_popcountll(a);
                default: break;
            }
            break;
        case 5:
            switch (kind) {
                case 0: return word ? u64(i64(i32(u32(a) >> n))) : a >> n;
                case 16: return word ? u64(i64(i32(a) >> n)) : u64(i64(a) >> n);
                case 18: return a >> n & 1;
                case 24: return word ? u64(i64(i32(n ? u32(a) >> n | u32(a) << (32 - n) : u32(a)))) : n ? a >> n | a << (64 - n) : a;
                case 26: if (n == 56) return __builtin_bswap64(a); break;
                case 10:
                    if (n == 7) {
                        u64 r = 0;
                        for (u32 j = 0; j < 64; j += 8)
                            if (a >> j & 255) r |= u64{255} << j;
                        return r;
                    }
                    break;
                default: break;
            }
            break;
        default: break;
    }
    stop("unknown instruction", w);
}

static void linux_call() {
    char* at0 = reinterpret_cast<char*>(ram) + x[10];
    auto put = [&](u64 at, u64 v) { memcpy(ram + at, &v, 8); };
    auto result = [&](i64 r) { x[10] = r < 0 ? u64(-i64(errno)) : u64(r); };
    switch (x[17]) {
        case 93: case 94: finish(int(x[10] & 255)); break;
        case 64: fflush(stdout); return result(write(int(x[10]), ram + x[11], x[12]));
        case 63: return result(read(int(x[10]), ram + x[11], x[12]));
        case 66: {
            fflush(stdout);
            i64 sum = 0;
            for (u64 k = 0; k < x[12]; ++k) {
                u64 v[2];
                memcpy(v, ram + x[11] + 16 * k, 16);
                i64 n = write(int(x[10]), ram + v[0], v[1]);
                if (n < 0) return result(n);
                sum += n;
            }
            return result(sum);
        }
        case 56: {
            int l = int(x[12]), o = (l & 3) | (l & 0100 ? O_CREAT : 0) | (l & 0200 ? O_EXCL : 0) | (l & 01000 ? O_TRUNC : 0) | (l & 02000 ? O_APPEND : 0);
            return result(open(reinterpret_cast<char*>(ram) + x[11], o, int(x[13])));
        }
        case 57: return result(close(int(x[10])));
        case 62: return result(lseek(int(x[10]), i64(x[11]), int(x[12])));
        case 214: if (x[10] > brk_at) brk_at = x[10]; x[10] = brk_at; return;
        case 222: {
            u64 n = (x[11] + 4095) & ~u64{4095}, at = x[13] & 16 ? x[10] : (map_at + 0xFFFF) & ~u64{0xFFFF};
            if (!(x[13] & 32) || at + n >= room - 0x10000000) return void(x[10] = u64(-12));
            if (x[13] & 16) memset(ram + at, 0, n);
            else map_at = at + n;
            x[10] = at;
            return;
        }
        case 215: memset(ram + x[10], 0, x[11] < u64{1} << 26 ? x[11] : 0); [[fallthrough]];
        case 96: case 99: case 134: case 135: case 226: case 233: case 132: x[10] = x[17] == 96; return;
        case 113: {
            timespec t;
            clock_gettime(x[10] == 0 ? CLOCK_REALTIME : CLOCK_MONOTONIC, &t);
            put(x[11], u64(t.tv_sec)), put(x[11] + 8, u64(t.tv_nsec));
            x[10] = 0;
            return;
        }
        case 278: for (u64 k = 0; k < x[11]; ++k) at0[k] = char(k * 37 + 11); x[10] = x[11]; return;
        case 172: case 178: x[10] = 1; return;
        case 80: {
            struct stat s;
            if (fstat(int(x[10]), &s) < 0) return result(-1);
            u64 o[16] = {u64(s.st_dev), u64(s.st_ino), u64(s.st_mode) | u64(s.st_nlink) << 32, 0, 0, 0, u64(s.st_size), 4096, u64(s.st_blocks)};
            memcpy(ram + x[11], o, 128);
            x[10] = 0;
            return;
        }
        default:
            if (getenv("RV64_CALLS")) fprintf(stderr, "rv64_run: system call %llu is not there\n", (unsigned long long)x[17]);
            x[10] = u64(-38);
    }
}

// The 32-bit form of a compressed instruction.
static u32 expand(u32 c) {
    auto bit = [&](u32 from, u32 n, u32 to) { return (c >> from & ((1u << n) - 1)) << to; };
    u32 rd = c >> 7 & 31, r2 = c >> 2 & 31, a = 8 + (c >> 7 & 7), b = 8 + (c >> 2 & 7);
    auto I = [](u32 op, u32 f3, u32 d, u32 s, u32 imm) { return op | d << 7 | f3 << 12 | s << 15 | (imm & 0xFFF) << 20; };
    auto St = [](u32 op, u32 f3, u32 s, u32 v, u32 imm) { return op | (imm & 31) << 7 | f3 << 12 | s << 15 | v << 20 | (imm >> 5 & 127) << 25; };
    auto R = [](u32 op, u32 f3, u32 f7, u32 d, u32 s, u32 t) { return op | d << 7 | f3 << 12 | s << 15 | t << 20 | f7 << 25; };
    u32 imm6 = u32(sx(bit(12, 1, 5) | r2, 6)), sh = bit(12, 1, 5) | r2;
    u32 d8 = bit(10, 3, 3) | bit(5, 2, 6), w4 = bit(10, 3, 3) | bit(6, 1, 2) | bit(5, 1, 6);
    switch ((c & 3) << 3 | c >> 13) {
        case 0: { u32 k = bit(11, 2, 4) | bit(7, 4, 6) | bit(6, 1, 2) | bit(5, 1, 3); return k ? I(0x13, 0, b, 2, k) : 0; }
        case 1: return I(0x07, 3, b, a, d8);
        case 2: return I(0x03, 2, b, a, w4);
        case 3: return I(0x03, 3, b, a, d8);
        case 4: {
            u32 k = bit(6, 1, 0) | bit(5, 1, 1), h = bit(5, 1, 1);
            switch (c >> 10 & 7) {
                case 0: return I(0x03, 4, b, a, k);
                case 1: return I(0x03, c >> 6 & 1 ? 1 : 5, b, a, h);
                case 2: return St(0x23, 0, a, b, k);
                case 3: return St(0x23, 1, a, b, h);
                default: return 0;
            }
        }
        case 5: return St(0x27, 3, a, b, d8);
        case 6: return St(0x23, 2, a, b, w4);
        case 7: return St(0x23, 3, a, b, d8);
        case 8: return I(0x13, 0, rd, rd, imm6);
        case 9: return I(0x1B, 0, rd, rd, imm6);
        case 10: return I(0x13, 0, rd, 0, imm6);
        case 11:
            if (rd == 2) return I(0x13, 0, 2, 2, u32(sx(bit(12, 1, 9) | bit(6, 1, 4) | bit(5, 1, 6) | bit(3, 2, 7) | bit(2, 1, 5), 10)));
            return 0x37 | rd << 7 | imm6 << 12;
        case 12:
            switch (c >> 10 & 3) {
                case 0: return I(0x13, 5, a, a, sh);
                case 1: return I(0x13, 5, a, a, sh | 0x400);
                case 2: return I(0x13, 7, a, a, imm6);
                default:
                    if (!(c >> 12 & 1)) {
                        static const u8 f3[] = {0, 4, 6, 7};
                        u32 k = c >> 5 & 3;
                        return R(0x33, f3[k], k ? 0 : 32, a, a, b);
                    }
                    switch (c >> 5 & 3) {
                        case 0: return R(0x3B, 0, 32, a, a, b);
                        case 1: return R(0x3B, 0, 0, a, a, b);
                        case 2: return R(0x33, 0, 1, a, a, b);
                        default:
                            switch (c >> 2 & 7) {
                                case 0: return I(0x13, 7, a, a, 255);
                                case 1: return I(0x13, 1, a, a, 0x604);
                                case 2: return R(0x3B, 4, 4, a, a, 0);
                                case 3: return I(0x13, 1, a, a, 0x605);
                                case 4: return R(0x3B, 0, 4, a, a, 0);
                                case 5: return I(0x13, 4, a, a, 0xFFF);
                                default: return 0;
                            }
                    }
            }
        case 13: {
            u32 k = u32(sx(bit(12, 1, 11) | bit(11, 1, 4) | bit(9, 2, 8) | bit(8, 1, 10) | bit(7, 1, 6) | bit(6, 1, 7) | bit(3, 3, 1) | bit(2, 1, 5), 12));
            return 0x6F | (k >> 12 & 255) << 12 | (k >> 11 & 1) << 20 | (k >> 1 & 1023) << 21 | (k >> 20 & 1) << 31;
        }
        case 14: case 15: {
            u32 k = u32(sx(bit(12, 1, 8) | bit(10, 2, 3) | bit(5, 2, 6) | bit(3, 2, 1) | bit(2, 1, 5), 9));
            return 0x63 | (k >> 11 & 1) << 7 | (k >> 1 & 15) << 8 | (c >> 13 & 1) << 12 | a << 15 | (k >> 5 & 63) << 25 | (k >> 12 & 1) << 31;
        }
        case 16: return I(0x13, 1, rd, rd, sh);
        case 17: return I(0x07, 3, rd, 2, bit(12, 1, 5) | bit(5, 2, 3) | bit(2, 3, 6));
        case 18: return I(0x03, 2, rd, 2, bit(12, 1, 5) | bit(4, 3, 2) | bit(2, 2, 6));
        case 19: return I(0x03, 3, rd, 2, bit(12, 1, 5) | bit(5, 2, 3) | bit(2, 3, 6));
        case 20:
            if (!(c >> 12 & 1)) return r2 ? R(0x33, 0, 0, rd, 0, r2) : I(0x67, 0, 0, rd, 0);
            return r2 ? R(0x33, 0, 0, rd, rd, r2) : rd ? I(0x67, 0, 1, rd, 0) : 0x100073;
        case 21: return St(0x27, 3, 2, r2, bit(10, 3, 3) | bit(7, 3, 6));
        case 22: return St(0x23, 2, 2, r2, bit(9, 4, 2) | bit(7, 2, 6));
        case 23: return St(0x23, 3, 2, r2, bit(10, 3, 3) | bit(7, 3, 6));
        default: return 0;
    }
}

static u64 csr_read(u32 n) {
    if (n == 1) return csr[3] & 31;
    if (n == 2) return csr[3] >> 5 & 7;
    if (n == 0xC00 || n == 0xC02 || n == 0xB00 || n == 0xB02 || n == 0xC01) return done;
    return csr[n];
}
static void csr_write(u32 n, u64 v) {
    if (n == 1) csr[3] = (csr[3] & ~u64{31}) | (v & 31);
    else if (n == 2) csr[3] = (csr[3] & 31) | (v & 7) << 5;
    else csr[n] = v;
}

[[noreturn]] static void run() {
    for (;; ++done) {
        u32 w = 0;
        if (pc & 1 || pc < 0x1000 || pc >= room) stop("jump to", pc);
        memcpy(&w, ram + pc, 4);
        u64 next = pc + 4;
        if ((w & 3) != 3) {
            u32 c = w & 0xFFFF;
            if (!(w = expand(c))) stop("unknown compressed instruction", c);
            next = pc + 2;
        }
        if (traces) fprintf(stderr, "%llx %08x\n", (unsigned long long)pc, w);
        u32 d = w >> 7 & 31, f3 = w >> 12 & 7;
        u64 a = x[w >> 15 & 31], b = x[w >> 20 & 31];
        i64 imm = i32(w) >> 20, off = (i32(w) >> 25) * 32 | (w >> 7 & 31);
        switch (w & 0x7F) {
            case 0x03: { u32 n = f3 & 3; u64 v = load(a + u64(imm), 1u << n); x[d] = f3 & 4 ? v : u64(sx(v, 8u << n)); break; }
            case 0x07: { u64 v = load(a + u64(imm), 1u << f3); f[d] = f3 == 2 ? v | 0xFFFFFFFF00000000 : v; break; }
            case 0x23: store(a + u64(off), b, 1u << f3); break;
            case 0x27: store(a + u64(off), f[w >> 20 & 31], 1u << f3); break;
            case 0x13: x[d] = alu_imm(w, a, false); break;
            case 0x1B: x[d] = alu_imm(w, a, true); break;
            case 0x33: x[d] = alu(w, a, b, false); break;
            case 0x3B: x[d] = alu(w, a, b, true); break;
            case 0x37: x[d] = u64(i64(i32(w & 0xFFFFF000))); break;
            case 0x17: x[d] = pc + u64(i64(i32(w & 0xFFFFF000))); break;
            case 0x6F: x[d] = next, next = pc + u64(sx(u64(w >> 31) << 20 | (w >> 12 & 255) << 12 | (w >> 20 & 1) << 11 | (w >> 21 & 1023) << 1, 21)); break;
            case 0x67: x[d] = next, next = (a + u64(imm)) & ~u64{1}; break;
            case 0x63: {
                bool t = f3 < 2 ? a == b : f3 < 6 ? i64(a) < i64(b) : a < b;
                if (t != bool(f3 & 1)) next = pc + u64(sx(u64(w >> 31) << 12 | (w >> 7 & 1) << 11 | (w >> 25 & 63) << 5 | (w >> 8 & 15) << 1, 13));
                break;
            }
            case 0x0F: break;
            case 0x2F: {
                u32 n = 1u << f3, op = w >> 27;
                if (n != 4 && n != 8) stop("unknown atomic", w);
                if (op == 3) {
                    bool ok = reserved == a;
                    if (ok) store(a, b, n);
                    reserved = ~u64{0}, x[d] = !ok;
                    break;
                }
                u64 v = u64(sx(load(a, n), 8 * n)), r = 0;
                x[d] = v;
                if (op == 2) { reserved = a; break; }
                switch (op) {
                    case 0: r = v + b; break;
                    case 1: r = b; break;
                    case 4: r = v ^ b; break;
                    case 8: r = v | b; break;
                    case 12: r = v & b; break;
                    default: stop("unknown atomic", w);
                }
                store(a, r, n);
                break;
            }
            case 0x43: case 0x47: case 0x4B: case 0x4F: {
                u32 p = w >> 15 & 31, q = w >> 20 & 31, r = w >> 27;
                bool minus = w & 8, less = bool(w & 4) != minus;
                if (w >> 25 & 1) set(d, fma(minus ? -D(p) : D(p), D(q), less ? -D(r) : D(r)));
                else set(d, fmaf(minus ? -S(p) : S(p), S(q), less ? -S(r) : S(r)));
                break;
            }
            case 0x53:
                if (w >> 25 & 1) float_op<double>(w, D);
                else float_op<float>(w, S);
                break;
            case 0x73: {
                if (w == 0x73) { linux_call(); break; }
                if (w == 0x100073) stop("ebreak, code", x[10]);
                if (w == 0x10500073) finish(0); // wfi
                if (!f3) stop("unknown system instruction", w);
                u32 n = w >> 20;
                u64 v = csr_read(n), s = f3 & 4 ? w >> 15 & 31 : a;
                if ((f3 & 3) == 1) csr_write(n, s);
                else if (w >> 15 & 31) csr_write(n, (f3 & 3) == 2 ? v | s : v & ~s);
                x[d] = v;
                break;
            }
            default: stop("unknown instruction", w);
        }
        x[0] = 0;
        pc = next;
    }
}

int main(int argc, char** argv) {
    int k = 1;
    for (; k < argc && argv[k][0] == '-'; ++k) (argv[k][1] == 'c' ? counts : traces) = true;
    if (k >= argc) return fprintf(stderr, "usage: rv64_run [-c] [-t] program [arguments]\n"), 2;
    ram = static_cast<u8*>(mmap(nullptr, room, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0));
    if (ram == MAP_FAILED) return perror("mmap"), 2;
    int fd = open(argv[k], O_RDONLY);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) < 0) return perror(argv[k]), 2;
    u8* e = static_cast<u8*>(mmap(nullptr, size_t(st.st_size), PROT_READ, MAP_PRIVATE, fd, 0));
    if (e == MAP_FAILED || st.st_size < 64 || memcmp(e, "\177ELF\2\1", 6) || e[18] != 243) return fprintf(stderr, "%s: not an RV64 program\n", argv[k]), 2;
    u64 at;
    u16 n;
    memcpy(&pc, e + 24, 8), memcpy(&at, e + 32, 8), memcpy(&n, e + 56, 2);
    for (u32 j = 0; j < n; ++j) {
        u32 type;
        u64 v[6];
        memcpy(&type, e + at + 56 * j, 4), memcpy(v, e + at + 56 * j + 8, 48);
        if (type != 1) continue;
        if (v[1] + v[4] >= room || v[0] + v[3] > u64(st.st_size)) return fprintf(stderr, "%s: a segment out of range\n", argv[k]), 2;
        memcpy(ram + v[1], e + v[0], v[3]);
        if (v[1] + v[4] > brk_at) brk_at = (v[1] + v[4] + 4095) & ~u64{4095};
    }
    // The stack as Linux leaves it: argc, argv, environment, auxiliary values.
    u64 sp = 0x1F0000000, text = sp, words[600], m = 0;
    words[m++] = u64(argc - k);
    for (int j = k; j < argc && m < 500; ++j) {
        size_t len = strlen(argv[j]) + 1;
        text -= len;
        memcpy(ram + text, argv[j], len);
        words[m++] = text;
    }
    words[m++] = 0, words[m++] = 0;
    text = (text - 16) & ~u64{15};
    for (u64 v : {u64{6}, u64{4096}, u64{25}, text, u64{0}, u64{0}}) words[m++] = v;
    x[2] = (text - 8 * m) & ~u64{15};
    memcpy(ram + x[2], words, 8 * m);
    run();
}
