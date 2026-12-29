// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

#pragma once
#include "ir/builder.h"
#include "ir/passes.h"
#include "ir/util.h"

namespace Ftl::Backend {
using namespace IR;

inline bool one_shift_add(i64 k) { return k == 3 || k == 5 || k == 9; } // sh1add, sh2add, sh3add of a value and itself

// A product takes four cycles and its constant a register. Where two shifts and additions do it, they take two.
// Products of 32 bits stay, slliw and addw for them brought nothing, but for those a loop waits for: h = h * 33 + c.
class Products {
public:
    Products(Function& f, const UseLists& uses) : f_(f), uses_(uses) {}

    // Needs loop depths.
    bool run() {
        bool changed = false;
        for (Block* h : f_.blocks)
            if (h->loop_depth)
                for (const Inst* p : h->phis())
                    if (p->ty == Ty::I32)
                        for (const Inst* v : p->ops) seen_.clear(), leads_to(p, v);
        for (Block* b : f_.blocks)
            for (usize at = 0; at < b->insts.size(); ++at) {
                Inst* i = b->insts[at];
                if (i->op == Op::MulHU || i->op == Op::MulHS) changed |= low_first(b, at);
                if (i->op != Op::Mul || i->dead || !i->ops[1]->is_const() || (i->ty != Ty::I64 && !contains(circular_, i))) continue;
                const usize before = b->insts.size();
                IRBuilder ib = IRBuilder(f_).before(i);
                const i64 k = i->ty == Ty::I32 ? i64(i32(i->ops[1]->imm)) : i->ops[1]->imm;
                changed |= split(i, k, ib) || split_scaled(i, k, ib);
                at += b->insts.size() - before;
            }
        return changed;
    }

private:
    Function& f_;
    const UseLists& uses_;
    Vec<const Inst*> circular_, seen_; // products that the next turn of a loop waits for

    // Whether `v` is made from `p`, which stands for what the turn before made. Products on the way are noted.
    bool leads_to(const Inst* p, const Inst* v) {
        if (v == p) return true;
        if (!(is_int_alu(v->op) || v->op == Op::Mul) || v->ty != Ty::I32 || v->block->loop_depth < p->block->loop_depth || contains(seen_, v) || seen_.size() > 32) return false;
        seen_.push_back(v);
        bool leads = false;
        for (const Inst* o : v->ops) leads |= leads_to(p, o);
        if (leads && v->op == Op::Mul) circular_.push_back(v);
        return leads;
    }

    // x * 200 that is only added to something: x * 25 takes two instructions, and times 8 is part of the addition.
    bool split_scaled(Inst* i, i64 k, IRBuilder& ib) {
        const u32 zeros = k > 0 ? u32(std::countr_zero(u64(k))) : 0;
        const auto users = uses_.of(i);
        const auto adds = [](const Inst* u) { return u->op == Op::Add && u->ty == Ty::I64 && u->ops[0] != u->ops[1] && !u->ops[1]->is_const(); };
        if (i->ty != Ty::I64 || zeros - 1 > 2 || !std::ranges::all_of(users, adds) || !split(i, k >> zeros, ib)) return false;
        IRBuilder behind = IRBuilder(f_).at_index(i->block, i->block->index_of(i) + 1);
        Inst* scaled = behind.make(Op::Shl, Ty::I64, {i, behind.constant(Ty::I64, zeros)});
        for (Inst* u : users) set_operand(u, u->ops[1] == i, scaled);
        return true;
    }
    // The low half of a product goes before the high one: the carry waits for it.
    static bool low_first(Block* b, usize at) {
        const Inst* high = b->insts[at];
        for (usize k = at + 1; k < min(at + 4, b->insts.size()); ++k)
            if (Inst* low = b->insts[k]; low->op == Op::Mul && low->ops == high->ops) return b->erase_at(k), b->insert_at(at, low), true;
        return false;
    }
    static bool power(i64 k) { return k > 0 && std::has_single_bit(u64(k)); }
    static bool split(Inst* i, i64 k, IRBuilder& ib) {
        Inst* x = i->ops[0];
        const Ty ty = i->ty;
        auto times = [&](Inst* v, i64 by) {
            if (!power(by)) return ib.make(Op::Mul, ty, {v, ib.constant(ty, by)});
            return by == 1 ? v : ib.make(Op::Shl, ty, {v, ib.constant(ty, std::countr_zero(u64(by)))});
        };
        auto is = [&](Op op, Inst* a, Inst* b) { return i->set_op(op), set_operands(i, {a, b}), true; };
        if (k == INT64_MIN || k == 0 || k == 1 || (ty == Ty::I64 && one_shift_add(k))) return false;
        if (power(k - 1)) return is(Op::Add, times(x, k - 1), x);
        if (k < INT64_MAX && power(k + 1)) return is(Op::Sub, times(x, k + 1), x);
        if (k < 0 && power(1 - k)) return is(Op::Sub, x, times(x, 1 - k));
        if (k < 0 || ty == Ty::I32) return false;
        const u32 zeros = u32(std::countr_zero(u64(k)));
        if (zeros && one_shift_add(k >> zeros)) return is(Op::Shl, times(x, k >> zeros), ib.constant(ty, zeros));
        for (i64 by : {9, 5, 3})
            if (k % by == 0 && one_shift_add(k / by)) return is(Op::Mul, times(x, k / by), ib.constant(ty, by));
        for (i64 by : {8, 4, 2}) {
            if (power(k - by)) return is(Op::Add, times(x, k - by), times(x, by));
            if (k % by == 1 && one_shift_add(k / by)) return is(Op::Add, x, times(times(x, k / by), by));
            if (one_shift_add(k - by)) return is(Op::Add, times(x, k - by), times(x, by));
        }
        return false;
    }
};

}
