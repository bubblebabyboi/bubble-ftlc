// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

#include "ir/builder.h"
#include "ir/cfg.h"
#include "ir/passes.h"
#include "ir/util.h"

// In a loop that only shifts and xors, like the one that computes a CRC bit by bit, each bit of the result is the xor of some
// bits of what went in. The loop is run here on such sums instead of on numbers. If they turn out to be those of a CRC, a few
// carry-less multiplications take its place.
namespace Ftl::IR {
namespace {

u64 carryless(u64 a, u64 b) {
    u64 r = 0;
    for (; b; b >>= 1, a <<= 1) r ^= b & 1 ? a : 0;
    return r;
}

struct Bits {
    Array<u64, 64> of{}; // for each bit: the input bits in it
    u64 one = 0;         // and the bits that have a 1 added
    [[nodiscard]] u64 varying() const {
        u64 m = 0;
        for (u32 k = 0; k < 64; ++k) m |= u64{of[k] != 0} << k;
        return m;
    }
    void set(u32 k, u64 from, bool plus) { of[k] = from, one = (one & ~(u64{1} << k)) | u64{plus} << k; }
};

struct CrcLoop {
    Function& f;
    Block* header;
    const Vec<Block*>& body;
    const Vec<u8>& in;
    Vec<Pair<const Inst*, u32>>& widths; // of the results made so far

    struct Input {
        Inst* v = nullptr;
        u32 at = 0, bits = 0;
        bool cut = false; // it has more bits, which do not matter
    };
    Vec<Input> inputs;
    u32 input_bits = 0;
    UnorderedMap<const Inst*, Bits> known;
    bool ok = true;

    static u32 width(const Inst* v) { return v->ty == Ty::I64 ? 64 : 32; }

    // The value has at most n bits. A phi has them if its operands do whenever it does.
    bool fits(const Inst* v, u32 n, Vec<const Inst*>& phis, int& budget) const {
        if (n >= width(v)) return true;
        if (--budget < 0) return false;
        for (auto [made, bits] : widths)
            if (made == v) return n >= bits;
        auto of = [&](usize k, u32 m) { return fits(v->ops[k], m, phis, budget); };
        switch (v->op) {
            case Op::Const: return (v->ty == Ty::I32 ? u64(u32(v->imm)) : u64(v->imm)) >> n == 0;
            case Op::ZExt8: return n >= 8 || of(0, n);
            case Op::ZExt16: return n >= 16 || of(0, n);
            case Op::ZExt:
            case Op::Trunc: return of(0, n);
            case Op::Load: return v->mem != Ty::None && is_int_ty(v->mem) && !v->mem_signed && 8 * ty_size(v->mem) <= n;
            case Op::And: return of(0, n) || of(1, n);
            case Op::Or:
            case Op::Xor: return of(0, n) && of(1, n);
            case Op::Select: return of(1, n) && of(2, n);
            case Op::Shr:
            case Op::Sar: return v->ops[1]->is_const() && of(0, min(n + u32(v->ops[1]->imm & 63), width(v) - 1));
            case Op::Phi: {
                if (contains(phis, v)) return true;
                phis.push_back(v);
                const bool all = std::ranges::all_of(v->ops, [&](const Inst* o) { return fits(o, n, phis, budget); });
                phis.pop_back(); // it may be asked for again with fewer bits
                return all;
            }
            default: return false;
        }
    }
    Bits fail() { return ok = false, Bits{}; }
    Bits get(Inst* v) {
        Bits r;
        if (v->is_const()) return r.one = v->ty == Ty::I32 ? u32(v->imm) : u64(v->imm), r;
        if (auto it = known.find(v); it != known.end()) return it->second;
        if (in[v->block->id]) return fail();
        u32 n = width(v);
        for (u32 m : {32u, 16u, 8u}) {
            Vec<const Inst*> phis;
            int budget = 100;
            if (m < n && fits(v, m, phis, budget)) n = m;
        }
        if (input_bits + n > 64) return fail();
        for (u32 k = 0; k < n; ++k) r.of[k] = u64{1} << (input_bits + k);
        inputs.push_back({v, input_bits, n}), input_bits += n;
        return known[v] = r;
    }
    Bits choose(const Bits& c, const Bits& x, const Bits& y) {
        if (!c.varying()) return c.one ? x : y;
        if (c.varying() != 1 || c.one > 1) return fail();
        Bits r = y;
        for (u32 k = 0; k < 64; ++k) {
            if (x.of[k] != y.of[k]) return fail();
            if ((x.one ^ y.one) >> k & 1) r.set(k, y.of[k] ^ c.of[0], (y.one >> k ^ c.one) & 1);
        }
        return r;
    }
    Bits eval(Inst* i) {
        const u32 w = width(i);
        Bits a = get(i->ops[0]), b, r;
        if (i->op == Op::Select) return choose(a, get(i->ops[1]), get(i->ops[2]));
        if (i->ops.size() > 1) b = get(i->ops[1]);
        auto extended = [&](u32 n, bool sign) {
            for (u32 k = 0; k < w; ++k)
                if (k < n || sign) r.set(k, a.of[min(k, n - 1)], a.one >> min(k, n - 1) & 1);
            return r;
        };
        auto all_as_bit_0 = [&](bool inverted) {
            for (u32 k = 0; k < w; ++k) r.set(k, a.of[0], (a.one & 1) != inverted);
            return r;
        };
        const bool a_varies = a.varying(), b_varies = b.varying(), a_is_bit = a.varying() == 1 && a.one <= 1;
        const u64 ones = ~u64{0} >> (64 - w);
        switch (i->op) {
            case Op::ZExt: return extended(32, false);
            case Op::SExt: return extended(32, true);
            case Op::Trunc: return extended(32, false);
            case Op::ZExt8: return extended(8, false);
            case Op::SExt8: return extended(8, true);
            case Op::ZExt16: return extended(16, false);
            case Op::SExt16: return extended(16, true);
            case Op::Not: b.one = ones; [[fallthrough]];
            case Op::Xor:
                for (u32 k = 0; k < w; ++k) r.set(k, a.of[k] ^ b.of[k], (a.one ^ b.one) >> k & 1);
                return r;
            case Op::And:
            case Op::Or:
                for (u32 k = 0; k < w; ++k) {
                    const bool x = a.one >> k & 1, y = b.one >> k & 1, rules = i->op == Op::Or; // the constant that decides alone
                    if ((!a.of[k] && x == rules) || (!b.of[k] && y == rules)) r.set(k, 0, rules);
                    else if (!a.of[k]) r.set(k, b.of[k], y);
                    else if (!b.of[k] || (a.of[k] == b.of[k] && x == y)) r.set(k, a.of[k], x);
                    else return fail();
                }
                return r;
            case Op::Shl:
            case Op::Shr:
            case Op::Sar: {
                if (b_varies) return fail();
                const i32 n = i32(b.one & (w - 1));
                for (i32 k = 0; k < i32(w); ++k) {
                    i32 from = i->op == Op::Shl ? k - n : k + n;
                    if (i->op == Op::Sar) from = min(from, i32(w) - 1);
                    if (from >= 0 && from < i32(w)) r.set(u32(k), a.of[u32(from)], a.one >> from & 1);
                }
                return r;
            }
            default: break;
        }
        if (a_is_bit && !b_varies) {
            const bool eq = i->op == Op::Eq;
            if (i->op == Op::Neg) return all_as_bit_0(false);
            if ((i->op == Op::Add && b.one == ones) || (i->op == Op::Sub && b.one == 1)) return all_as_bit_0(true);
            if (i->op == Op::Mul) {
                for (u32 k = 0; k < w; ++k)
                    if (b.one >> k & 1) r.set(k, a.of[0], a.one & 1);
                return r;
            }
            if ((eq || i->op == Op::Ne) && b.one < 2) return r.set(0, a.of[0], (a.one != b.one) == !eq), r;
        }
        if (i->op == Op::Sub && !a_varies && !a.one && b.varying() == 1 && b.one <= 1) return a = b, all_as_bit_0(false);
        const u32 top = width(i->ops[0]) - 1;
        if ((i->op == Op::Slt || i->op == Op::Sge) && !b_varies && !b.one) return r.set(0, a.of[top], (a.one >> top & 1) == (i->op == Op::Slt)), r;
        // One bit against zero, as in (crc & 0x8000) != 0
        if ((i->op == Op::Eq || i->op == Op::Ne) && !b_varies && std::has_single_bit(a.varying())) {
            const u32 k = u32(std::countr_zero(a.varying()));
            const u64 differs = a.one ^ b.one;
            if (differs & ~a.varying()) return r.one = i->op == Op::Ne, r;
            return r.set(0, a.of[k], (differs >> k & 1) == (i->op == Op::Ne)), r;
        }
        if (a_varies || b_varies) return fail();
        const bool wide = width(i->ops[0]) == 64;
        auto as = [&](u64 v) { return wide ? i64(v) : i64(i32(v)); };
        if (is_int_compare(i->op)) return r.one = eval_compare(i->op, as(a.one), as(b.one), wide), r;
        i64 v = 0;
        if (i->ops.size() != 2 || !fold_int_binary(i->op, as(a.one), as(b.one), wide, v)) return fail();
        return r.one = u64(v) & ones, r;
    }
    void eval_all(const Block* b) {
        for (Inst* i : b->insts)
            if (ok && i->op != Op::Phi && !i->is_const() && !is_terminator(i->op)) known[i] = eval(i);
    }
    void enter(const Block* b, const Block* from) {
        Vec<Bits> v;
        const usize k = pred_index(b, from);
        if (k == SIZE_MAX) return void(ok = false);
        for (Inst* phi : b->phis()) v.push_back(get(phi->ops[k]));
        usize n = 0;
        for (Inst* phi : b->phis()) known[phi] = v[n++];
    }
    // The block after b, entered. A branch that depends on the input has to come together again at once.
    Block* step(Block* b) {
        eval_all(b);
        const Inst* t = b->terminator();
        if (!ok || (t->op != Op::Br && t->op != Op::CondBr)) return ok = false, nullptr;
        Block* next = b->succs[0];
        if (t->op == Op::CondBr) {
            const Bits c = get(t->ops[0]);
            if (c.varying()) {
                auto arm = [&](Block* s) { return in[s->id] && s != header && s->preds.size() == 1 && s->succs.size() == 1; };
                Block *yes = b->succs[0], *no = b->succs[1], *join = arm(yes) ? yes->succs[0] : yes;
                if (yes == no || join != (arm(no) ? no->succs[0] : no) || !in[join->id] || join == header || join->preds.size() != 2)
                    return ok = false, nullptr;
                if (yes != join) eval_all(yes);
                if (no != join) eval_all(no);
                const usize y = pred_index(join, yes != join ? yes : b), n = pred_index(join, no != join ? no : b);
                Vec<Bits> v;
                for (Inst* phi : join->phis()) v.push_back(choose(c, get(phi->ops[y]), get(phi->ops[n])));
                usize k = 0;
                for (Inst* phi : join->phis()) known[phi] = v[k++];
                return join;
            }
            next = b->succs[c.one ? 0 : 1];
        }
        if (in[next->id]) enter(next, b);
        return next;
    }

    struct Crc {
        Input crc, data; // without a value: there is no data
        u64 poly = 0, plus = 0;
        u32 turns = 0;
        u32 bits = 0; // 0: the lowest bit goes first; otherwise the size of the CRC, whose highest goes first
    };
    bool match(const Bits& s, Crc& c) const {
        Array<u64, 64> image{};
        u64 used = 0;
        for (u32 k = 0; k < 64; ++k) {
            used |= s.of[k];
            for (u32 v = 0; v < 64; ++v) image[v] |= (s.of[k] >> v & 1) << k;
        }
        Vec<Input> from;
        for (Input i : inputs) {
            const u64 bits = used >> i.at & (~u64{0} >> (64 - i.bits));
            if (!bits) continue;
            for (u32 n : {32u, 16u, 8u})
                if (n < i.bits && bits >> n == 0) i.bits = n, i.cut = true;
            from.push_back(i);
        }
        if (from.empty() || from.size() > 2) return false;
        // Which input is which, how many bits go through, and in what order: whatever gives the same images.
        for (u32 way = 0; way < 4 * 32; ++way) {
            const u32 n = way / 4 + 1, first = way & 1;
            if (first >= from.size()) continue;
            const Input* x = &from[first];
            const Input* d = from.size() == 2 ? &from[1 - first] : nullptr;
            const u32 size = way & 2 ? x->bits : 0;
            if (n < 4 || x->bits > 32 || (size && size < n)) continue;
            const u64 mask = size ? ~u64{0} >> (64 - size) : ~u64{0};
            const Input* last = size || x->bits >= n ? x : d;
            if (!last || last->bits < n) continue;
            const u64 poly = image[last->at + (size ? size - n : n - 1)];
            auto turned = [&](u64 v) {
                for (u32 k = 0; k < n; ++k)
                    v = size ? (v << 1 ^ (v >> (size - 1) & 1 ? poly : 0)) & mask : v >> 1 ^ (v & 1 ? poly : 0);
                return v;
            };
            bool good = poly && poly >> 32 == 0;
            for (u32 k = 0; k < x->bits; ++k) good = good && image[x->at + k] == turned(u64{1} << k);
            for (u32 k = 0; d && k < d->bits; ++k)
                good = good && image[d->at + k] == (k < n ? turned(u64{1} << (size ? k + size - n : k)) : 0);
            if (good) return c = {*x, d ? *d : Input{}, poly, s.one, n, size}, true;
        }
        return false;
    }
    Inst* build(IRBuilder& b, const Crc& c, Ty ty) const {
        const u32 turns = c.turns;
        const i64 n = turns;
        auto number = [&](u64 v) { return b.constant(Ty::I64, i64(v)); };
        auto two = [&](Op op, Inst* x, Inst* y) { return b.make(op, Ty::I64, {x, y}); };
        auto wide = [&](const Input& i) {
            Inst* v = i.v->ty == Ty::I64 ? i.v : b.make(Op::ZExt, Ty::I64, {i.v});
            return i.cut ? two(Op::And, v, number(~u64{0} >> (64 - i.bits))) : v;
        };
        auto times = [&](GOpKind k, Inst* x, u64 y) {
            Inst* r = two(Op::GOp, x, number(y));
            r->imm = i64(k);
            return r;
        };
        Inst* crc = wide(c.crc);
        Inst* data = c.data.v ? wide(c.data) : nullptr;
        Inst* r;
        if (!c.bits) {
            // q: what times the polynomial (the bit it leaves out included) gives the lowest n bits. The bits above are the result.
            u64 q = 0;
            for (u32 k = 0; k < turns; ++k)
                if (((carryless(q, c.poly << 1 | 1) ^ 1) >> k & 1) != 0) q |= u64{1} << k;
            Inst* x = data ? two(Op::Xor, crc, data) : crc;
            r = times(GOpKind::ClmulH, two(Op::Shl, times(GOpKind::Clmul, x, q), number(u64(64 - n))), c.poly << 1);
            if (c.crc.bits > turns) r = two(Op::Xor, r, two(Op::Shr, crc, number(u64(n))));
        } else {
            u64 q = u64{1} << n, rest = c.poly; // x^(bits + n) divided by the polynomial
            for (i64 k = n - 1; k >= 0; --k) {
                const bool top = rest >> (c.bits - 1) & 1;
                q |= u64{top} << k, rest = rest << 1 ^ (top ? c.poly | u64{1} << c.bits : 0);
            }
            Inst* x = c.bits > turns ? two(Op::Shr, crc, number(c.bits - turns)) : crc;
            if (data) x = two(Op::Xor, x, c.data.bits > turns ? two(Op::And, data, number((u64{1} << n) - 1)) : data);
            r = times(GOpKind::Clmul, two(Op::Shr, times(GOpKind::Clmul, x, q), number(u64(n))), c.poly);
            if (c.bits > turns) r = two(Op::Xor, r, two(Op::Shl, crc, number(u64(n))));
            r = two(Op::And, r, number(~u64{0} >> (64 - c.bits)));
        }
        if (c.plus) r = two(Op::Xor, r, number(c.plus));
        return ty == Ty::I64 ? r : b.make(Op::Trunc, ty, {r});
    }

    bool run() {
        Block* pre = nullptr;
        for (Block* p : header->preds)
            if (!in[p->id]) {
                if (pre) return false;
                pre = p;
            }
        if (!pre || std::ranges::count(pre->succs, header) != 1) return false;
        enter(header, pre);
        Block *b = header, *last = nullptr;
        for (u32 steps = 0; ok && in[b->id]; ++steps) {
            if (steps > 600) return false;
            last = b, b = step(b);
            if (!ok) return false;
        }
        if (!ok || std::ranges::count(last->succs, b) != 1) return false;
        struct Out {
            Inst* old;
            Bits bits;
            Crc crc;
        };
        Vec<Out> outs;
        for (const Block* x : f.blocks) {
            if (in[x->id]) continue;
            for (const Inst* i : x->insts)
                for (usize k = 0; k < i->ops.size(); ++k) {
                    Inst* v = i->ops[k];
                    if (!v->block || !in[v->block->id] || v->is_const()) continue;
                    if (i->op == Op::Phi && in[x->preds[k]->id] && x->preds[k] != last) return false;
                    if (any_of(outs, [&](const Out& o) { return o.old == v; })) continue;
                    outs.push_back({v, get(v), {}});
                    if (!ok || (outs.back().bits.varying() && !match(outs.back().bits, outs.back().crc))) return false;
                }
        }
        if (none_of(outs, [](const Out& o) { return o.crc.crc.v != nullptr; })) return false;
        Block* n = f.new_block();
        n->count = pre->count, n->loop_depth = pre->loop_depth, n->in_handler = pre->in_handler;
        IRBuilder ib(f, n);
        ValueMap now;
        for (const Out& o : outs) {
            Inst* v = o.crc.crc.v ? build(ib, o.crc, o.old->ty) : ib.constant(o.old->ty, i64(o.bits.one));
            now.set(o.old, v);
            const u64 m = o.bits.varying() | o.bits.one;
            widths.push_back({v, u32(64 - std::countl_zero(m))});
        }
        for (Block* x : f.blocks)
            if (x != n && !in[x->id])
                for (Inst* i : x->insts)
                    for (usize k = 0; k < i->ops.size(); ++k) {
                        Inst* v = i->ops[k];
                        if (!v->block || !in[v->block->id]) continue;
                        set_operand(i, k, v->is_const() ? ib.constant(v->ty, v->imm) : now.get(v));
                    }
        ib.end(nullptr, b);
        pre->succs.replace(header, n);
        n->preds = {pre};
        const usize from = pred_index(b, last);
        b->preds.push_back(n);
        for (Inst* phi : b->phis()) add_operand(phi, phi->ops[from]);
        remove_pred(header, pre);
        return true;
    }
};

}

bool recognize_crc_loops(Function& f) {
    bool shifts = false, xors = false;
    for (const Inst* i : insts_of(f)) {
        shifts |= (i->op == Op::Shl || i->op == Op::Shr || i->op == Op::Sar) && i->ops[1]->is_const(1);
        xors |= i->op == Op::Xor;
    }
    if (!shifts || !xors) return false;
    auto allowed = [](const Inst* i) {
        if (i->ty != Ty::None && i->ty != Ty::I32 && i->ty != Ty::I64) return false;
        return i->op == Op::Phi || i->op == Op::Const || i->op == Op::Mul || i->op == Op::Select || i->op == Op::Br || i->op == Op::CondBr || is_int_alu(i->op);
    };
    Vec<Pair<const Inst*, u32>> widths;
    bool changed = false;
    for (bool again = true; again;) {
        again = false;
        compute_rpo(f);
        compute_dominators(f);
        Vec<Block*> latches, body;
        for (Block* h : f.blocks) {
            latches.clear();
            for (Block* p : h->preds)
                if (dominates(h, p)) latches.push_back(p);
            if (latches.empty()) continue;
            Vec<u8> in(f.blocks.size() + 1, 0);
            loop_body(h, latches, body, in);
            usize n = 0;
            for (const Block* b : body) n += b->insts.size();
            if (n > 80 || !std::ranges::all_of(body, [&](const Block* b) { return std::ranges::all_of(b->insts, allowed); })) continue;
            if ((again = CrcLoop{f, h, body, in, widths}.run())) break;
        }
        if (again) f.cfg_changed(), remove_unreachable(f), changed = true;
    }
    return changed;
}

}
