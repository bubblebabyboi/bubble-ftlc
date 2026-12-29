// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

// Inline assembly on RISC-V: one instruction of this list, which may have ".balign 8" or 4 in front of it. Its inputs come in a0
// and a1, its result goes to a0.
struct Rv64Insn {
    StringView name;
    StringView args; // d: the result, a b: inputs, c: a CSR, n: a number at bit 20, z: a number at bit 15
    u32 bits;
};
static constexpr Rv64Insn rv64_insns[] = {
    {"csrr", "dc", 0x2073}, {"csrw", "ca", 0x1073}, {"csrs", "ca", 0x2073}, {"csrc", "ca", 0x3073}, {"csrrw", "dca", 0x1073},
    {"csrrs", "dca", 0x2073}, {"csrrc", "dca", 0x3073}, {"csrwi", "cz", 0x5073}, {"csrsi", "cz", 0x6073}, {"csrci", "cz", 0x7073},
    {"rdcycle", "d", 0xC0002073}, {"rdtime", "d", 0xC0102073}, {"rdinstret", "d", 0xC0202073}, {"wfi", "", 0x10500073}, {"mret", "", 0x30200073},
    {"clmul", "dab", 0x0A001033}, {"clmulr", "dab", 0x0A002033}, {"clmulh", "dab", 0x0A003033}, {"xperm4", "dab", 0x28002033},
    {"xperm8", "dab", 0x28004033}, {"pack", "dab", 0x08004033}, {"packh", "dab", 0x08007033}, {"packw", "dab", 0x0800403B},
    {"orc.b", "da", 0x28705013}, {"brev8", "da", 0x68705013}, {"aes64es", "dab", 0x32000033}, {"aes64esm", "dab", 0x36000033},
    {"aes64ds", "dab", 0x3A000033}, {"aes64dsm", "dab", 0x3E000033}, {"aes64ks2", "dab", 0x7E000033}, {"aes64ks1i", "dan", 0x31001013},
    {"aes64im", "da", 0x30001013}, {"sha256sum0", "da", 0x10001013}, {"sha256sum1", "da", 0x10101013}, {"sha256sig0", "da", 0x10201013},
    {"sha256sig1", "da", 0x10301013}, {"sha512sum0", "da", 0x10401013}, {"sha512sum1", "da", 0x10501013}, {"sha512sig0", "da", 0x10601013},
    {"sha512sig1", "da", 0x10701013}};

static i64 rv64_number(StringView t) {
    const bool hex = t.starts_with("0x");
    if (hex) t.remove_prefix(2);
    i64 v = 0;
    for (char ch : t) {
        const int digit = ch <= '9' ? ch - '0' : hex && ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : -1;
        if (digit < 0 || v > 4095) return -1;
        v = v * (hex ? 16 : 10) + digit;
    }
    return t.empty() ? -1 : v;
}
static i64 rv64_csr(StringView t) {
    static constexpr Pair<StringView, u32> names[] = {
        {"fflags", 1}, {"frm", 2}, {"fcsr", 3}, {"satp", 0x180}, {"mstatus", 0x300}, {"misa", 0x301}, {"medeleg", 0x302}, {"mideleg", 0x303},
        {"mie", 0x304}, {"mtvec", 0x305}, {"mcounteren", 0x306}, {"mcountinhibit", 0x320}, {"mscratch", 0x340}, {"mepc", 0x341},
        {"mcause", 0x342}, {"mtval", 0x343}, {"mip", 0x344}, {"mcycle", 0xB00}, {"minstret", 0xB02}, {"cycle", 0xC00}, {"time", 0xC01},
        {"instret", 0xC02}, {"vlenb", 0xC22}, {"mvendorid", 0xF11}, {"marchid", 0xF12}, {"mimpid", 0xF13}, {"mhartid", 0xF14}};
    static constexpr Pair<StringView, u32> numbered[] = {
        {"mhpmevent", 0x320}, {"mhpmcounter", 0xB00}, {"hpmcounter", 0xC00}, {"pmpcfg", 0x3A0}, {"pmpaddr", 0x3B0}};
    for (auto [name, n] : names)
        if (t == name) return n;
    for (auto [name, n] : numbered)
        if (t.starts_with(name))
            if (i64 k = rv64_number(t.substr(name.size())); k >= 0) return n + k;
    return rv64_number(t);
}

Stmt* Parser::rv64_system_asm(StringView t, const Vec<AsmOperand>& outs, const Vec<AsmOperand>& ins, SrcLoc loc) {
    i64 align = 0;
    if (t.starts_with(".balign ") && t.size() > 10 && (t[8] == '4' || t[8] == '8') && t[9] == ' ') align = t[8] - '0', t.remove_prefix(10);
    const usize space = min(t.find(' '), t.size());
    const Rv64Insn* insn = nullptr;
    for (const Rv64Insn& i : rv64_insns)
        if (i.name == t.substr(0, space)) insn = &i;
    if (!insn || outs.size() > 1 || ins.size() > 2) return nullptr;
    auto number = [](const AsmOperand& o) { return (o.e->ty->is_integer() || o.e->ty->is_ptr()) && !is_i128(o.e->ty); };
    for (const AsmOperand& o : outs)
        if (o.con != "=r" || !number(o) || !o.e->is_lvalue()) return nullptr;
    for (const AsmOperand& o : ins)
        if (!o.con.starts_with("r") || !number(o)) return nullptr;
    auto operand = [&](StringView arg) { // %0 or %[name]: its place among the operands
        for (usize k = 0; k < outs.size() + ins.size(); ++k) {
            String name = k < outs.size() ? outs[k].name : ins[k - outs.size()].name;
            ascii_lower(name);
            if (arg == "%" + std::to_string(k) || (!name.empty() && arg == "%[" + name + "]")) return k;
        }
        return SIZE_MAX;
    };
    u32 word = insn->bits;
    StringView rest = t.substr(min(space + 1, t.size()));
    for (char kind : insn->args) {
        const StringView arg = rest.substr(0, rest.find(','));
        rest.remove_prefix(min(arg.size() + 1, rest.size()));
        const usize k = operand(arg);
        const bool zero = arg == "zero" || arg == "x0";
        const u32 at = kind == 'd' ? 7 : kind == 'a' || kind == 'z' ? 15 : 20;
        i64 v = kind == 'c' ? rv64_csr(arg) : kind == 'n' || kind == 'z' ? rv64_number(arg) : zero ? 0 : -1;
        if (kind == 'd' && k < outs.size()) v = 10;
        if ((kind == 'a' || kind == 'b') && k != SIZE_MAX && k >= outs.size()) v = i64(10 + k - outs.size());
        if (v < 0 || v >= (kind == 'c' ? 4096 : 32)) return nullptr;
        word |= u32(v) << at;
    }
    if (!rest.empty()) return nullptr;
    Vec<Expr*> args;
    for (const AsmOperand& o : ins) args.push_back(o.e);
    Expr* e = asm_expr(AsmOp::A64Word, word | align << 32, args, loc);
    return expr_stmt(cast(outs.empty() ? e : assign(outs[0].e, cast(e, outs[0].e->ty)), void_type), loc);
}
