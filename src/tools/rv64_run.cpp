// MIT License, see LICENSE
// Runs a static RV64 ELF program. For testing the rv64 back end. Like Slopcore it does not do misaligned loads and stores.
// - Linux programs: their system calls go to this system.
// - Programs for the bare core, which start at 0x80000000, as the Slopcore SDK makes them: machine mode with traps, timer and
//   UART. Every instruction takes one cycle. There are no caches, so no event counters, and no vectors.
//   The status is 1 if the program printed "SLOP TEST FAIL".
// Usage: rv64_run [-c] [-t] [-e] program [arguments]
//   -c prints the number of instructions, -t every address that runs, -e gives the program this one's environment
#include <errno.h>
#include <dirent.h>
#include <fcntl.h>
#include <fenv.h>
#include <limits.h>
#include <math.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <algorithm>
#include <initializer_list>
#include <vector>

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
static bool counts, traces, bare, failed;

// The bare core: its control registers by name, its timer and its UART.
enum : u32 { mstatus = 0x300, misa = 0x301, mie = 0x304, mtvec = 0x305, mepc = 0x341, mcause = 0x342, mtval = 0x343, mip = 0x344 };
static const u64 ram_at = 0x80000000, ram_size = u64{128} << 20;
static u64 slept, time_moved, time_due, soft_due, traps, interrupts, look_at = ~u64{0}; // look_at: when to look for an interrupt
static u64 cycles() { return done + slept; }
static u64 time_now() { return cycles() + time_moved; }

struct Trap { u64 cause, value; const char* what; };

[[noreturn]] static void finish(int code) {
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
static u64 pending() { return (soft_due ? 8 : 0) | (time_now() >= time_due ? 0x80 : 0); }
static void look_again() {
    look_at = !(csr[mstatus] & 8) ? ~u64{0} : csr[mie] & 8 && soft_due ? 0 : csr[mie] & 0x80 ? done + (time_due > time_now() ? time_due - time_now() : 0) : ~u64{0};
}
static void uart(int c) {
    static char line[16];
    static u32 n;
    static const char bad[] = "SLOP TEST FAIL";
    if (c == '\r') return;
    putchar(c);
    if (n < 14) line[n++] = char(c);
    if (n == 14 && !memcmp(line, bad, 14)) failed = true;
    if (c == '\n') n = 0;
}
static bool in_ram(u64 a) { return bare ? a - ram_at < ram_size : a >= 0x1000 && a < room; }
static u64 load(u64 a, u32 n) {
    if (a & (n - 1)) throw Trap{4, a, "misaligned load of"};
    u64 v = 0;
    if (in_ram(a)) memcpy(&v, ram + a, n);
    else if (!bare) throw Trap{5, a, "load of"};
    else if (a - 0x10000000 < 8) v = a == 0x10000005 ? 0x60 : 0; // the UART can always take a byte and never has one
    else if (a == 0x02000000) v = soft_due;
    else if (a == 0x02004000) v = time_due;
    else if (a == 0x0200BFF8) v = time_now();
    else throw Trap{5, a, "load of"};
    return v;
}
static void store(u64 a, u64 v, u32 n) {
    if (a & (n - 1)) throw Trap{6, a, "misaligned store to"};
    if (a >> 3 == reserved >> 3) reserved = ~u64{0};
    if (in_ram(a)) return void(memcpy(ram + a, &v, n));
    if (!bare) throw Trap{7, a, "store to"};
    if (a - 0x10000000 < 8) return void(a == 0x10000000 ? uart(int(v & 255)) : void());
    if (a == 0x02000000) soft_due = v & 1;
    else if (a == 0x02004000) time_due = v;
    else if (a == 0x0200BFF8) time_moved = v - cycles();
    else throw Trap{7, a, "store to"};
    look_again();
}
static i64 sx(u64 v, u32 bits) { return i64(v << (64 - bits)) >> (64 - bits); }
static double D(u32 r) { double d; memcpy(&d, &f[r], 8); return d; }
static float S(u32 r) {
    if (f[r] >> 32 != 0xFFFFFFFF) return NAN; // not a boxed float
    float s; memcpy(&s, &f[r], 4); return s;
}
static void set(u32 r, double d) { memcpy(&f[r], &d, 8); if (d != d) f[r] = 0x7FF8000000000000; }
static void set(u32 r, float s) { u32 w; memcpy(&w, &s, 4); if (s != s) w = 0x7FC00000; f[r] = 0xFFFFFFFF00000000 | w; }
// This system's own exception flags and rounding mode are the program's: arithmetic then gives the right ones by itself.
static const int host_flag[] = {FE_INEXACT, FE_UNDERFLOW, FE_OVERFLOW, FE_DIVBYZERO, FE_INVALID}; // in RISC-V's order
static const int host_mode[] = {FE_TONEAREST, FE_TOWARDZERO, FE_DOWNWARD, FE_UPWARD, FE_TONEAREST};
static u64 flags() {
    u64 r = 0;
    for (u32 k = 0; k < 5; ++k) r |= u64(fetestexcept(host_flag[k]) != 0) << k;
    return r;
}
static void set_flags(u64 v) {
    feclearexcept(FE_ALL_EXCEPT);
    for (u32 k = 0; k < 5; ++k)
        if (v >> k & 1) feraiseexcept(host_flag[k]);
}
static u32 rounding() { return u32(csr[3] >> 5 & 7); }
// Sets the rounding mode that instruction w asks for, until its end.
struct Rounding {
    u32 rm, usual = rounding();
    explicit Rounding(u32 w) : rm(w >> 12 & 7) {
        if (rm == 7) rm = usual;
        if (rm > 4) throw Trap{2, w, "bad rounding mode in"};
        if (rm != usual) fesetround(host_mode[rm]);
    }
    ~Rounding() { if (rm != usual && usual < 5) fesetround(host_mode[usual]); }
};
template <class T> static u64 to_int(T v, u32 kind, u32 rm) {
    T r = rm == 4 ? T(round(v)) : T(nearbyint(v)), top = kind == 0 ? T(0x1p31) : kind == 1 ? T(0x1p32) : kind == 2 ? T(0x1p63) : T(0x1p64);
    bool high = !(r < top), low = r < (kind & 1 ? T(0) : -top); // not a number counts as high
    if (high || low || r != v) feraiseexcept(high || low ? FE_INVALID : FE_INEXACT);
    if (high) return kind == 0 ? u64(INT32_MAX) : kind == 2 ? u64(INT64_MAX) : ~u64{0};
    if (low) return kind == 0 ? u64(i64(INT32_MIN)) : kind == 2 ? u64(INT64_MIN) : 0;
    return kind == 3 ? u64(r) : kind == 1 ? u64(i64(i32(u32(r)))) : u64(i64(r));
}
// The bits of a number: comparing it would already raise a flag for a signaling NaN.
struct Bits {
    u64 exponent, fraction, top, quiet;
    bool minus;
    explicit Bits(double v) { u64 w; memcpy(&w, &v, 8); exponent = w >> 52 & 2047, fraction = w << 12, top = 2047, quiet = w >> 51 & 1, minus = w >> 63; }
    explicit Bits(float v) { u32 w; memcpy(&w, &v, 4); exponent = w >> 23 & 255, fraction = w << 9, top = 255, quiet = w >> 22 & 1, minus = w >> 31; }
    bool signals() const { return exponent == top && fraction && !quiet; }
};
static u64 fclass(Bits v) {
    if (v.exponent == v.top && v.fraction) return v.quiet ? 1 << 9 : 1 << 8;
    u32 k = v.exponent == v.top ? 0 : v.exponent ? 1 : v.fraction ? 2 : 3; // infinite, normal, subnormal, zero
    return 1u << (v.minus ? k : 7 - k);
}
// The instructions that round.
template <class T> static void rounded_op(u32 w, T p, T q) {
    u32 d = w >> 7 & 31, a = w >> 15 & 31, b = w >> 20 & 31;
    Rounding mode(w);
    if (mode.rm == 4 && w >> 27 != 24) stop("rounding to nearest, ties away from zero, is not there for", w);
    switch (w >> 27) {
        case 0: return set(d, T(p + q));
        case 1: return set(d, T(p - q));
        case 2: return set(d, T(p * q));
        case 3: return set(d, T(p / q));
        case 11: return set(d, T(sizeof(T) == 8 ? sqrt(p) : sqrtf(float(p))));
        case 8: return sizeof(T) == 8 ? set(d, double(S(a))) : set(d, float(D(a)));
        case 24: { u64 r = to_int(p, b, mode.rm); if (d) x[d] = r; return; }
        default: return set(d, b == 0 ? T(i32(x[a])) : b == 1 ? T(u32(x[a])) : b == 2 ? T(i64(x[a])) : T(x[a]));
    }
}
template <class T> static void float_op(u32 w, T (*get)(u32)) {
    u32 d = w >> 7 & 31, a = w >> 15 & 31, b = w >> 20 & 31, rm = w >> 12 & 7;
    T p = get(a), q = get(b);
    if (w >> 27 < 4 || w >> 27 == 11 || w >> 27 == 8 || w >> 27 == 24 || w >> 27 == 26) return rounded_op(w, p, q);
    const u64 sign = sizeof(T) == 8 ? u64{1} << 63 : u64{1} << 31;
    u64 fa = sizeof(T) == 8 || f[a] >> 32 == 0xFFFFFFFF ? f[a] : 0xFFFFFFFF7FC00000, fb = sizeof(T) == 8 || f[b] >> 32 == 0xFFFFFFFF ? f[b] : 0xFFFFFFFF7FC00000;
    u64 out = 0;
    switch (w >> 27) {
        case 4: f[d] = (fa & ~sign) | ((rm == 0 ? fb : rm == 1 ? ~fb : fa ^ fb) & sign); return;
        case 5: {
            if (Bits(p).signals() || Bits(q).signals()) feraiseexcept(FE_INVALID);
            if (isnan(p) || isnan(q)) return isnan(p) && isnan(q) ? set(d, T(NAN)) : void(f[d] = isnan(p) ? fb : fa);
            bool less = p < q || (p == q && signbit(p));
            f[d] = less == (rm == 0) ? fa : fb;
            if (p == q && signbit(p) == signbit(q)) f[d] = fa;
            return;
        }
        case 20: out = rm == 2 ? p == q : rm == 1 ? p < q : p <= q; break;
        case 28: out = rm == 1 ? fclass(Bits(p)) : sizeof(T) == 8 ? f[a] : u64(i64(i32(f[a]))); break;
        case 30: f[d] = sizeof(T) == 8 ? x[a] : 0xFFFFFFFF00000000 | u32(x[a]); return;
        default: throw Trap{2, w, "unknown float instruction"};
    }
    if (d) x[d] = out;
}

template <class T> static T ror(T v, u32 n) { return T(v >> n | v << (8 * sizeof(T) - n)); }

// AES, computed from its definition.
static u8 times(u8 a, u8 b) {
    u8 r = 0;
    for (; b; b >>= 1, a = u8(a << 1 ^ (a >> 7) * 0x1B))
        if (b & 1) r ^= a;
    return r;
}
static u8 sbox[256], back[256];
static void aes_tables() {
    u8 p = 1, q = 1; // q is always 1 / p
    do {
        p = times(p, 3), q = times(q, 0xF6);
        sbox[p] = u8(q ^ ror(q, 7) ^ ror(q, 6) ^ ror(q, 5) ^ ror(q, 4) ^ 0x63);
    } while (p != 1);
    sbox[0] = 0x63;
    for (u32 k = 0; k < 256; ++k) back[sbox[k]] = u8(k);
}
static u64 mix_columns(u64 v, bool inverse) {
    static const u8 by[2][4] = {{2, 1, 1, 3}, {14, 9, 13, 11}};
    u64 r = 0;
    for (u32 k = 0; k < 8; ++k)
        for (u32 j = 0; j < 4; ++j) r ^= u64(times(u8(v >> 8 * k), by[inverse][j])) << 8 * ((k & 4) + (k + j) % 4);
    return r;
}
static u64 aes_round(u64 a, u64 b, bool inverse, bool mix) {
    u64 r = 0;
    for (u32 k = 0; k < 8; ++k) {
        u32 from = (k + (inverse ? 12 * (k % 4) : 4 * (k % 4))) % 16; // the row's number is how far it moves
        u8 v = u8((from < 8 ? a : b) >> 8 * (from % 8));
        r |= u64(inverse ? back[v] : sbox[v]) << 8 * k;
    }
    return mix ? mix_columns(r, inverse) : r;
}
static u64 aes_key(u64 a, u32 round) { // aes64ks1i
    static const u8 constant[] = {1, 2, 4, 8, 16, 32, 64, 128, 27, 54, 0};
    u32 v = u32(a >> 32), r = 0;
    if (round != 10) v = ror(v, 8);
    for (u32 k = 0; k < 32; k += 8) r |= u32(sbox[v >> k & 255]) << k;
    r ^= constant[round];
    return u64(r) << 32 | r;
}
static u64 sha(u64 v, u32 kind) {
    auto small = [&](u32 p, u32 q, u32 s, u32 shift) { return u64(i64(i32(ror(u32(v), p) ^ ror(u32(v), q) ^ (shift ? u32(v) >> s : ror(u32(v), s))))); };
    auto big = [&](u32 p, u32 q, u32 s, u32 shift) { return ror(v, p) ^ ror(v, q) ^ (shift ? v >> s : ror(v, s)); };
    switch (kind) {
        case 0: return small(2, 13, 22, 0);
        case 1: return small(6, 11, 25, 0);
        case 2: return small(7, 18, 3, 1);
        case 3: return small(17, 19, 10, 1);
        case 4: return big(28, 34, 39, 0);
        case 5: return big(14, 18, 41, 0);
        case 6: return big(1, 8, 7, 1);
        default: return big(19, 61, 6, 1);
    }
}

static u64 alu(u32 w, u64 a, u64 b, bool word) {
    u32 f3 = w >> 12 & 7, f7 = w >> 25, n = u32(b & (word ? 31 : 63)), bits = word ? 32 : 64;
    u64 r = 0;
    if (word) { // which of them exist for words, by f3
        u32 there = f7 == 0 ? 0x23 : f7 == 32 ? 0x21 : f7 == 1 ? 0xF1 : f7 == 4 ? 0x11 : f7 == 16 ? 0x54 : f7 == 48 ? 0x22 : 0;
        if (!(there >> f3 & 1)) throw Trap{2, w, "unknown instruction"};
        if (f7 == 4 && !f3) return b + u32(a); // add.uw
    }
    if (word && f7 != 4 && f7 != 16) a = f3 == 5 && f7 == 32 ? u64(i64(i32(a))) : u32(a), b = f7 == 32 && f3 == 5 ? b : u32(b);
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
        case 4 << 3 | 4: r = word ? (b & 0xFFFF) << 16 | (a & 0xFFFF) : b << 32 | u32(a); break; // pack
        case 4 << 3 | 7: r = (b & 255) << 8 | (a & 255); break;
        case 20 << 3 | 2: case 20 << 3 | 4: { // xperm4, xperm8
            u32 size = f3 == 2 ? 4 : 8;
            for (u32 k = 0; k < 64; k += size) {
                u64 at = (b >> k & ((1u << size) - 1)) * size;
                if (at < 64) r |= (a >> at & ((1u << size) - 1)) << k;
            }
            break;
        }
        case 25 << 3: return aes_round(a, b, false, false);
        case 27 << 3: return aes_round(a, b, false, true);
        case 29 << 3: return aes_round(a, b, true, false);
        case 31 << 3: return aes_round(a, b, true, true);
        case 63 << 3: r = u32(a >> 32) ^ u32(b), r |= (r ^ b >> 32) << 32; break; // aes64ks2
        default: throw Trap{2, w, "unknown instruction"};
    }
    return word && f7 != 16 ? u64(i64(i32(r))) : r;
}
static u64 alu_imm(u32 w, u64 a, bool word) {
    i64 k = i32(w) >> 20;
    u32 f3 = w >> 12 & 7, n = u32(k) & 63, kind = u32(k) >> 6 & 63;
    if (word && f3 && (f3 != 1 || kind != 2)) { // which of them exist for words
        bool there = n < 32 && (f3 == 1 ? !kind || kind == 24 : f3 == 5 && (!kind || kind == 16 || kind == 24));
        if (!there) throw Trap{2, w, "unknown instruction"};
    }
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
                case 4: if (n < 8 && !word) return sha(a, n); break;
                case 12:
                    if (word || (n && (n < 16 || n > 26))) break;
                    return n ? aes_key(a, n - 16) : mix_columns(a, true);
                case 24:
                    if (n > 2 && (word || n > 5 || n == 3)) break;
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
                case 26:
                    if (word) break;
                    if (n == 56) return __builtin_bswap64(a);
                    if (n == 7) { // brev8
                        u64 r = 0;
                        for (u32 j = 0; j < 64; ++j) r |= (a >> j & 1) << (j ^ 7);
                        return r;
                    }
                    break;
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
    throw Trap{2, w, "unknown instruction"};
}

static u64 csr_read(u32 n);
static void csr_write(u32 n, u64 v);

// The threads of a Linux program take turns, 1000 instructions each. x, f and pc are those of threads[now]; the others' are kept here.
struct Thread {
    u64 x[32], f[32], pc, fcsr;
    u64 waits, until; // what it waits for (a futex, 1: only the time, or 2: to make the same call again) and when that ends, 0: never
    u64 ends;         // when the time of such a call is over, 0: it is a new one
    u64 clear;        // set to 0 when it ends
    u64 masked, due;  // signals: bit n - 1 is signal n
    u64 stack[3];     // the one for handlers that ask for it: address, flags, size
    int id;
};
static Thread threads[500];
static u32 thread_count = 1, now, threads_made;
static u64 actions[65][3]; // of a signal: its handler, flags and mask
static bool gone;          // the thread that ran last has ended
static const u64 sigreturn_at = 0x1000;

static u64 clock_ns() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return u64(t.tv_sec) * 1000000000 + u64(t.tv_nsec);
}
static u64 word(u64 at, u32 k = 0) {
    u64 v;
    return memcpy(&v, ram + at + 8 * k, 8), v;
}
static void put(u64 at, u64 v, u32 n = 8) { memcpy(ram + at, &v, n); }
static u64 wake(u64 at, u64 most) {
    u64 n = 0;
    for (u32 k = 0; k < thread_count && n < most; ++k)
        if (k != now && threads[k].waits == at) threads[k].waits = 0, ++n;
    return n;
}
static void wait_for(u64 what, u64 ns) { threads[now].waits = what, threads[now].until = ns ? clock_ns() + ns : 0, look_at = 0; }

// Calls the handler of signal s in the frame that Linux makes for it: siginfo at 0, ucontext at 128 with the mask at 40, the registers at 176
// and the floats after them.
static void call_handler(u32 s, u32 code, u64 address) {
    Thread& t = threads[now];
    u64* a = actions[s];
    const bool other = a[1] & 0x08000000 && t.stack[2] && x[2] - t.stack[0] > t.stack[2];
    const u64 at = ((other ? t.stack[0] + t.stack[2] : x[2]) - 1024) & ~u64{15}, regs = at + 128 + 176;
    memset(ram + at, 0, 1024);
    put(at, s, 4), put(at + 8, code, 4), put(at + 16, address), put(at + 128 + 40, t.masked);
    put(regs, pc), memcpy(ram + regs + 8, x + 1, 248), memcpy(ram + regs + 256, f, 256), put(regs + 512, csr_read(3), 4);
    x[1] = sigreturn_at, x[2] = at, x[10] = s, x[11] = at, x[12] = at + 128, pc = a[0];
    t.masked |= a[2] | (a[1] & 0x40000000 ? 0 : u64{1} << (s - 1));
    if (a[1] & 0x80000000) a[0] = 0;
}
static void signals() {
    Thread& t = threads[now];
    while (u64 ready = t.due & ~t.masked) {
        const u32 s = u32(__builtin_ctzll(ready)) + 1;
        t.due &= ~(u64{1} << (s - 1));
        const u64 handler = actions[s][0];
        if (handler > 1) call_handler(s, u32(-6), 0);
        else if (!handler && s != 17 && s != 18 && s != 23 && s != 28) finish(int(128 + s));
    }
}
static void next_thread() {
    if (!gone) {
        Thread& t = threads[now];
        memcpy(t.x, x, sizeof x), memcpy(t.f, f, sizeof f), t.pc = pc, t.fcsr = csr_read(3);
    }
    gone = false;
    for (u32 k = 1;; ++k) {
        const u32 n = (now + k) % thread_count;
        Thread& t = threads[n];
        if (t.waits && t.due & ~t.masked) t.pc += t.waits == 2 ? 4 : 0, t.x[10] = u64(-4), t.waits = t.ends = 0;
        if (t.waits && t.until && clock_ns() >= t.until) t.x[10] = t.waits == 2 ? t.x[10] : t.waits == 1 ? 0 : u64(-110), t.waits = 0;
        if (!t.waits) {
            now = n;
            break;
        }
        if (k % thread_count) continue;
        bool any = false;
        for (u32 j = 0; j < thread_count; ++j) any |= threads[j].until != 0;
        if (!any) stop("every thread waits, the first one for", threads[0].waits);
        usleep(100);
    }
    const Thread& t = threads[now];
    memcpy(x, t.x, sizeof x), memcpy(f, t.f, sizeof f), pc = t.pc, csr_write(3, t.fcsr);
    reserved = ~u64{0}, look_at = thread_count > 1 ? done + 1000 : ~u64{0};
    signals();
}
static std::vector<int> children; // the processes that this one has made
static int new_thread(u64 flags) {
    fflush(stdout);
    if (!(flags & 0x10000)) { // a process of its own. It has a copy of the memory even where Linux would share it.
        const int id = fork();
        if (id > 0) children.push_back(id);
        if (id) return id < 0 ? -11 : id;
        children.clear();
        threads[0] = threads[now], threads[0].id = getpid(), now = 0, thread_count = 1;
        if (x[11]) x[2] = x[11];
        return 0;
    }
    if (thread_count == 500) return -11;
    Thread& t = threads[thread_count++];
    t = {};
    memcpy(t.x, x, sizeof x), memcpy(t.f, f, sizeof f), t.pc = pc, t.fcsr = csr_read(3);
    t.x[10] = 0, t.x[2] = x[11], t.masked = threads[now].masked, t.id = getpid() + int(++threads_made);
    if (flags & 0x80000) t.x[4] = x[13];
    if (flags & 0x100000) put(x[12], u64(t.id), 4);
    if (flags & 0x1000000) put(x[14], u64(t.id), 4);
    if (flags & 0x200000) t.clear = x[14];
    look_at = 0;
    return t.id;
}
static i64 linux_errno() { // the numbers are Linux's up to 34, but for one
    static const int others[][2] = {{EAGAIN, 11}, {EDEADLK, 35}, {ENAMETOOLONG, 36}, {ENOTEMPTY, 39}, {ELOOP, 40}, {EOVERFLOW, 75}};
    for (const auto& o : others)
        if (errno == o[0]) return o[1];
    return errno;
}
static int at_folder(u64 v) { return int(v) == -100 ? AT_FDCWD : int(v); }

static int closing(int fd, u64 flags) { // of pipe2 and dup3: it does not outlive an execve
    if (fd >= 0 && flags & 02000000) fcntl(fd, F_SETFD, FD_CLOEXEC);
    return fd;
}
static char self[PATH_MAX]; // where the simulator is
static bool is_rv64(const u8* head) { return !memcmp(head, "\177ELF\2\1", 6) && head[18] == 243; }
struct Hole { u64 at, size; };
static std::vector<Hole> holes; // what was unmapped, for the next map of the same size

static void linux_call() {
    Thread& me = threads[now];
    auto result = [&](i64 r) { x[10] = u64(r >= 0 ? r : -linux_errno()); };
    auto name = [&](u32 r) { return reinterpret_cast<char*>(ram) + x[r]; };
    auto status = [&](const struct stat& s) {
        u64 o[16] = {u64(s.st_dev), u64(s.st_ino), u64(s.st_mode) | u64(s.st_nlink) << 32, u64(s.st_uid) | u64(s.st_gid) << 32, 0, 0, u64(s.st_size), 4096,
                     u64(s.st_blocks), u64(s.st_atimespec.tv_sec), u64(s.st_atimespec.tv_nsec), u64(s.st_mtimespec.tv_sec), u64(s.st_mtimespec.tv_nsec),
                     u64(s.st_ctimespec.tv_sec), u64(s.st_ctimespec.tv_nsec)};
        memcpy(ram + x[x[17] == 80 ? 11 : 12], o, 128);
    };
    // Where Linux would let this thread wait, the others go on, and it asks again every millisecond.
    auto again = [&] { wait_for(2, 1000000), pc -= 4; };
    auto must_wait = [&](int fd, short what) {
        pollfd p = {fd, what, 0};
        return thread_count > 1 && !poll(&p, 1, 0) && !(fcntl(fd, F_GETFL) & O_NONBLOCK);
    };
    switch (x[17]) {
        case 93:
            if (thread_count == 1) finish(int(x[10] & 255));
            if (me.clear) put(me.clear, 0, 4), wake(me.clear, 1);
            me = threads[--thread_count], gone = true, look_at = 0;
            return;
        case 94: finish(int(x[10] & 255)); break;
        case 98: { // futex
            const u32 op = x[11] & 127, value = u32(word(x[10] & ~u64{7}) >> (x[10] & 4 ? 32 : 0));
            if (op == 1 || op == 10) return void(x[10] = wake(x[10], x[12]));
            if (op) return void(x[10] = u64(-38));
            if (value != u32(x[12])) return void(x[10] = u64(-11));
            wait_for(x[10], x[13] ? word(x[13]) * 1000000000 + word(x[13], 1) + 1 : 0);
            x[10] = 0;
            return;
        }
        case 101: wait_for(1, word(x[10]) * 1000000000 + word(x[10], 1) + 1); x[10] = 0; return;
        case 124: look_at = 0, x[10] = 0; return;
        case 220: x[10] = u64(i64(new_thread(x[10]))); return;
        case 279: { // memfd_create: a file without a name
            char path[] = "/tmp/rv64_run.XXXXXX";
            const int fd = mkstemp(path);
            if (fd >= 0) unlink(path);
            return result(fd);
        }
        case 221: { // execve: the simulator again, with the other program. One that is not for RV64, like /bin/sh, runs by itself.
            std::vector<char*> args{self, const_cast<char*>("-e"), name(10)}, more;
            for (u64 p = x[11]; word(p) && word(p, 1); p += 8) args.push_back(reinterpret_cast<char*>(ram) + word(p, 1));
            for (u64 p = x[12]; p && word(p); p += 8) more.push_back(reinterpret_cast<char*>(ram) + word(p));
            args.push_back(nullptr), more.push_back(nullptr);
            u8 head[20] = {};
            if (int fd = open(name(10), O_RDONLY); fd >= 0) read(fd, head, sizeof head), close(fd);
            const bool ours = is_rv64(head);
            if (!access(name(10), X_OK)) execve(ours ? self : name(10), args.data() + (ours ? 0 : 2), more.data());
            return result(-1);
        }
        case 260: {
            int s = 0;
            const int id = waitpid(int(x[10]), &s, int(x[12]) & 3 | (thread_count > 1 ? WNOHANG : 0));
            if (!id && !(x[12] & 1)) return again();
            if (id > 0 && !WIFSTOPPED(s)) std::erase(children, id); // the number may soon be another program's
            if (id > 0 && x[11]) put(x[11], u64(s), 4);
            return result(id);
        }
        case 129: case 131: { // kill, tgkill
            const bool one = x[17] == 131;
            const u64 s = x[one ? 12 : 11];
            // Signals with the same number on both systems. A child that the simulator runs ends even when it has a handler.
            const bool same = s < 16 && s != 7 && s != 10 && s != 12;
            if (!one && same && std::find(children.begin(), children.end(), int(x[10])) != children.end()) return result(kill(int(x[10]), int(s)));
            u32 k = 0;
            while (k < thread_count && !(one ? threads[k].id == int(x[11]) : int(x[10]) == getpid() && !(threads[k].masked >> (s - 1) & 1))) ++k;
            if (k == thread_count && !one && int(x[10]) == getpid()) k = 0;
            if (k == thread_count || s > 64) return void(x[10] = u64(-3)); // other processes are left alone
            if (s) threads[k].due |= u64{1} << (s - 1), look_at = 0;
            x[10] = 0;
            return;
        }
        case 134: {
            u64* a = actions[x[10] & 63], old[3] = {a[0], a[1], a[2]};
            if (x[11]) memcpy(a, ram + x[11], 24);
            if (x[12]) memcpy(ram + x[12], old, 24);
            x[10] = 0;
            return;
        }
        case 135: {
            const u64 old = me.masked, v = x[11] ? word(x[11]) : 0;
            if (x[11]) me.masked = (x[10] == 0 ? old | v : x[10] == 1 ? old & ~v : v) & ~u64{0x40100}, look_at = 0;
            if (x[12]) put(x[12], old);
            x[10] = 0;
            return;
        }
        case 136: put(x[10], me.due), x[10] = 0; return;
        case 139: { // back from a handler
            const u64 regs = x[2] + 128 + 176;
            me.masked = word(x[2] + 128 + 40), pc = word(regs), look_at = 0;
            csr_write(3, u32(word(regs + 512))), memcpy(f, ram + regs + 256, 256), memcpy(x + 1, ram + regs + 8, 248);
            return;
        }
        case 17: return x[10] = getcwd(name(10), x[11]) ? strlen(name(10)) + 1 : u64(-34), void();
        case 23: return result(dup(int(x[10])));
        case 24: return result(closing(dup2(int(x[10]), int(x[11])), x[12]));
        case 25: { // fcntl: only what means the same here, and the flags that it reads
            if (x[11] == 1030) return result(fcntl(int(x[10]), F_DUPFD_CLOEXEC, int(x[12])));
            if (x[11] == 5) put(x[12], 2, 2); // F_GETLK: nobody has a lock
            const i64 r = x[11] > 3 ? 0 : fcntl(int(x[10]), int(x[11]), int(x[12]));
            return result(x[11] == 3 && r > 0 ? (r & 3) | (r & O_APPEND ? 02000 : 0) | (r & O_NONBLOCK ? 04000 : 0) : r);
        }
        case 29: x[10] = u64(-25); return; // no file is a terminal
        case 34: return result(mkdirat(at_folder(x[10]), name(11), mode_t(x[12])));
        case 35: return result(unlinkat(at_folder(x[10]), name(11), x[12] & 0x200 ? AT_REMOVEDIR : 0));
        case 33: return S_ISFIFO(x[12]) ? result(mkfifo(name(11), mode_t(x[12] & 07777))) : void(x[10] = u64(-1)); // a device needs root
        case 36: return result(symlinkat(name(10), at_folder(x[11]), name(12)));
        case 37: return result(linkat(at_folder(x[10]), name(11), at_folder(x[12]), name(13), x[14] & 0x400 ? AT_SYMLINK_FOLLOW : 0));
        case 43: { // statfs
            struct statfs v;
            if (statfs(name(10), &v)) return result(-1);
            const u64 o[15] = {0, v.f_bsize, v.f_blocks, v.f_bfree, v.f_bavail, v.f_files, v.f_ffree, 0, 255, v.f_bsize};
            return memcpy(ram + x[11], o, sizeof o), void(x[10] = 0);
        }
        case 166: return result(umask(mode_t(x[10])));
        case 45: return result(truncate(name(10), i64(x[11])));
        case 46: return result(ftruncate(int(x[10]), i64(x[11])));
        case 52: return result(fchmod(int(x[10]), mode_t(x[11])));
        case 53: return result(fchmodat(at_folder(x[10]), name(11), mode_t(x[12]), 0));
        case 88: { // utimensat
            timespec when[2] = {};
            if (x[12]) memcpy(when, ram + x[12], sizeof when);
            for (timespec& w : when) w.tv_nsec = !x[12] || w.tv_nsec == 0x3FFFFFFF ? UTIME_NOW : w.tv_nsec == 0x3FFFFFFE ? UTIME_OMIT : w.tv_nsec;
            return result(x[11] ? utimensat(at_folder(x[10]), name(11), when, x[13] & 0x100 ? AT_SYMLINK_NOFOLLOW : 0) : futimens(int(x[10]), when));
        }
        case 48: return result(faccessat(at_folder(x[10]), name(11), int(x[12]), 0));
        case 49: return result(chdir(name(10)));
        case 59: {
            int p[2];
            if (pipe(p) < 0) return result(-1);
            for (int fd : p) closing(fd, x[11]), x[11] & 04000 ? fcntl(fd, F_SETFL, O_NONBLOCK) : 0;
            return memcpy(ram + x[10], p, 8), void(x[10] = 0);
        }
        case 72: case 73: { // pselect6, ppoll
            const bool polls = x[17] == 73, alone = thread_count == 1;
            const u64 at = x[polls ? 12 : 14];
            if (!me.ends) me.ends = at ? clock_ns() + word(at) * 1000000000 + word(at, 1) : ~u64{0};
            const u64 left = me.ends - std::min(me.ends, clock_ns()), most = alone ? std::min(left, u64{1} << 50) : 0;
            timeval limit = {time_t(most / 1000000000), int(most % 1000000000 / 1000)};
            fd_set sets[3];
            for (u32 k = 0; k < 3 && !polls; ++k)
                if (x[11 + k]) memcpy(&sets[k], name(11 + k), sizeof sets[k]);
            auto set = [&](u32 k) { return x[11 + k] ? &sets[k] : nullptr; };
            const int n = polls ? poll(reinterpret_cast<pollfd*>(name(10)), nfds_t(x[11]), int(std::min<u64>((most + 999999) / 1000000, INT_MAX)))
                                : select(int(x[10]), set(0), set(1), set(2), &limit);
            if (!n && left > most) return again();
            for (u32 k = 0; k < 3 && !polls && n >= 0; ++k)
                if (x[11 + k]) memcpy(name(11 + k), &sets[k], (x[10] + 63) / 64 * 8);
            if (at) put(at, left / 1000000000), put(at + 8, left % 1000000000);
            me.ends = 0;
            return result(n);
        }
        case 61: { // getdents64: the names, one at a time
            static DIR* folders[256];
            const u32 fd = u32(x[10]) & 255;
            if (!folders[fd] && !(folders[fd] = fdopendir(dup(int(x[10]))))) return result(-1);
            const dirent* d = readdir(folders[fd]);
            if (!d) return closedir(folders[fd]), folders[fd] = nullptr, void(x[10] = 0);
            const u64 n = (19 + strlen(d->d_name) + 8) & ~u64{7};
            memset(ram + x[11], 0, n);
            put(x[11], d->d_ino), put(x[11] + 8, 1), put(x[11] + 16, n, 2), put(x[11] + 18, d->d_type, 1), strcpy(name(11) + 19, d->d_name);
            x[10] = n;
            return;
        }
        case 67: return result(pread(int(x[10]), ram + x[11], x[12], i64(x[13])));
        case 68: return result(pwrite(int(x[10]), ram + x[11], x[12], i64(x[13])));
        case 78: { // readlinkat
            char at[4096];
            if (strncmp(name(11), "/proc/self/fd/", 14)) return result(readlinkat(at_folder(x[10]), name(11), name(12), x[13]));
            if (fcntl(atoi(name(11) + 14), F_GETPATH, at) < 0) return result(-1);
            const size_t n = strlen(at) < x[13] ? strlen(at) : x[13];
            return memcpy(name(12), at, n), result(i64(n));
        }
        case 79: {
            struct stat s;
            if (x[13] & 0x1000 && !*name(11) ? fstat(int(x[10]), &s) : fstatat(at_folder(x[10]), name(11), &s, x[13] & 0x100 ? AT_SYMLINK_NOFOLLOW : 0)) return result(-1);
            return status(s), void(x[10] = 0);
        }
        case 276: return result(renameat(at_folder(x[10]), name(11), at_folder(x[12]), name(13)));
        case 64:
            fflush(stdout);
            if (must_wait(int(x[10]), POLLOUT)) return again();
            return result(write(int(x[10]), ram + x[11], x[12]));
        case 63:
            if (must_wait(int(x[10]), POLLIN)) return again();
            return result(read(int(x[10]), ram + x[11], x[12]));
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
            int l = int(x[12]), o = (l & 3) | (l & 0100 ? O_CREAT : 0) | (l & 0200 ? O_EXCL : 0) | (l & 01000 ? O_TRUNC : 0) | (l & 02000 ? O_APPEND : 0) | (l & 0200000 ? O_DIRECTORY : 0) | (l & 02000000 ? O_CLOEXEC : 0);
            return result(openat(at_folder(x[10]), name(11), o, int(x[13])));
        }
        case 82: case 83: return result(fsync(int(x[10])));
        case 174: case 175: x[10] = getuid(); return;
        case 176: case 177: x[10] = getgid(); return;
        case 57: return result(close(int(x[10])));
        case 62: return result(lseek(int(x[10]), i64(x[11]), int(x[12])));
        case 214: if (x[10] > brk_at) brk_at = x[10]; x[10] = brk_at; return;
        case 222: {
            u64 n = (x[11] + 4095) & ~u64{4095}, at = x[13] & 16 ? x[10] : (map_at + 0xFFFF) & ~u64{0xFFFF};
            const auto hole = std::ranges::find(holes, n, &Hole::size);
            if (at + n >= room - 0x10000000 && hole == holes.end()) return void(x[10] = u64(-12));
            if (x[13] & 16) memset(ram + at, 0, n), std::erase_if(holes, [&](Hole h) { return h.at < at + n && at < h.at + h.size; });
            else if (hole != holes.end()) at = hole->at, *hole = holes.back(), holes.pop_back();
            else map_at = at + n;
            // A file is read; what is written to a shared one stays here.
            if (!(x[13] & 32) && pread(int(x[14]), ram + at, x[11], i64(x[15])) < 0) return result(-1);
            x[10] = at;
            return;
        }
        case 215:
            if (x[11] < u64{1} << 26) memset(ram + x[10], 0, x[11]), holes.push_back({x[10], (x[11] + 4095) & ~u64{4095}});
            [[fallthrough]];
        case 96: case 178: x[10] = u64(me.id); return;
        case 99: case 226: x[10] = 0; return;
        case 132: { // sigaltstack
            const u64 old[3] = {me.stack[0], me.stack[1], me.stack[2]};
            if (x[10]) memcpy(me.stack, ram + x[10], 24);
            if (x[11]) memcpy(ram + x[11], old, 24);
            x[10] = 0;
            return;
        }
        case 233: if (x[12] == 4) memset(ram + x[10], 0, x[11]); x[10] = 0; return; // 4: its pages are not needed any more
        case 113: {
            timespec t;
            clock_gettime(x[10] == 0 || x[10] == 5 ? CLOCK_REALTIME : x[10] == 2 ? CLOCK_PROCESS_CPUTIME_ID : x[10] == 3 ? CLOCK_THREAD_CPUTIME_ID : CLOCK_MONOTONIC, &t);
            put(x[11], u64(t.tv_sec)), put(x[11] + 8, u64(t.tv_nsec));
            x[10] = 0;
            return;
        }
        case 278: { // getrandom: the same numbers in every run
            static u64 seed;
            for (u64 k = 0; k < x[11]; ++k) seed = seed * 6364136223846793005 + 1442695040888963407, name(10)[k] = char(seed >> 56);
            x[10] = x[11];
            return;
        }
        case 169: { // gettimeofday
            timespec t;
            clock_gettime(CLOCK_REALTIME, &t);
            return put(x[10], u64(t.tv_sec)), put(x[10] + 8, u64(t.tv_nsec / 1000)), void(x[10] = 0);
        }
        case 172: x[10] = u64(getpid()); return;
        case 80: {
            struct stat s;
            if (fstat(int(x[10]), &s) < 0) return result(-1);
            return status(s), void(x[10] = 0);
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
                case 3: return c >> 6 & 1 ? 0 : St(0x23, 1, a, b, h);
                default: return 0;
            }
        }
        case 5: return St(0x27, 3, a, b, d8);
        case 6: return St(0x23, 2, a, b, w4);
        case 7: return St(0x23, 3, a, b, d8);
        case 8: return I(0x13, 0, rd, rd, imm6);
        case 9: return rd ? I(0x1B, 0, rd, rd, imm6) : 0;
        case 10: return I(0x13, 0, rd, 0, imm6);
        case 11:
            if (!imm6) return 0;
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
        case 18: return !rd ? 0 : I(0x03, 2, rd, 2, bit(12, 1, 5) | bit(4, 3, 2) | bit(2, 2, 6));
        case 19: return !rd ? 0 : I(0x03, 3, rd, 2, bit(12, 1, 5) | bit(5, 2, 3) | bit(2, 3, 6));
        case 20:
            if (!(c >> 12 & 1)) return r2 ? R(0x33, 0, 0, rd, 0, r2) : rd ? I(0x67, 0, 0, rd, 0) : 0;
            return r2 ? R(0x33, 0, 0, rd, rd, r2) : rd ? I(0x67, 0, 1, rd, 0) : 0x100073;
        case 21: return St(0x27, 3, 2, r2, bit(10, 3, 3) | bit(7, 3, 6));
        case 22: return St(0x23, 2, 2, r2, bit(9, 4, 2) | bit(7, 2, 6));
        case 23: return St(0x23, 3, 2, r2, bit(10, 3, 3) | bit(7, 3, 6));
        default: return 0;
    }
}

static u64 csr_read(u32 n) {
    switch (n) {
        case 1: return flags();
        case 2: return rounding();
        case 3: return csr[3] | flags();
        case misa: return u64{2} << 62 | 0x34112F; // 64 bits, ABCDFIMSUV
        case mip: return pending();
        case 0xC00: case 0xB00: case 0xCC0: return cycles();
        case 0xC01: return time_now();
        case 0xC02: case 0xB02: return done;
        case 0xCC1: return traps << 32 | interrupts; // Slopcore's
        default: return csr[n];
    }
}
static void csr_write(u32 n, u64 v) {
    if (n - 1 < 3) { // fflags, frm, fcsr
        if (n != 2) set_flags(v & 31);
        if (n != 1) csr[3] = (n == 2 ? v & 7 : v >> 5 & 7) << 5, fesetround(host_mode[rounding() < 5 ? rounding() : 0]);
    } else csr[n] = v;
    look_again();
}

// Goes to the program's trap handler. Without one the run ends here.
static u64 trap(const Trap& t) {
    if (!bare && (t.cause == 1 || t.cause == 5 || t.cause == 7) && actions[11][0] > 1) return call_handler(11, 1, t.value), pc;
    if (!bare || !csr[mtvec]) stop(t.what, t.value);
    if (t.cause >> 63) ++interrupts;
    else ++traps;
    csr[mepc] = pc, csr[mcause] = t.cause, csr[mtval] = t.value;
    csr[mstatus] = (csr[mstatus] & ~u64{0x1888}) | (csr[mstatus] & 8) << 4 | 0x1800;
    reserved = ~u64{0};
    look_again();
    return csr[mtvec] & ~u64{3};
}
static u64 system_op(u32 w, u64 a, u64 next) {
    u32 d = w >> 7 & 31, f3 = w >> 12 & 7, n = w >> 20;
    if (f3 & 3) {
        if (n - 1 < 3 && bare && !(csr[mstatus] & 0x6000)) throw Trap{2, w, "floating point is off for"};
        u64 v = csr_read(n), s = f3 & 4 ? w >> 15 & 31 : a;
        if ((f3 & 3) == 1) csr_write(n, s);
        else if (w >> 15 & 31) csr_write(n, (f3 & 3) == 2 ? v | s : v & ~s);
        if (d) x[d] = v;
        return next;
    }
    switch (w) {
        case 0x73:
            if (bare) throw Trap{11, 0, "ecall"};
            pc = next;
            linux_call();
            return pc;
        case 0x100073: throw Trap{3, pc, "ebreak at"};
        case 0x30200073: // mret
            csr[mstatus] = (csr[mstatus] & ~u64{0x1888}) | (csr[mstatus] >> 4 & 8) | 0x80;
            look_again();
            return csr[mepc];
        case 0x10500073: // wfi: sleeps until the timer is due. When nothing can wake it, the program is over.
            if (pending() & csr[mie]) return csr[mstatus] & 8 ? next : (finish(failed), 0);
            if (!(csr[mstatus] & 8) || !(csr[mie] & 0x80) || time_due == ~u64{0}) finish(failed);
            slept += time_due - time_now();
            look_again();
            return next;
        default: throw Trap{2, w, "unknown system instruction"};
    }
}

static u32 wide[65536]; // the 32-bit form of each compressed instruction, 0: there is none

static u64 step() { // one instruction; gives the address of the next one
    u32 w = 0;
    if (pc & 1 || !in_ram(pc)) throw Trap{1, pc, "jump to"};
    memcpy(&w, ram + pc, 4);
    u64 next = pc + 4;
    if ((w & 3) != 3) {
        u32 c = w & 0xFFFF;
        if (!(w = wide[c])) throw Trap{2, c, "unknown compressed instruction"};
        next = pc + 2;
    }
    if (traces) fprintf(stderr, "%llx %08x\n", (unsigned long long)pc, w);
    u32 op = w & 0x7F, d = w >> 7 & 31, f3 = w >> 12 & 7;
    u64 a = x[w >> 15 & 31], b = x[w >> 20 & 31];
    i64 imm = i32(w) >> 20, off = i32(w & 0xFE000000) >> 20 | i32(d);
    if ((op == 0x07 || op == 0x27 || (op >= 0x43 && op <= 0x53)) && bare && !(csr[mstatus] & 0x6000)) throw Trap{2, w, "floating point is off for"};
    switch (op) {
        case 0x03: {
            if (f3 == 7) break;
            u32 n = 1u << (f3 & 3);
            u64 v = load(a + u64(imm), n);
            x[d] = f3 & 4 ? v : u64(sx(v, 8 * n));
            return next;
        }
        case 0x07: {
            if (f3 != 2 && f3 != 3) break;
            u64 v = load(a + u64(imm), 1u << f3);
            f[d] = f3 == 2 ? v | 0xFFFFFFFF00000000 : v;
            return next;
        }
        case 0x23: if (f3 > 3) break; store(a + u64(off), b, 1u << f3); return next;
        case 0x27: if (f3 != 2 && f3 != 3) break; store(a + u64(off), f[w >> 20 & 31], 1u << f3); return next;
        case 0x13: x[d] = alu_imm(w, a, false); return next;
        case 0x1B: x[d] = alu_imm(w, a, true); return next;
        case 0x33: x[d] = alu(w, a, b, false); return next;
        case 0x3B: x[d] = alu(w, a, b, true); return next;
        case 0x37: x[d] = u64(i64(i32(w & 0xFFFFF000))); return next;
        case 0x17: x[d] = pc + u64(i64(i32(w & 0xFFFFF000))); return next;
        case 0x6F: {
            u64 to = pc + u64(sx(u64(w >> 31) << 20 | (w >> 12 & 255) << 12 | (w >> 20 & 1) << 11 | (w >> 21 & 1023) << 1, 21));
            if (to == pc && look_at == ~u64{0}) finish(failed); // it would stay here
            x[d] = next;
            return to;
        }
        case 0x67: if (f3) break; x[d] = next; return (a + u64(imm)) & ~u64{1};
        case 0x63: {
            if (f3 == 2 || f3 == 3) break;
            bool t = f3 < 2 ? a == b : f3 < 6 ? i64(a) < i64(b) : a < b;
            if (t == bool(f3 & 1)) return next;
            return pc + u64(sx(u64(w >> 31) << 12 | (w >> 7 & 1) << 11 | (w >> 25 & 63) << 5 | (w >> 8 & 15) << 1, 13));
        }
        case 0x0F: if (f3 > 1) break; return next; // fence, fence.i, pause
        case 0x2F: {
            if (f3 != 2 && f3 != 3) break;
            u32 n = 1u << f3, bits = 8 * n, kind = w >> 27;
            if (kind == 3) { // sc
                bool ok = reserved == a;
                if (ok || a & (n - 1)) store(a, b, n);
                reserved = ~u64{0}, x[d] = !ok;
                return next;
            }
            u64 v = u64(sx(load(a, n), bits)), r = 0;
            b = u64(sx(b, bits));
            if (kind == 2) { x[d] = v, reserved = a; return next; } // lr
            switch (kind) {
                case 0: r = v + b; break;
                case 1: r = b; break;
                case 4: r = v ^ b; break;
                case 8: r = v | b; break;
                case 12: r = v & b; break;
                case 16: r = i64(v) < i64(b) ? v : b; break;
                case 20: r = i64(v) > i64(b) ? v : b; break;
                case 24: r = v < b ? v : b; break; // both sign-extended: the order of unsigned words stays
                case 28: r = v > b ? v : b; break;
                default: throw Trap{2, w, "unknown atomic instruction"};
            }
            store(a, r, n);
            x[d] = v;
            return next;
        }
        case 0x43: case 0x47: case 0x4B: case 0x4F: {
            if (w >> 26 & 1) break;
            u32 p = w >> 15 & 31, q = w >> 20 & 31, r = w >> 27;
            bool minus = w & 8, less = w & 4; // the product is negated, the third number is subtracted
            Rounding mode(w);
            if (mode.rm == 4) stop("rounding to nearest, ties away from zero, is not there for", w);
            if (w >> 25 & 1) set(d, fma(minus ? -D(p) : D(p), D(q), less ? -D(r) : D(r)));
            else set(d, fmaf(minus ? -S(p) : S(p), S(q), less ? -S(r) : S(r)));
            return next;
        }
        case 0x53:
            if (w >> 26 & 1) break;
            if (w >> 25 & 1) float_op<double>(w, D);
            else float_op<float>(w, S);
            return next;
        case 0x73: return system_op(w, a, next);
        default: break;
    }
    throw Trap{2, w, "unknown instruction"};
}

[[noreturn]] static void run() {
    for (;;) try {
        for (;;) {
            if (done >= look_at && !bare) next_thread();
            else if (done >= look_at) throw Trap{u64{1} << 63 | (soft_due && csr[mie] & 8 ? 3 : 7), 0, "interrupt"};
            pc = step();
            x[0] = 0;
            ++done;
        }
    } catch (const Trap& t) {
        x[0] = 0;
        pc = trap(t);
    }
}

int main(int argc, char** argv) {
    int k = 1;
    bool environment = false;
    for (; k < argc && argv[k][0] == '-'; ++k) (argv[k][1] == 'c' ? counts : argv[k][1] == 'e' ? environment : traces) = true;
    realpath(argv[0], self);
    if (k >= argc) return fprintf(stderr, "usage: rv64_run [-c] [-t] [-e] program [arguments]\n"), 2;
    ram = static_cast<u8*>(mmap(nullptr, room, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0));
    if (ram == MAP_FAILED) return perror("mmap"), 2;
    int fd = open(argv[k], O_RDONLY);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) < 0) return perror(argv[k]), 2;
    u8* e = static_cast<u8*>(mmap(nullptr, size_t(st.st_size), PROT_READ, MAP_PRIVATE, fd, 0));
    if (e == MAP_FAILED || st.st_size < 64 || !is_rv64(e)) return fprintf(stderr, "%s: not an RV64 program\n", argv[k]), 2;
    for (u32 c = 0; c < 65536; ++c)
        if ((c & 3) != 3) wide[c] = expand(c);
    aes_tables();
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
    bare = pc - ram_at < ram_size;
    threads[0].id = getpid();
    put(sigreturn_at, 0x0000007308B00893); // li a7, 139; ecall
    // The stack as Linux leaves it: argc, argv, environment, auxiliary values.
    u64 sp = 0x1F0000000, text = sp, words[600], m = 0;
    words[m++] = u64(argc - k);
    auto texts = [&](char** from) {
        for (; *from && m < 500; ++from) {
            size_t len = strlen(*from) + 1;
            text -= len;
            memcpy(ram + text, *from, len);
            words[m++] = text;
        }
        words[m++] = 0;
    };
    char* none = nullptr;
    texts(argv + k), texts(environment ? environ : &none);
    text = (text - 16) & ~u64{15};
    // Page size, clock ticks, the user twice, 16 random bytes.
    for (u64 v : {u64{6}, u64{4096}, u64{17}, u64{100}, u64{11}, u64{1000}, u64{12}, u64{1000}, u64{25}, text, u64{0}, u64{0}}) words[m++] = v;
    x[2] = (text - 8 * m) & ~u64{15};
    memcpy(ram + x[2], words, 8 * m);
    run();
}
