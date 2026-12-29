// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

#pragma once
#include "ir/builder.h"
#include "ir/cfg.h"
#include "ir/passes.h"
#include "ir/util.h"

namespace Ftl::Backend {
using namespace IR;

// c ? x : y is czero.eqz of x, czero.nez of y and an add. This finds forms that need less, and prepares tests of single bits.
class Choices {
public:
    explicit Choices(Function& f) : f_(f) {}

    bool run() {
        uses_.build(f_);
        for (Block* b : f_.blocks)
            for (usize k = 0; k < b->insts.size(); ++k) {
                Inst* i = b->insts[k];
                if (i->dead) continue;
                IRBuilder at = IRBuilder(f_).before(i);
                const usize before = b->insts.size();
                if (is_int_compare(i->op)) narrow_compare(i, at);
                else if (i->op == Op::Select) narrow_choice(i, at);
                else single_bit(i, at);
                k += b->insts.size() - before;
            }
        if (changed_) uses_.build(f_);
        for (Block* b : f_.blocks)
            for (usize k = 0; k < b->insts.size(); ++k)
                if (Inst* c = b->insts[k]; is_int_compare(c->op) && !c->dead) compare(c);
        if (changed_) uses_.build(f_);
        for (Block* b : f_.blocks)
            for (usize k = 0; k < b->insts.size(); ++k) {
                Inst* s = b->insts[k];
                if (s->op != Op::Select || s->dead || (s->ty != Ty::I32 && s->ty != Ty::I64)) continue;
                IRBuilder at = IRBuilder(f_).before(s);
                const usize before = b->insts.size();
                changed_ |= least(s, at) || constants(s, at) || operand(s, at);
                k += b->insts.size() - before;
            }
        return changed_;
    }

private:
    Function& f_;
    UseLists uses_;
    bool changed_ = false;

    bool known(const Inst* v) const { return usize(v->id) + 1 < uses_.start.size(); } // not made here
    bool used_once(const Inst* v) const { return known(v) && uses_.start[v->id + 1] - uses_.start[v->id] == 1; }
    static bool small(i64 v) { return v >= -2048 && v < 2048; }
    static i64 value(const Inst* c) { return c->ty == Ty::I64 ? c->imm : i64(i32(c->imm)); }
    static Inst* flag(IRBuilder& at, Inst* c, Ty ty) { return ty == Ty::I64 ? at.make(Op::ZExt, ty, {c}) : c; }

    // A 32-bit value is compared without its extension.
    void narrow_compare(Inst* c, IRBuilder& at) {
        Inst *x = c->ops[0], *k = c->ops[1];
        const bool plain = c->op == Op::Eq || c->op == Op::Ne || is_unsigned(c->op);
        if (!plain || x->op != Op::ZExt || x->ops[0]->ty != Ty::I32 || !k->is_const() || k->imm < 0 || k->imm > INT32_MAX) return;
        set_operands(c, {x->ops[0], at.constant(Ty::I32, k->imm)}), changed_ = true;
    }
    static bool is_unsigned(Op op) { return op == Op::Ult || op == Op::Ule || op == Op::Ugt || op == Op::Uge; }
    // And so is the choice between that value and a constant.
    void narrow_choice(Inst* s, IRBuilder& at) {
        const Inst* c = s->ops[0];
        for (usize side : {1, 2}) {
            Inst *x = s->ops[side], *k = s->ops[3 - side];
            if (s->ty != Ty::I64 || x->op != Op::ZExt || !is_unsigned(c->op) || c->ops[0] != x->ops[0] || c->ops[0]->ty != Ty::I32) continue;
            if (!k->is_const() || k->imm < 0 || k->imm > INT32_MAX) continue;
            Inst *w = x->ops[0], *end = at.constant(Ty::I32, k->imm);
            Inst* v = side == 1 ? at.select(s->ops[0], w, end) : at.select(s->ops[0], end, w);
            s->set_op(Op::ZExt), set_operands(s, {v}), changed_ = true;
            return;
        }
    }
    // One bit that is only tested is the lowest one after a shift, which bext does. And a shift reads six bits of its count.
    void single_bit(Inst* i, IRBuilder& at) {
        if (i->ty == Ty::I64 && (i->op == Op::Shl || i->op == Op::Shr || i->op == Op::Sar) && i->ops[1]->op == Op::And && i->ops[1]->ops[1]->is_const(63))
            set_operand(i, 1, i->ops[1]->ops[0]), changed_ = true;
        if (i->op != Op::And || !i->ops[1]->is_const() || (i->ty != Ty::I32 && i->ty != Ty::I64)) return;
        const u64 k = i->ty == Ty::I64 ? u64(i->ops[1]->imm) : u32(i->ops[1]->imm);
        if (k < 2048 || !std::has_single_bit(k) || !known(i)) return;
        for (const Inst* u : uses_.of(i))
            if (u->op != Op::CondBr && !((u->op == Op::Eq || u->op == Op::Ne) && u->ops[1]->is_const(0))) return;
        Inst* bit = at.make(Op::Shr, i->ty, {i->ops[0], at.constant(i->ty, std::countr_zero(k))});
        set_operands(i, {bit, at.constant(i->ty, 1)}), changed_ = true;
    }

    // A branch compares by itself. What is left asks for `slt`, and so not for the opposite of what that gives.
    void compare(Inst* c) {
        if (!known(c) || used_once(c)) return;
        const auto users = uses_.of(c);
        usize selects = 0, others = 0;
        for (Inst* u : users) {
            if (u->op == Op::Select && u->ops[0] == c && u->ops[1] != c && u->ops[2] != c) ++selects;
            else if (u->op != Op::CondBr) ++others;
        }
        if (!selects && !others) return;
        for (Inst* u : users)
            if (u->op == Op::CondBr) set_operand(u, 0, IRBuilder(f_).before(u).cmp(c->op, c->ops[0], c->ops[1])), changed_ = true;
        const bool constant = c->ops[1]->is_const(), above = c->op == Op::Sgt || c->op == Op::Ugt, not_above = c->op == Op::Sle || c->op == Op::Ule;
        if (others || !(c->op == Op::Sge || c->op == Op::Uge || (constant ? above : not_above))) return;
        for (Inst* s : users)
            if (s->op == Op::Select) {
                Inst *x = s->ops[1], *y = s->ops[2];
                set_operand(s, 1, y), set_operand(s, 2, x);
            }
        c->set_op(inverted_compare(c->op)), changed_ = true;
    }

    // x < 128 ? x : 127 is min(x, 127).
    bool least(Inst* s, IRBuilder& at) {
        Inst* c = s->ops[0];
        if (!is_int_compare(c->op) || c->op == Op::Eq || c->op == Op::Ne || !c->ops[1]->is_const() || c->ops[0]->ty != s->ty) return false;
        Inst* x = c->ops[0];
        const usize side = s->ops[1] == x ? 1 : 2;
        Inst* end = s->ops[3 - side];
        if (s->ops[side] != x || !end->is_const()) return false;
        const bool below = c->op == Op::Slt || c->op == Op::Ult || c->op == Op::Sge || c->op == Op::Uge;
        const i64 k = value(c->ops[1]), other = value(end);
        if (k == other || (below ? k == INT64_MIN || k - 1 != other : k == INT64_MAX || k + 1 != other)) return false;
        if (s->ty == Ty::I32 && (other != i32(other) || k != i32(k))) return false;
        if ((c->op == Op::Ult || c->op == Op::Uge) ? k == 0 : (c->op == Op::Ule || c->op == Op::Ugt) && k == -1) return false;
        set_operand(s, 0, at.cmp(c->op, x, end));
        return true;
    }

    // c ? a : b with constants is (c ? a - b : 0) + b, or (c << n) + b.
    bool constants(Inst* s, IRBuilder& at) {
        Inst *c = s->ops[0], *a = s->ops[1], *b = s->ops[2];
        if (!a->is_const() || !b->is_const() || value(a) == value(b)) return false;
        const bool single = used_once(c) && is_int_compare(c->op);
        const auto difference = [&](const Inst* x, const Inst* y) {
            const i64 d = i64(u64(value(x)) - u64(value(y)));
            return s->ty == Ty::I64 ? d : i64(i32(d));
        };
        if (single && small(value(a)) && difference(b, a) == 1) c = at.cmp(inverted_compare(c->op), c->ops[0], c->ops[1]), std::swap(a, b);
        const i64 d = difference(a, b);
        const bool order = is_int_compare(c->op) && c->op != Op::Eq && c->op != Op::Ne;
        if (small(value(b)) && ((d == 1 && is_boolean(c)) || (d > 0 && std::has_single_bit(u64(d)) && order))) {
            Inst* v = flag(at, c, s->ty);
            if (d > 1) v = at.make(Op::Shl, s->ty, {v, at.constant(s->ty, std::countr_zero(u64(d)))});
            return s->set_op(Op::Add), set_operands(s, {v, at.constant(s->ty, value(b))}), true;
        }
        if (a->is_const(0) || b->is_const(0)) return false;
        const bool second = small(value(b));
        if (!second && !small(value(a))) return false;
        Inst *zero = at.constant(s->ty, 0), *more = at.constant(s->ty, second ? d : -d);
        Inst* v = second ? at.select(c, more, zero) : at.select(c, zero, more);
        return s->set_op(Op::Add), set_operands(s, {v, second ? b : a}), true;
    }

    // c ? x + y : x is x + (c ? y : 0), with one czero and not two. So for every operation that does nothing with a zero.
    bool operand(Inst* s, IRBuilder& at) {
        Inst* c = s->ops[0];
        for (usize side : {1, 2}) {
            Inst *v = s->ops[side], *x = s->ops[3 - side];
            if (!keeps(v->op) || !used_once(v) || v->ty != s->ty) continue;
            const usize k = v->ops[0] == x ? 1 : is_commutative(v->op) && v->ops[1] == x ? 0 : 2;
            if (k == 2) continue;
            Inst* y = v->ops[k];
            if (is_int_compare(c->op) && side == 1 && v->op == Op::Add && y->is_const() && (y->imm == 1 || y->imm == -1)) {
                s->set_op(y->imm == 1 ? Op::Add : Op::Sub);
                return set_operands(s, {x, flag(at, c, s->ty)}), true;
            }
            Inst* zero = at.constant(y->ty, 0);
            Inst* z = side == 1 ? at.select(c, y, zero) : at.select(c, zero, y);
            return s->set_op(v->op), set_operands(s, {x, z}), true;
        }
        return false;
    }
    static bool keeps(Op op) {
        return op == Op::Add || op == Op::Sub || op == Op::Or || op == Op::Xor || op == Op::Shl || op == Op::Shr || op == Op::Sar || op == Op::Rotl;
    }
};

}
