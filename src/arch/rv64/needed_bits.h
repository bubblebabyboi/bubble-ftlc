// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

#pragma once
#include "ir/builder.h"
#include "ir/passes.h"
#include "ir/util.h"

namespace Ftl::Backend {
using namespace IR;

// Which bits of each value anybody reads. Masks and extensions that only change other bits go, and constants may be the
// ones that fit into an instruction.
class NeededBits {
public:
    using MaybeSet = u64 (*)(const Inst*);
    NeededBits(Function& f, MaybeSet maybe_set) : f_(f), now_(f), maybe_set_(maybe_set) {}

    bool run() {
        join_fields();
        if (changed_) eliminate_dead_code(f_);
        if (!find()) return changed_;
        for (Block* b : f_.blocks)
            for (usize k = 0; k < b->insts.size(); ++k) {
                Inst* i = b->insts[k];
                const usize before = b->insts.size();
                if (!i->dead && is_word(i->ty) && usize(i->id) < need_.size()) simplify(i, need_[i->id]);
                k += b->insts.size() - before;
            }
        if (replaced_) now_.apply(f_);
        return changed_;
    }

private:
    Function& f_;
    Replacer now_;
    MaybeSet maybe_set_;
    Vec<u64> need_;
    bool changed_ = false, replaced_ = false;

    static bool is_word(Ty t) { return t == Ty::I32 || t == Ty::I64; }
    static u64 all(Ty t) { return t == Ty::I32 ? 0xFFFFFFFFu : ~u64{0}; }
    static u64 value(const Inst* c) { return u64(c->imm) & all(c->ty); }
    static bool small(Ty t, u64 v) { return fits(t == Ty::I32 ? i64(i32(v)) : i64(v)); }
    static bool fits(i64 v) { return v >= -2048 && v < 2048; }
    static u64 up_to_highest(u64 n) { return n ? ~u64{0} >> std::countl_zero(n) : 0; }

    // The bits of operand k that decide the bits n of i.
    static u64 read(const Inst* i, usize k, u64 n) {
        const u64 every = all(i->ops[k]->ty);
        const Inst* c = i->ops.size() == 2 && i->ops[1]->op == Op::Const ? i->ops[1] : nullptr;
        const u32 width = i->ty == Ty::I32 ? 32 : 64, by = c ? u32(c->imm) & (width - 1) : 0;
        switch (i->op) {
            case Op::Store: return k == 1 && is_int_ty(i->mem) && ty_size(i->mem) < 8 ? every & ((u64{1} << 8 * ty_size(i->mem)) - 1) : every;
            case Op::And: return k == 0 && c ? n & value(c) : n;
            case Op::Or: return k == 0 && c ? n & ~value(c) : n;
            case Op::Xor:
            case Op::Not:
            case Op::Copy:
            case Op::Phi:
            case Op::Trunc: return n;
            case Op::Select: return k == 0 ? every : n;
            case Op::Add:
            case Op::Sub:
            case Op::Mul:
            case Op::Neg: return up_to_highest(n);
            case Op::Shl: return k == 1 ? width - 1 : c ? n >> by : up_to_highest(n);
            case Op::Shr:
            case Op::Sar: {
                if (k == 1) return width - 1;
                if (!n) return 0;
                if (!c) return ~u64{0} << std::countr_zero(n) & every;
                const u64 sign = i->op == Op::Sar && n >> (width - 1 - by) ? u64{1} << (width - 1) : 0;
                return (n << by & every) | sign;
            }
            case Op::ZExt8: return n & 0xFF;
            case Op::ZExt16: return n & 0xFFFF;
            case Op::SExt8: return (n & 0xFF) | (n >> 7 ? 0x80 : 0);
            case Op::SExt16: return (n & 0xFFFF) | (n >> 15 ? 0x8000 : 0);
            case Op::ZExt: return n & every;
            case Op::SExt: return (n & every) | (n >> 31 && every == 0xFFFFFFFFu ? 0x80000000u : 0);
            default: return every;
        }
    }
    bool find() {
        need_.assign(usize(f_.next_id), 0);
        for (int round = 0; round < 12; ++round) {
            bool more = false;
            for (usize b = f_.blocks.size(); b-- > 0;) {
                const Vec<Inst*>& insts = f_.blocks[b]->insts;
                for (usize at = insts.size(); at-- > 0;) {
                    const Inst* i = insts[at];
                    if (i->dead) continue;
                    for (usize k = 0; k < i->ops.size(); ++k) {
                        u64& n = need_[i->ops[k]->id];
                        const u64 with = n | read(i, k, need_[i->id]);
                        more |= with != n, n = with;
                    }
                }
            }
            if (!more) return true;
        }
        return false;
    }

    void simplify(Inst* i, u64 need) {
        Inst* c = i->ops.size() == 2 && i->ops[1]->is_const() ? i->ops[1] : nullptr;
        const u64 unread = ~need & all(i->ty);
        auto becomes = [&](Inst* x) {
            if (x->ty == i->ty) now_.set(i, x), changed_ = replaced_ = true;
        };
        auto constant = [&](u64 k) {
            if (k != value(c)) set_operand(i, 1, IRBuilder(f_).before(i).constant(i->ty, i->ty == Ty::I32 ? i64(i32(k)) : i64(k))), changed_ = true;
        };
        if (!need) return;
        switch (i->op) {
            case Op::ZExt8:
            case Op::SExt8:
                if (!(need & ~u64{0xFF})) becomes(i->ops[0]);
                break;
            case Op::ZExt16:
            case Op::SExt16:
                if (!(need & ~u64{0xFFFF})) becomes(i->ops[0]);
                break;
            case Op::ZExt: // the word lies sign-extended in its register
                if (!(need >> 32) && i->ops[0]->ty == Ty::I32) i->set_op(Op::SExt), changed_ = true;
                break;
            case Op::Shr: // the upper half as a sign-extended word
                if (c && i->ty == Ty::I64 && c->imm == 32 && !(need >> 32)) i->set_op(Op::Sar), changed_ = true;
                break;
            case Op::And:
                if (!c) break;
                if ((value(c) & need) == need) becomes(i->ops[0]);
                else if (!small(i->ty, value(c)) && small(i->ty, value(c) | unread)) constant(value(c) | unread);
                else if (!small(i->ty, value(c)) && small(i->ty, value(c) & need)) constant(value(c) & need);
                break;
            case Op::Or:
            case Op::Xor:
                if (!c) break;
                if (!(value(c) & need)) becomes(i->ops[0]);
                else if (!small(i->ty, value(c)) && small(i->ty, value(c) | unread)) constant(value(c) | unread);
                else if (!small(i->ty, value(c)) && small(i->ty, value(c) & need)) constant(value(c) & need);
                break;
            default: break;
        }
    }

    // (x & 255) | (x >> 16 & 255) << 16 is x & 0xFF00FF: parts of one value that stay in their order are taken at once.
    struct Field { // (from << by, or >> -by) & mask
        Inst* from;
        i32 by;
        u64 mask;
        bool operator==(const Field&) const = default;
    };
    static u64 moved(u64 v, i32 by) { return by >= 0 ? v << by : v >> -by; }
    static Field field(Inst* v, int depth = 0) {
        const Inst* c = v->ops.size() == 2 && v->ops[1]->is_const() ? v->ops[1] : nullptr;
        const i32 width = v->ty == Ty::I32 ? 32 : 64;
        auto part = [&](u64 mask, i32 by = 0) {
            Field x = field(v->ops[0], depth + 1);
            x.by += by, x.mask = moved(x.mask, by) & mask;
            return x.mask && x.by > -width && x.by < width ? x : Field{v, 0, all(v->ty)};
        };
        if (depth < 6 && is_word(v->ty) && !v->ops.empty() && is_word(v->ops[0]->ty)) switch (v->op) {
                case Op::And: if (c) return part(value(c)); break;
                case Op::ZExt8: return part(0xFF);
                case Op::ZExt16: return part(0xFFFF);
                case Op::ZExt:
                case Op::Trunc: return part(0xFFFFFFFFu);
                case Op::Shl: if (c && c->imm >= 0 && c->imm < width) return part(all(v->ty), i32(c->imm)); break;
                case Op::Shr: if (c && c->imm >= 0 && c->imm < width) return part(all(v->ty), -i32(c->imm)); break;
                default: break;
            }
        return {v, 0, all(v->ty)};
    }
    Inst* make(const Field& x, Ty ty, IRBuilder& at) {
        Inst* v = x.from;
        u64 bits = maybe_set_(v);
        if (v->ty == Ty::I32 && ty == Ty::I64) v = at.make(Op::ZExt, ty, {v});
        if (v->ty == Ty::I64 && ty == Ty::I32 && x.by >= 0) v = at.make(Op::Trunc, ty, {v}), bits &= all(ty);
        if (x.by) v = at.make(x.by > 0 ? Op::Shl : Op::Shr, v->ty, {v, at.constant(v->ty, x.by > 0 ? x.by : -x.by)});
        bits = moved(bits, x.by) & all(v->ty);
        if (v->ty != ty) v = at.make(Op::Trunc, ty, {v}), bits &= all(ty);
        return bits & ~x.mask ? at.make(Op::And, ty, {v, at.constant(ty, ty == Ty::I32 ? i64(i32(x.mask)) : i64(x.mask))}) : v;
    }
    void join_fields() {
        UseLists uses;
        uses.build(f_);
        auto users = [&](const Inst* v) { return usize(v->id) + 1 < uses.start.size() ? uses.of(v) : std::span<Inst* const>{}; };
        auto inside = [&](const Inst* v, Ty ty) { return v->op == Op::Or && v->ty == ty && users(v).size() == 1; };
        for (Block* b : f_.blocks)
            for (usize k = 0; k < b->insts.size(); ++k) {
                Inst* i = b->insts[k];
                if ((i->op == Op::Xor || i->op == Op::Or) && !i->dead && is_word(i->ty)) { // (x & c) ^ (y & c) is (x ^ y) & c
                    Inst *x = i->ops[0], *y = i->ops[1];
                    if (x->op == Op::And && y->op == Op::And && x != y && x->ops[1]->is_const() && y->ops[1]->is_const() && value(x->ops[1]) == value(y->ops[1])
                        && users(x).size() == 1 && users(y).size() == 1) {
                        Inst* both = IRBuilder(f_).before(i).make(i->op, i->ty, {x->ops[0], y->ops[0]});
                        i->set_op(Op::And), set_operands(i, {both, x->ops[1]}), changed_ = true, ++k;
                    }
                }
                if (i->op != Op::Or || i->dead || !is_word(i->ty) || (inside(i, i->ty) && users(i)[0]->op == Op::Or && users(i)[0]->ty == i->ty)) continue;
                SmallVec<Inst*, 8> parts, open;
                open.push_back(i);
                while (!open.empty() && parts.size() < 9) {
                    Inst* v = open.back();
                    open.pop_back();
                    if (v == i || inside(v, i->ty)) open.push_back(v->ops[1]), open.push_back(v->ops[0]);
                    else parts.push_back(v);
                }
                if (parts.size() > 8) continue;
                SmallVec<Field, 8> fields;
                for (Inst* p : parts) {
                    const Field x = field(p);
                    auto same = std::ranges::find_if(fields, [&](const Field& y) { return y.from == x.from && y.by == x.by; });
                    if (same != fields.end() && !x.from->is_const()) same->mask |= x.mask;
                    else fields.push_back(x);
                }
                if (fields.size() == parts.size()) continue;
                const usize before = b->insts.size();
                IRBuilder at = IRBuilder(f_).before(i);
                Inst *sum = nullptr, *last = nullptr;
                for (const Field& x : fields) {
                    if (last) sum = sum ? at.make(Op::Or, i->ty, {sum, last}) : last;
                    last = make(x, i->ty, at);
                }
                if (sum) set_operands(i, {sum, last});
                else set_operands(i, {last, at.constant(i->ty, 0)});
                k += b->insts.size() - before, changed_ = true;
            }
    }
};

}
