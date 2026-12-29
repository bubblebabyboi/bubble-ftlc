// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

// Inline assembly on RISC-V with several instructions. The block is compiled like a call: its operands lie in registers that a
// call may change, so it can use t0 to t6, a0 to a7, ft0 to ft11 and fa0 to fa7 as it likes, and no others. A block with one
// operand that names no register gets that operand wherever it lies: nothing is moved for it, so its instructions can be timed.
// Args as in rv64_insns, and i: 12 bits with a sign, h: a shift, m: a number and a register to load from, s: to store to,
// t: where a branch goes, j: where a jump goes, D A B C: float registers.
static constexpr Rv64Insn rv64_block_insns[] = {
    {"nop", "", 0x13}, {"ecall", "", 0x73}, {"ebreak", "", 0x100073}, {"unimp", "", 0xC0001073}, {"pause", "", 0x0100000F}, {"fence.i", "", 0x100F},
    {"add", "dab", 0x33}, {"sub", "dab", 0x40000033}, {"sll", "dab", 0x1033}, {"slt", "dab", 0x2033}, {"sltu", "dab", 0x3033},
    {"xor", "dab", 0x4033}, {"srl", "dab", 0x5033}, {"sra", "dab", 0x40005033}, {"or", "dab", 0x6033}, {"and", "dab", 0x7033},
    {"addw", "dab", 0x3B}, {"subw", "dab", 0x4000003B}, {"sllw", "dab", 0x103B}, {"srlw", "dab", 0x503B}, {"sraw", "dab", 0x4000503B},
    {"mul", "dab", 0x02000033}, {"mulh", "dab", 0x02001033}, {"mulhsu", "dab", 0x02002033}, {"mulhu", "dab", 0x02003033},
    {"div", "dab", 0x02004033}, {"divu", "dab", 0x02005033}, {"rem", "dab", 0x02006033}, {"remu", "dab", 0x02007033},
    {"mulw", "dab", 0x0200003B}, {"divw", "dab", 0x0200403B}, {"divuw", "dab", 0x0200503B}, {"remw", "dab", 0x0200603B}, {"remuw", "dab", 0x0200703B},
    {"addi", "dai", 0x13}, {"addiw", "dai", 0x1B}, {"slti", "dai", 0x2013}, {"sltiu", "dai", 0x3013}, {"xori", "dai", 0x4013},
    {"ori", "dai", 0x6013}, {"andi", "dai", 0x7013}, {"slli", "dah", 0x1013}, {"srli", "dah", 0x5013}, {"srai", "dah", 0x40005013},
    {"slliw", "dan", 0x101B}, {"srliw", "dan", 0x501B}, {"sraiw", "dan", 0x4000501B},
    {"sh1add", "dab", 0x20002033}, {"sh2add", "dab", 0x20004033}, {"sh3add", "dab", 0x20006033}, {"add.uw", "dab", 0x0800003B},
    {"andn", "dab", 0x40007033}, {"orn", "dab", 0x40006033}, {"xnor", "dab", 0x40004033}, {"rol", "dab", 0x60001033}, {"ror", "dab", 0x60005033},
    {"rori", "dah", 0x60005013}, {"min", "dab", 0x0A004033}, {"minu", "dab", 0x0A005033}, {"max", "dab", 0x0A006033}, {"maxu", "dab", 0x0A007033},
    {"clz", "da", 0x60001013}, {"ctz", "da", 0x60101013}, {"cpop", "da", 0x60201013}, {"sext.b", "da", 0x60401013}, {"sext.h", "da", 0x60501013},
    {"rev8", "da", 0x6B805013}, {"czero.eqz", "dab", 0x0E005033}, {"czero.nez", "dab", 0x0E007033},
    {"mv", "da", 0x13}, {"not", "da", 0xFFF04013}, {"neg", "db", 0x40000033}, {"negw", "db", 0x4000003B}, {"sext.w", "da", 0x1B},
    {"zext.b", "da", 0x0FF07013}, {"zext.w", "da", 0x0800003B}, {"seqz", "da", 0x00103013}, {"snez", "db", 0x3033},
    {"lb", "dm", 0x3}, {"lh", "dm", 0x1003}, {"lw", "dm", 0x2003}, {"ld", "dm", 0x3003}, {"lbu", "dm", 0x4003}, {"lhu", "dm", 0x5003}, {"lwu", "dm", 0x6003},
    {"sb", "bs", 0x23}, {"sh", "bs", 0x1023}, {"sw", "bs", 0x2023}, {"sd", "bs", 0x3023},
    {"flw", "Dm", 0x2007}, {"fld", "Dm", 0x3007}, {"fsw", "Bs", 0x2027}, {"fsd", "Bs", 0x3027},
    {"beq", "abt", 0x63}, {"bne", "abt", 0x1063}, {"blt", "abt", 0x4063}, {"bge", "abt", 0x5063}, {"bltu", "abt", 0x6063}, {"bgeu", "abt", 0x7063},
    {"bgt", "bat", 0x4063}, {"ble", "bat", 0x5063}, {"bgtu", "bat", 0x6063}, {"bleu", "bat", 0x7063}, {"beqz", "at", 0x63}, {"bnez", "at", 0x1063},
    {"bltz", "at", 0x4063}, {"bgez", "at", 0x5063}, {"bgtz", "bt", 0x4063}, {"blez", "bt", 0x5063}, {"j", "j", 0x6F},
    {"fmv.x.d", "dA", 0xE2000053}, {"fmv.d.x", "Da", 0xF2000053}, {"fmv.x.w", "dA", 0xE0000053}, {"fmv.w.x", "Da", 0xF0000053},
    {"fadd.d", "DAB", 0x02007053}, {"fsub.d", "DAB", 0x0A007053}, {"fmul.d", "DAB", 0x12007053}, {"fdiv.d", "DAB", 0x1A007053},
    {"fadd.s", "DAB", 0x7053}, {"fsub.s", "DAB", 0x08007053}, {"fmul.s", "DAB", 0x10007053}, {"fdiv.s", "DAB", 0x18007053},
    {"fsqrt.d", "DA", 0x5A007053}, {"fsqrt.s", "DA", 0x58007053}, {"fmadd.d", "DABC", 0x02007043}, {"fmadd.s", "DABC", 0x7043},
    {"fmsub.d", "DABC", 0x02007047}, {"fmsub.s", "DABC", 0x7047}, {"fmin.d", "DAB", 0x2A000053}, {"fmax.d", "DAB", 0x2A001053},
    {"fmin.s", "DAB", 0x28000053}, {"fmax.s", "DAB", 0x28001053}, {"feq.d", "dAB", 0xA2002053}, {"flt.d", "dAB", 0xA2001053}, {"fle.d", "dAB", 0xA2000053},
    {"feq.s", "dAB", 0xA0002053}, {"flt.s", "dAB", 0xA0001053}, {"fle.s", "dAB", 0xA0000053}, {"fclass.d", "dA", 0xE2001053}, {"fclass.s", "dA", 0xE0001053},
    {"fcvt.d.s", "DA", 0x42000053}, {"fcvt.s.d", "DA", 0x40107053}, {"fcvt.d.w", "Da", 0xD2000053}, {"fcvt.d.l", "Da", 0xD2207053}};

// x10, a0 or fa0: the number of the register, or -1. The float registers are from 32 on.
static int rv64_register(StringView t) {
    static constexpr Pair<StringView, int> lone[] = {{"zero", 0}, {"ra", 1}, {"sp", 2}, {"gp", 3}, {"tp", 4}, {"fp", 8}};
    for (auto [name, r] : lone)
        if (t == name) return r;
    // The registers called PREFIX and FROM, FROM + 1 and so on to LAST.
    static constexpr struct { StringView prefix; int from, last, first; } runs[] = {
        {"x", 0, 31, 0}, {"a", 0, 7, 10}, {"t", 0, 2, 5}, {"t", 3, 6, 28}, {"s", 0, 1, 8}, {"s", 2, 11, 18}, {"f", 0, 31, 32},
        {"fa", 0, 7, 42}, {"ft", 0, 7, 32}, {"ft", 8, 11, 60}, {"fs", 0, 1, 40}, {"fs", 2, 11, 50}};
    for (const auto& r : runs) {
        if (!t.starts_with(r.prefix)) continue;
        const i64 k = rv64_number(t.substr(r.prefix.size()));
        if (k >= r.from && k <= r.last) return r.first + int(k) - r.from;
    }
    return -1;
}
static bool rv64_call_may_change(int r) {
    const int k = r & 31;
    return r < 32 ? (k >= 5 && k <= 7) || (k >= 10 && k <= 17) || k >= 28 : k <= 7 || (k >= 10 && k <= 17) || k >= 28;
}
static StringView rv64_trim(StringView t) {
    while (!t.empty() && u8(t.front()) <= ' ') t.remove_prefix(1);
    while (!t.empty() && u8(t.back()) <= ' ') t.remove_suffix(1);
    return t;
}
static bool rv64_signed(StringView t, i64& v) {
    const bool minus = t.starts_with('-');
    if (minus) t.remove_prefix(1);
    const int base = t.starts_with("0x") ? 16 : 10;
    if (base == 16) t.remove_prefix(2);
    u64 n = 0;
    const auto [end, error] = std::from_chars(t.data(), t.data() + t.size(), n, base);
    v = i64(minus ? 0 - n : n);
    return !t.empty() && error == std::errc() && end == t.data() + t.size();
}

// The words of a block. One whose two low bits are not set says: align what follows to its upper 24 bits.
struct Rv64Block {
    struct Jump { usize at; String label; bool far; };
    Vec<u32> words;
    Vec<Pair<String, usize>> labels;
    Vec<Jump> jumps;

    bool lines(const Vec<StringView>& text, usize from, usize to, StringView& bad) {
        for (usize k = from; k < to; ++k) {
            if (i64 times; text[k].starts_with(".rept ") && rv64_signed(rv64_trim(text[k].substr(6)), times)) {
                usize end = k + 1;
                for (int depth = 0; end < to && (depth || text[end] != ".endr"); ++end) depth += text[end].starts_with(".rept") - (text[end] == ".endr");
                if (end == to || times < 0 || times > 65536) return bad = text[k], false;
                while (times--)
                    if (!lines(text, k + 1, end, bad)) return false;
                k = end;
            } else if (!line(text[k])) return bad = text[k], false;
        }
        return true;
    }
    bool line(StringView t) {
        if (const usize colon = t.find(':'); colon != StringView::npos) {
            labels.push_back({String(rv64_trim(t.substr(0, colon))), words.size()});
            t = rv64_trim(t.substr(colon + 1));
        }
        if (t.empty()) return true;
        const usize space = min(t.find_first_of(" \t"), t.size());
        const StringView name = t.substr(0, space);
        Vec<StringView> args;
        for (StringView rest = rv64_trim(t.substr(space)); !rest.empty();) {
            const usize comma = min(rest.find(','), rest.size());
            args.push_back(rv64_trim(rest.substr(0, comma)));
            rest.remove_prefix(min(comma + 1, rest.size()));
        }
        i64 v;
        if (name == ".option") return true; // no instruction here is made shorter
        if (name == ".balign" || name == ".p2align" || name == ".align") {
            if (args.size() != 1 || !rv64_signed(args[0], v) || v < 0 || (name == ".balign" ? v : i64{1} << min<i64>(v, 60)) > 16) return false;
            return words.push_back(u32(name == ".balign" ? max<i64>(v, 1) : 1 << v) << 8), true;
        }
        if (name == ".word" || name == ".4byte") {
            if (args.size() != 1 || !rv64_signed(args[0], v) || (v & 3) != 3) return false;
            return words.push_back(u32(v)), true;
        }
        if (name == "li") {
            const int r = args.size() == 2 ? rv64_register(args[0]) : -1;
            if (r < 0 || r > 31 || !rv64_call_may_change(r) || !rv64_signed(args[1], v)) return false;
            RV64::Asm a;
            a.li(u32(r), v);
            return words.insert(words.end(), a.code.begin(), a.code.end()), true;
        }
        if (name == "fence") {
            u32 sets[2] = {15, 15};
            if (args.size() != 0 && args.size() != 2) return false;
            for (usize k = 0; k < args.size(); ++k) {
                sets[k] = 0;
                for (char c : args[k]) {
                    const usize bit = StringView("wroi").find(c);
                    if (bit == StringView::npos) return false;
                    sets[k] |= 1u << bit;
                }
            }
            return words.push_back(0xF | sets[0] << 24 | sets[1] << 20), true;
        }
        for (const Rv64Insn& i : rv64_insns)
            if (i.name == name) return insn(i, args);
        for (const Rv64Insn& i : rv64_block_insns)
            if (i.name == name) return insn(i, args);
        return false;
    }
    bool insn(const Rv64Insn& in, const Vec<StringView>& args) {
        if (args.size() != in.args.size()) return false;
        u32 w = in.bits;
        for (usize k = 0; k < args.size(); ++k) {
            const char kind = in.args[k];
            StringView t = args[k];
            i64 v = 0;
            if (kind == 't' || kind == 'j') {
                jumps.push_back({words.size(), String(t), kind == 'j'});
                continue;
            }
            if (kind == 'c') {
                if ((v = rv64_csr(t)) < 0 || v > 4095) return false;
                w |= u32(v) << 20;
                continue;
            }
            if (kind == 'i' || kind == 'h' || kind == 'n' || kind == 'z') {
                const i64 least = kind == 'i' ? -2048 : 0, most = kind == 'i' ? 2047 : kind == 'h' ? 63 : 31;
                if (!rv64_signed(t, v) || v < least || v > most) return false;
                w |= (u32(v) & 0xFFF) << (kind == 'z' ? 15 : 20);
                continue;
            }
            if (kind == 'm' || kind == 's') { // 8(a0)
                const usize open = t.find('(');
                if (open == StringView::npos || !t.ends_with(')')) return false;
                if (open && (!rv64_signed(rv64_trim(t.substr(0, open)), v) || !RV64::fits12(v))) return false;
                w |= kind == 'm' ? (u32(v) & 0xFFF) << 20 : RV64::s_type(0, 0, 0, 0, i32(v));
                t = rv64_trim(t.substr(open + 1, t.size() - open - 2));
            }
            const bool fp = StringView("DABC").contains(kind);
            const int r = rv64_register(t);
            if (r < 0 || (r >= 32) != fp) return false;
            const bool written = kind == 'd' || kind == 'D';
            if (written && r && !rv64_call_may_change(r)) return false;
            w |= u32(r & 31) << (written ? 7 : kind == 'b' || kind == 'B' ? 20 : kind == 'C' ? 27 : 15);
        }
        return words.push_back(w), true;
    }
    // 1b is the last label 1 before it, 1f the next one.
    bool link(String& bad) {
        for (const Jump& j : jumps) {
            const bool numbered = j.label.size() > 1 && u8(j.label[0] - '0') < 10, back = j.label.back() == 'b';
            const String name = numbered ? j.label.substr(0, j.label.size() - 1) : j.label;
            usize to = SIZE_MAX;
            for (const auto& [label, at] : labels)
                if (label == name && (!numbered || (back ? at <= j.at : at > j.at)) && (to == SIZE_MAX || back)) to = at;
            const i64 off = to == SIZE_MAX ? 1 : (i64(to) - i64(j.at)) * 4;
            for (usize k = min(to, j.at); off != 1 && k < max(to, j.at); ++k)
                if ((words[k] & 3) != 3) return bad = "an alignment between a branch and its label", false;
            if (off == 1 || (!j.far && !RV64::branch_reaches(off))) return bad = j.label, false;
            words[j.at] |= j.far ? RV64::j_off(off) : RV64::b_off(off);
        }
        return true;
    }
};

Stmt* Parser::rv64_block_asm(const String& tmpl, Vec<AsmOperand>& outs, Vec<AsmOperand>& ins, const Vec<String>& clobbers, SrcLoc loc) {
    auto unsupported = [&](StringView what) { fatal(loc, "inline assembly for RISC-V: FTLC does not support '{}' yet", what); };
    // Registers that the text or the clobbers name are not given to operands.
    u64 named = 0;
    auto name_registers = [&](StringView t) {
        for (usize k = 0; k < t.size();) {
            usize end = k;
            while (end < t.size() && (isalnum(u8(t[end])) || t[end] == '.')) ++end;
            if (const int r = rv64_register(t.substr(k, end - k)); r >= 0) named |= u64{1} << r;
            k = max(end, k + 1);
        }
    };
    name_registers(tmpl);
    for (const String& c : clobbers) name_registers(c);
    const bool names_none = !named;

    struct Slot { AsmOperand* o; int reg = -1; bool in, out, fp, address; String text; };
    Vec<Slot> slots;
    for (Vec<AsmOperand>* list : {&outs, &ins})
        for (AsmOperand& o : *list) {
            const bool out = list == &outs, address = o.con.find_first_of("mAoQ") != String::npos;
            Slot s{.o = &o, .in = !out || o.con.contains('+'), .out = out && !address, .fp = o.con.contains('f'), .address = address, .text = {}};
            if (i64 v; !out && !o.con.contains('r') && !address && !s.fp && constant_int(o.e, &v)) s.text = std::to_string(v), s.in = false;
            else if (!address && !s.fp && o.con.find_first_of("r0123456789") == String::npos) unsupported(o.con);
            if ((out || address) && !o.e->is_lvalue()) fatal(loc, "an asm operand with the constraint \"{}\" must be an lvalue", o.con);
            if (!address && s.text.empty() && (is_i128(o.e->ty) || o.e->ty->is_struct() || o.e->ty->is_float() != s.fp)) unsupported(o.con);
            slots.push_back(std::move(s));
        }
    // The k-th argument of the block comes in the k-th of a0 to a7. A float comes there too, and is moved to fa0 + k.
    auto pick = [&](u32 from, u32 count) {
        for (u32 r = from; r < from + count; ++r)
            if (!(named >> r & 1)) return named |= u64{1} << r, int(r);
        return -1;
    };
    usize results = 0;
    bool fp_result = false;
    for (Slot& s : slots) results += s.out, fp_result |= s.out && s.fp;
    for (Slot& s : slots)
        if (s.o->e->kind == ExprKind::Var && s.o->e->var && s.text.empty() && !s.address)
            if (auto it = lx_.asm_regs.find(u64{s.o->e->var->name} << 32 | s.o->e->var->loc.line); it != lx_.asm_regs.end()) {
                s.reg = rv64_register(it->second);
                if (s.reg < RV64::A0 || s.reg > RV64::A7 || s.fp) unsupported(it->second);
                named |= u64{1} << s.reg;
            }
    auto matched = [&](const Slot& s) -> Slot* {
        const String& c = s.o->con;
        return c.size() == 1 && c[0] >= '0' && c[0] <= '9' && usize(c[0] - '0') < outs.size() ? &slots[c[0] - '0'] : nullptr;
    };
    for (Slot& s : slots)
        if ((s.in || s.address) && s.reg < 0 && s.text.empty() && !matched(s)) s.reg = pick(RV64::A0, 8);
    for (Slot& s : slots)
        if (Slot* m = matched(s)) s.reg = m->reg = m->reg < 0 ? pick(RV64::A0, 8) : m->reg;
    const int buffer = results > 1 || fp_result ? pick(RV64::A0, 8) : 0;
    for (Slot& s : slots)
        if (s.reg < 0 && s.text.empty() && (s.reg = pick(RV64::A0, 8)) < 0 && (s.reg = pick(28, 4)) < 0) s.reg = pick(5, 3);
    for (Slot& s : slots) {
        if (!s.text.empty()) continue;
        const bool argument = s.in || s.address;
        if (s.reg < 0 || buffer < 0 || (argument && s.reg > RV64::A7)) unsupported("so many operands");
        s.text = s.address ? "0(x" + std::to_string(s.reg) + ")" : (s.fp ? "f" : "x") + std::to_string(s.reg);
        if (s.fp && (named >> (32 + s.reg) & 1)) unsupported("a float operand and fa0 to fa7 by name");
    }

    String text;
    for (usize i = 0; i < tmpl.size(); ++i) {
        if (tmpl[i] == '#' || (tmpl[i] == '/' && i + 1 < tmpl.size() && tmpl[i + 1] == '/')) {
            while (i < tmpl.size() && tmpl[i] != '\n') ++i;
            text += '\n';
            continue;
        }
        if (tmpl[i] != '%' || i + 1 == tmpl.size()) {
            text += tmpl[i] == ';' ? '\n' : char(tolower(u8(tmpl[i])));
            continue;
        }
        usize k = SIZE_MAX;
        ++i;
        if (tmpl[i] == 'z' && i + 1 < tmpl.size()) ++i; // %z0: a zero may be the register x0, which an operand in a register is not
        if (tmpl[i] == '%') {
            text += '%';
            continue;
        }
        if (tmpl[i] == '=') { // a number that no other block has; labels are the block's own anyway
            text += '0';
            continue;
        }
        if (tmpl[i] == '[') {
            const usize end = tmpl.find(']', i);
            for (usize s = 0; end != String::npos && s < slots.size(); ++s)
                if (slots[s].o->name == StringView(tmpl).substr(i + 1, end - i - 1)) k = s;
            if (k != SIZE_MAX) i = end;
        } else if (u8(tmpl[i] - '0') < 10) {
            for (k = 0; i < tmpl.size() && u8(tmpl[i] - '0') < 10; ++i) k = k * 10 + usize(tmpl[i] - '0');
            --i;
        }
        if (k >= slots.size()) unsupported(StringView(tmpl).substr(i - 1, 2));
        text += slots[k].text;
    }
    Vec<StringView> lines;
    for (StringView l : split(text, '\n')) lines.push_back(rv64_trim(l));
    Rv64Block block;
    for (const Slot& s : slots)
        if (s.in && s.fp) block.words.push_back(RV64::fmv_from_int(s.o->e->ty->size == 8, u32(s.reg), u32(s.reg)));
    StringView bad;
    if (!block.lines(lines, 0, lines.size(), bad)) unsupported(bad);
    if (String label; !block.link(label)) unsupported(label);
    usize place = 0;
    for (const Slot& s : slots) {
        if (!s.out) continue;
        if (!buffer) block.words.push_back(RV64::mv(RV64::A0, u32(s.reg)));
        else if (s.fp) block.words.push_back(RV64::fstore(s.o->e->ty->size == 8 ? 3 : 2, u32(s.reg), u32(buffer), i32(8 * place++)));
        else block.words.push_back(RV64::store(3, u32(s.reg), u32(buffer), i32(8 * place++)));
    }
    if (!buffer && results && block.words.back() == RV64::mv(RV64::A0, RV64::A0)) block.words.pop_back();
    lx_.strings.push_back(String(reinterpret_cast<const char*>(block.words.data()), block.words.size() * 4));
    const bool in_place = names_none && slots.size() <= 1 && !buffer && (slots.empty() || (!slots[0].fp && !slots[0].address));
    const i64 words = asm_imm(AsmOp::Blob, i64(lx_.strings.size() - 1) | (in_place ? asm_blob_in_place : 0));

    Expr* seq = nullptr;
    for (Slot& s : slots)
        if (s.out && s.o->e->kind != ExprKind::Var && !s.o->e->bit_width) seq = comma(seq, pin_address(s.o->e, loc));
    Expr* args[8] = {};
    auto pass = [&](int reg, Expr* e) {
        Var* v = new_temp(long_type, loc);
        seq = comma(seq, assign(var_ref(v, loc), cast(e, long_type)));
        args[reg - i32(RV64::A0)] = var_ref(v, loc);
    };
    auto as = [&](Expr* lvalue, Type* t) { return deref(cast(addr_of(lvalue), ptr(t)), loc); };
    for (Slot& s : slots) {
        Type* t = s.o->e->ty;
        if (s.address) pass(s.reg, addr_of(s.o->e));
        else if (s.in && s.fp) {
            Var* v = new_temp(Types::unqual(t), loc);
            seq = comma(seq, assign(var_ref(v, loc), s.o->e));
            pass(s.reg, as(var_ref(v, loc), t->size == 8 ? long_type : int_type));
        } else if (s.in) {
            Expr* e = decay(s.o->e);
            pass(s.reg, e->ty->size == 4 ? cast(e, int_type) : e); // a word lies sign-extended in its register
        }
    }
    Var* buf = buffer ? new_temp(array(long_type, i64(results)), loc) : nullptr;
    if (buf) pass(buffer, decay(var_ref(buf, loc)));
    Expr* call = mk(ExprKind::Syscall, long_type, loc);
    call->ival = words;
    usize used = 8;
    while (used && !args[used - 1]) --used;
    for (usize k = 0; k < used; ++k) call->args().push_back(args[k] ? args[k] : int_lit(0, long_type, loc));
    auto result = [&](Expr* v, Type* t) { return cast(t->kind == TypeKind::Bool ? cast(v, uchar_type) : v, t); };
    if (!buf)
        for (Slot& s : slots)
            if (s.out) call = assign(s.o->e, result(call, s.o->e->ty));
    seq = comma(seq, call);
    place = 0;
    for (Slot& s : slots) {
        if (!buf || !s.out) continue;
        Expr* from = index(var_ref(buf, loc), int_lit(i64(place++), long_type, loc), loc);
        Type* t = s.o->e->ty;
        seq = comma(seq, assign(s.o->e, s.fp ? as(from, Types::unqual(t)) : result(from, t)));
    }
    return expr_stmt(cast(seq, void_type), loc);
}
