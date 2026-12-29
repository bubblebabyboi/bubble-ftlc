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
