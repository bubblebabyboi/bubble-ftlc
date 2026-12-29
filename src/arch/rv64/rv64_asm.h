// MIT License, see LICENSE

#pragma once
#include "support/containers.h"

namespace Ftl::RV64 {

constexpr u32 ZERO = 0, RA = 1, SP = 2, GP = 3, TP = 4, A0 = 10, A7 = 17;

constexpr u32 r_type(u32 op, u32 f3, u32 f7, u32 d, u32 a, u32 b) { return op | d << 7 | f3 << 12 | a << 15 | b << 20 | f7 << 25; }
constexpr u32 i_type(u32 op, u32 f3, u32 d, u32 a, i32 imm) { return op | d << 7 | f3 << 12 | a << 15 | (u32(imm) & 0xFFF) << 20; }
constexpr u32 s_type(u32 op, u32 f3, u32 a, u32 b, i32 imm) {
    return op | (u32(imm) & 31) << 7 | f3 << 12 | a << 15 | b << 20 | (u32(imm) >> 5 & 0x7F) << 25;
}
constexpr bool fits12(i64 v) { return v >= -2048 && v < 2048; }

// The offsets of branches and jumps, to be or-ed into the instruction.
constexpr u32 b_off(i64 o) {
    u32 v = u32(o);
    return (v >> 11 & 1) << 7 | (v >> 1 & 15) << 8 | (v >> 5 & 63) << 25 | (v >> 12 & 1) << 31;
}
constexpr u32 j_off(i64 o) {
    u32 v = u32(o);
    return (v >> 12 & 0xFF) << 12 | (v >> 11 & 1) << 20 | (v >> 1 & 0x3FF) << 21 | (v >> 20 & 1) << 31;
}
constexpr bool branch_reaches(i64 o) { return o >= -4096 && o < 4096; }
constexpr bool jump_reaches(i64 o) { return o >= -(i64{1} << 20) && o < i64{1} << 20; }

// w: the 32-bit form, whose result is sign-extended.
enum class Alu : u8 { Add, Sub, Sll, Slt, Sltu, Xor, Srl, Sra, Or, And, Mul, Mulh, Mulhsu, Mulhu, Div, Divu, Rem, Remu,
                      Andn, Orn, Xnor, Rol, Ror, Min, Minu, Max, Maxu, Sh1add, Sh2add, Sh3add, Bclr, Bext, Binv, Bset,
                      CzeroEqz, CzeroNez };
constexpr u32 alu(Alu op, bool w, u32 d, u32 a, u32 b) {
    constexpr struct { u8 f7, f3; } t[] = {
        {0, 0}, {0x20, 0}, {0, 1}, {0, 2}, {0, 3}, {0, 4}, {0, 5}, {0x20, 5}, {0, 6}, {0, 7},
        {1, 0}, {1, 1}, {1, 2}, {1, 3}, {1, 4}, {1, 5}, {1, 6}, {1, 7},
        {0x20, 7}, {0x20, 6}, {0x20, 4}, {0x30, 1}, {0x30, 5}, {5, 4}, {5, 5}, {5, 6}, {5, 7},
        {0x10, 2}, {0x10, 4}, {0x10, 6}, {0x24, 1}, {0x24, 5}, {0x34, 1}, {0x14, 1}, {7, 5}, {7, 7}};
    return r_type(w ? 0x3B : 0x33, t[u8(op)].f3, t[u8(op)].f7, d, a, b);
}
constexpr u32 clmul(bool high, u32 d, u32 a, u32 b) { return r_type(0x33, high ? 3 : 1, 5, d, a, b); }
constexpr u32 add_uw(u32 d, u32 a, u32 b) { return r_type(0x3B, 0, 4, d, a, b); }

constexpr u32 addi(u32 d, u32 a, i32 k) { return i_type(0x13, 0, d, a, k); }
constexpr u32 addiw(u32 d, u32 a, i32 k) { return i_type(0x1B, 0, d, a, k); }
constexpr u32 slti(u32 d, u32 a, i32 k) { return i_type(0x13, 2, d, a, k); }
constexpr u32 sltiu(u32 d, u32 a, i32 k) { return i_type(0x13, 3, d, a, k); }
constexpr u32 xori(u32 d, u32 a, i32 k) { return i_type(0x13, 4, d, a, k); }
constexpr u32 ori(u32 d, u32 a, i32 k) { return i_type(0x13, 6, d, a, k); }
constexpr u32 andi(u32 d, u32 a, i32 k) { return i_type(0x13, 7, d, a, k); }
constexpr u32 slli(bool w, u32 d, u32 a, u32 n) { return i_type(w ? 0x1B : 0x13, 1, d, a, i32(n)); }
constexpr u32 srli(bool w, u32 d, u32 a, u32 n) { return i_type(w ? 0x1B : 0x13, 5, d, a, i32(n)); }
constexpr u32 srai(bool w, u32 d, u32 a, u32 n) { return i_type(w ? 0x1B : 0x13, 5, d, a, i32(n | 0x400)); }
constexpr u32 rori(bool w, u32 d, u32 a, u32 n) { return i_type(w ? 0x1B : 0x13, 5, d, a, i32(n | 0x600)); }
constexpr u32 slli_uw(u32 d, u32 a, u32 n) { return i_type(0x1B, 1, d, a, i32(n | 0x80)); }
constexpr u32 bseti(u32 d, u32 a, u32 n) { return i_type(0x13, 1, d, a, i32(n | 0x280)); }
constexpr u32 bclri(u32 d, u32 a, u32 n) { return i_type(0x13, 1, d, a, i32(n | 0x480)); }
constexpr u32 binvi(u32 d, u32 a, u32 n) { return i_type(0x13, 1, d, a, i32(n | 0x680)); }
constexpr u32 bexti(u32 d, u32 a, u32 n) { return i_type(0x13, 5, d, a, i32(n | 0x480)); }
constexpr u32 lui(u32 d, u32 hi20) { return 0x37 | d << 7 | hi20 << 12; }
constexpr u32 auipc(u32 d, u32 hi20) { return 0x17 | d << 7 | hi20 << 12; }
constexpr u32 mv(u32 d, u32 a) { return addi(d, a, 0); }
constexpr u32 sext_w(u32 d, u32 a) { return addiw(d, a, 0); }
constexpr u32 zext_w(u32 d, u32 a) { return add_uw(d, a, ZERO); }
constexpr u32 clz(bool w, u32 d, u32 a) { return i_type(w ? 0x1B : 0x13, 1, d, a, 0x600); }
constexpr u32 ctz(bool w, u32 d, u32 a) { return i_type(w ? 0x1B : 0x13, 1, d, a, 0x601); }
constexpr u32 cpop(bool w, u32 d, u32 a) { return i_type(w ? 0x1B : 0x13, 1, d, a, 0x602); }
constexpr u32 sext_b(u32 d, u32 a) { return i_type(0x13, 1, d, a, 0x604); }
constexpr u32 sext_h(u32 d, u32 a) { return i_type(0x13, 1, d, a, 0x605); }
constexpr u32 zext_b(u32 d, u32 a) { return andi(d, a, 255); }
constexpr u32 zext_h(u32 d, u32 a) { return r_type(0x3B, 4, 4, d, a, 0); }
constexpr u32 rev8(u32 d, u32 a) { return i_type(0x13, 5, d, a, 0x6B8); }
constexpr u32 orc_b(u32 d, u32 a) { return i_type(0x13, 5, d, a, 0x287); }

// size: log2 of the bytes.
constexpr u32 load(u32 size, bool sign, u32 d, u32 base, i32 off) { return i_type(0x03, size | (sign || size == 3 ? 0 : 4), d, base, off); }
constexpr u32 store(u32 size, u32 v, u32 base, i32 off) { return s_type(0x23, size, base, v, off); }
constexpr u32 fload(u32 size, u32 d, u32 base, i32 off) { return i_type(0x07, size, d, base, off); }
constexpr u32 fstore(u32 size, u32 v, u32 base, i32 off) { return s_type(0x27, size, base, v, off); }

enum class Cc : u8 { Eq = 0, Ne = 1, Lt = 4, Ge = 5, Ltu = 6, Geu = 7 };
constexpr Cc invert(Cc c) { return Cc(u8(c) ^ 1); }
constexpr u32 branch(Cc c, u32 a, u32 b) { return s_type(0x63, u8(c), a, b, 0); }
constexpr u32 jal(u32 d) { return 0x6F | d << 7; }
constexpr u32 jalr(u32 d, u32 a, i32 off) { return i_type(0x67, 0, d, a, off); }
constexpr u32 ret() { return jalr(ZERO, RA, 0); }
constexpr u32 nop() { return addi(ZERO, ZERO, 0); }
constexpr u32 ecall() { return 0x73; }
constexpr u32 ebreak() { return 0x100073; }
constexpr u32 fence() { return 0x0FF0000F; }
constexpr u32 fence_i() { return 0x100F; }
constexpr u32 pause() { return 0x0100000F; }
constexpr u32 csrrw(u32 d, u32 csr, u32 a) { return i_type(0x73, 1, d, a, i32(csr)); }
constexpr u32 csrrs(u32 d, u32 csr, u32 a) { return i_type(0x73, 2, d, a, i32(csr)); }

enum class Amo : u8 { Add = 0, Swap = 1, Lr = 2, Sc = 3, Xor = 4, Or = 8, And = 12 };
// size: 2 or 3. Slopcore has no atomics of one or two bytes.
constexpr u32 amo(Amo op, u32 size, u32 d, u32 v, u32 addr, bool aq, bool rl) {
    return r_type(0x2F, size, u32(op) << 2 | u32(aq) << 1 | u32(rl), d, addr, v);
}

// dbl: 1 for double. rm 7 rounds as the program has set it, 1 toward zero.
enum class Fp : u8 { Add = 0, Sub = 4, Mul = 8, Div = 12 };
constexpr u32 fbin(Fp op, u32 dbl, u32 d, u32 a, u32 b) { return r_type(0x53, 7, u32(op) | dbl, d, a, b); }
constexpr u32 fsqrt(u32 dbl, u32 d, u32 a) { return r_type(0x53, 7, 0x2C | dbl, d, a, 0); }
constexpr u32 fsgnj(u32 dbl, u32 d, u32 a, u32 b) { return r_type(0x53, 0, 0x10 | dbl, d, a, b); }
constexpr u32 fsgnjn(u32 dbl, u32 d, u32 a, u32 b) { return r_type(0x53, 1, 0x10 | dbl, d, a, b); }
constexpr u32 fsgnjx(u32 dbl, u32 d, u32 a, u32 b) { return r_type(0x53, 2, 0x10 | dbl, d, a, b); }
constexpr u32 fmv(u32 d, u32 a) { return fsgnj(1, d, a, a); }
constexpr u32 feq(u32 dbl, u32 d, u32 a, u32 b) { return r_type(0x53, 2, 0x50 | dbl, d, a, b); }
constexpr u32 flt(u32 dbl, u32 d, u32 a, u32 b) { return r_type(0x53, 1, 0x50 | dbl, d, a, b); }
constexpr u32 fle(u32 dbl, u32 d, u32 a, u32 b) { return r_type(0x53, 0, 0x50 | dbl, d, a, b); }
// kind: 0 int, 1 unsigned, 2 long, 3 unsigned long.
constexpr u32 fcvt_to_int(u32 dbl, u32 kind, u32 d, u32 a, u32 rm = 1) { return r_type(0x53, rm, 0x60 | dbl, d, a, kind); }
constexpr u32 fcvt_from_int(u32 dbl, u32 kind, u32 d, u32 a) { return r_type(0x53, dbl && kind < 2 ? 0 : 7, 0x68 | dbl, d, a, kind); }
constexpr u32 fcvt_d_s(u32 d, u32 a) { return r_type(0x53, 0, 0x21, d, a, 0); }
constexpr u32 fcvt_s_d(u32 d, u32 a) { return r_type(0x53, 7, 0x20, d, a, 1); }
constexpr u32 fmv_to_int(u32 dbl, u32 d, u32 a) { return r_type(0x53, 0, 0x70 | dbl, d, a, 0); }
constexpr u32 fmv_from_int(u32 dbl, u32 d, u32 a) { return r_type(0x53, 0, 0x78 | dbl, d, a, 0); }
// a * b + c, with the product or c negated.
constexpr u32 fma(u32 dbl, u32 d, u32 a, u32 b, u32 c, bool minus_product, bool minus_c) {
    u32 op = minus_product ? (minus_c ? 0x4F : 0x4B) : (minus_c ? 0x47 : 0x43);
    return op | d << 7 | 7 << 12 | a << 15 | b << 20 | dbl << 25 | c << 27;
}

// Where a branch or jump goes, from its own address.
constexpr i32 branch_offset(u32 w) {
    return i32(w & 0x80000000) >> 19 | i32((w >> 7 & 1) << 11 | (w >> 25 & 63) << 5 | (w >> 8 & 15) << 1);
}
constexpr i32 jump_offset(u32 w) {
    return i32(w & 0x80000000) >> 11 | i32((w >> 12 & 0xFF) << 12 | (w >> 20 & 1) << 11 | (w >> 21 & 0x3FF) << 1);
}

// The 16-bit instructions (C and Zcb). Most of them reach only the registers 8 to 15.
constexpr bool near(u32 r) { return r >= 8 && r < 16; }
constexpr u32 field(i32 v, u32 from, u32 n, u32 to) { return (u32(v) >> from & ((1u << n) - 1)) << to; }
constexpr u32 imm6(i32 v) { return field(v, 5, 1, 12) | field(v, 0, 5, 2); }
constexpr bool in(i32 v, i32 step, i32 end) { return v >= 0 && v < end && v % step == 0; }

constexpr u32 short_load(u32 w, bool fp) {
    const u32 d = w >> 7 & 31, a = w >> 15 & 31, size = w >> 12 & 7;
    const i32 off = i32(w) >> 20;
    const u32 regs = (a - 8) << 7 | (d - 8) << 2, base = fp ? 0x2000 : 0x6000;
    if (size == 3) {
        if (a == SP && (d || fp) && in(off, 8, 512)) return base | 2 | d << 7 | field(off, 5, 1, 12) | field(off, 3, 2, 5) | field(off, 6, 3, 2);
        return near(a) && near(d) && in(off, 8, 256) ? base | regs | field(off, 3, 3, 10) | field(off, 6, 2, 5) : 0;
    }
    if (fp) return 0;
    if (size == 2 && a == SP && d && in(off, 4, 256)) return 0x4002 | d << 7 | field(off, 5, 1, 12) | field(off, 2, 3, 4) | field(off, 6, 2, 2);
    if (!near(a) || !near(d)) return 0;
    if (size == 2 && in(off, 4, 128)) return 0x4000 | regs | field(off, 3, 3, 10) | field(off, 2, 1, 6) | field(off, 6, 1, 5);
    if (size == 4 && in(off, 1, 4)) return 0x8000 | regs | field(off, 0, 1, 6) | field(off, 1, 1, 5);
    if (size == 5 && in(off, 2, 4)) return 0x8400 | regs | field(off, 1, 1, 5);
    return size == 1 && in(off, 2, 4) ? 0x8440 | regs | field(off, 1, 1, 5) : 0;
}
constexpr u32 short_store(u32 w, bool fp) {
    const u32 v = w >> 20 & 31, a = w >> 15 & 31, size = w >> 12 & 7;
    const i32 off = i32(w & 0xFE000000) >> 20 | i32(w >> 7 & 31);
    const u32 regs = (a - 8) << 7 | (v - 8) << 2, base = fp ? 0xA000 : 0xE000;
    if (size == 3) {
        if (a == SP && in(off, 8, 512)) return base | 2 | v << 2 | field(off, 3, 3, 10) | field(off, 6, 3, 7);
        return near(a) && near(v) && in(off, 8, 256) ? base | regs | field(off, 3, 3, 10) | field(off, 6, 2, 5) : 0;
    }
    if (fp) return 0;
    if (size == 2 && a == SP && in(off, 4, 256)) return 0xC002 | v << 2 | field(off, 2, 4, 9) | field(off, 6, 2, 7);
    if (!near(a) || !near(v)) return 0;
    if (size == 2 && in(off, 4, 128)) return 0xC000 | regs | field(off, 3, 3, 10) | field(off, 2, 1, 6) | field(off, 6, 1, 5);
    if (size == 0 && in(off, 1, 4)) return 0x8800 | regs | field(off, 0, 1, 6) | field(off, 1, 1, 5);
    return size == 1 && in(off, 2, 4) ? 0x8C00 | regs | field(off, 1, 1, 5) : 0;
}
constexpr u32 short_with_constant(u32 w) {
    const u32 d = w >> 7 & 31, a = w >> 15 & 31, kind = w >> 12 & 7, n = w >> 20 & 63;
    const i32 k = i32(w) >> 20;
    const bool small = k >= -32 && k < 32, same = near(d) && a == d;
    if (kind == 0) { // addi
        if (!d) return w == nop() ? 1 : 0;
        if (!a) return small ? 0x4001 | d << 7 | imm6(k) : 0;
        if (!k) return 0x8002 | d << 7 | a << 2;
        if (a == d && small) return 0x0001 | d << 7 | imm6(k);
        if (a != SP || k % 4) return 0;
        if (d == SP && k % 16 == 0 && k >= -512 && k < 512)
            return 0x6101 | field(k, 9, 1, 12) | field(k, 4, 1, 6) | field(k, 6, 1, 5) | field(k, 7, 2, 3) | field(k, 5, 1, 2);
        return near(d) && in(k, 4, 1024) ? (d - 8) << 2 | field(k, 4, 2, 11) | field(k, 6, 4, 7) | field(k, 2, 1, 6) | field(k, 3, 1, 5) : 0;
    }
    if (kind == 1 && w >> 26 == 0) return a == d && d && n ? 0x0002 | d << 7 | imm6(i32(n)) : 0;
    if (!same) return 0;
    const u32 r = (d - 8) << 7;
    if (kind == 1) return w >> 20 == 0x604 ? 0x9C65 | r : w >> 20 == 0x605 ? 0x9C6D | r : 0;
    if (kind == 4) return k == -1 ? 0x9C75 | r : 0;
    if (kind == 5 && n) return w >> 26 == 0 ? 0x8001 | r | imm6(i32(n)) : w >> 26 == 0x10 ? 0x8401 | r | imm6(i32(n)) : 0;
    if (kind == 7) return k == 255 ? 0x9C61 | r : small ? 0x8801 | r | imm6(k) : 0;
    return 0;
}
constexpr u32 short_binary(u32 w) {
    const u32 d = w >> 7 & 31;
    u32 a = w >> 15 & 31, b = w >> 20 & 31;
    const bool word = w >> 3 & 1;
    const u32 kind = w >> 25 << 3 | (w >> 12 & 7);
    if (kind == 0 && !word) { // add
        if (!d || (!a && !b)) return 0;
        if (!a || !b) return 0x8002 | d << 7 | (a | b) << 2;
        if (a == d || b == d) return 0x9002 | d << 7 | (a == d ? b : a) << 2;
        return 0;
    }
    if (word && !b && a == d && near(d) && (kind == 32 || kind == 36)) return (kind == 32 ? 0x9C71 : 0x9C69) | (d - 8) << 7;
    constexpr u32 sub = 32 << 3, mul = 1 << 3;
    if (b == d && kind != sub) b = a, a = d;
    if (a != d || !near(d) || !near(b)) return 0;
    const u32 regs = (d - 8) << 7 | (b - 8) << 2;
    if (word) return kind == sub ? 0x9C01 | regs : kind == 0 ? 0x9C21 | regs : 0;
    switch (kind) {
        case sub: return 0x8C01 | regs;
        case 4: return 0x8C21 | regs;
        case 6: return 0x8C41 | regs;
        case 7: return 0x8C61 | regs;
        case mul: return 0x9C41 | regs;
        default: return 0;
    }
}
// The 16-bit form of an instruction, 0: there is none. Not for branches and jumps to a place.
constexpr u32 short_form(u32 w) {
    const u32 d = w >> 7 & 31, a = w >> 15 & 31;
    const i32 k = i32(w) >> 20;
    switch (w & 127) {
        case 0x03: return short_load(w, false);
        case 0x07: return short_load(w, true);
        case 0x23: return short_store(w, false);
        case 0x27: return short_store(w, true);
        case 0x13: return short_with_constant(w);
        case 0x1B: return !(w >> 12 & 7) && a == d && d && k >= -32 && k < 32 ? 0x2001 | d << 7 | imm6(k) : 0;
        case 0x33:
        case 0x3B: return short_binary(w);
        case 0x37: {
            const i32 hi = i32(w) >> 12;
            return d && d != SP && hi && hi >= -32 && hi < 32 ? 0x6001 | d << 7 | imm6(hi) : 0;
        }
        case 0x67: return !k && a && d < 2 ? (d ? 0x9002 : 0x8002) | a << 7 : 0;
        case 0x73: return w == ebreak() ? 0x9002 : 0;
        default: return 0;
    }
}
constexpr bool has_short_branch(u32 w) { return (w >> 13 & 3) == 0 && !(w >> 20 & 31) && near(w >> 15 & 31); } // of a register with zero
constexpr u32 short_branch(u32 w, i32 o) {
    return (w >> 12 & 1 ? 0xE001 : 0xC001) | ((w >> 15 & 31) - 8) << 7 | field(o, 8, 1, 12) | field(o, 3, 2, 10) | field(o, 6, 2, 5)
        | field(o, 1, 2, 3) | field(o, 5, 1, 2);
}
constexpr u32 short_jump(i32 o) {
    return 0xA001 | field(o, 11, 1, 12) | field(o, 4, 1, 11) | field(o, 8, 2, 9) | field(o, 10, 1, 8) | field(o, 6, 1, 7) | field(o, 7, 1, 6)
        | field(o, 1, 3, 3) | field(o, 5, 1, 2);
}

struct Asm {
    Vec<u32> code;
    [[nodiscard]] usize pos() const { return code.size() * 4; }
    [[nodiscard]] u32 at(usize p) const { return code[p / 4]; }
    void set(usize p, u32 w) { code[p / 4] = w; }
    void ins(u32 w) { code.push_back(w); }

    // How many instructions li() takes.
    [[nodiscard]] static int li_length(i64 v) {
        Asm a;
        a.li(5, v);
        return int(a.code.size());
    }
    void li(u32 d, i64 v) {
        if (fits12(v)) return ins(addi(d, ZERO, i32(v)));
        if (v == i32(v)) {
            i32 lo = i32(u32(v) << 20) >> 20;
            u32 hi = (u32(v) - u32(lo)) >> 12;
            ins(lui(d, hi));
            if (lo) ins(addiw(d, d, lo));
            return;
        }
        if (std::has_single_bit(u64(v))) return ins(bseti(d, ZERO, u32(std::countr_zero(u64(v)))));
        if (u64(v) >> 32 == 0 && !(v & 0x7FF)) { // 32 bits, zero-extended
            li(d, i64(i32(u32(v))));
            return ins(zext_w(d, d));
        }
        int tail = std::countr_zero(u64(v));
        if (tail >= 12 || (tail > 0 && fits12(v >> tail))) {
            li(d, v >> tail);
            return ins(slli(false, d, d, u32(tail)));
        }
        int head = std::countl_zero(u64(v));
        if (head > 0 && fits12(i64(~u64{0} >> head) - v)) { // ones after zeros, less a little
            i64 less = i64(~u64{0} >> head) - v;
            ins(addi(d, ZERO, -1));
            ins(srli(false, d, d, u32(head)));
            if (less) ins(addi(d, d, i32(-less)));
            return;
        }
        i64 lo = i64(u64(v) << 52) >> 52;
        li(d, i64(u64(v) - u64(lo)));
        ins(addi(d, d, i32(lo)));
    }
};

}
