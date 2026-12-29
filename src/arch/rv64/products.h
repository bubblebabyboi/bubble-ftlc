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
// (Products of 32 bits stay: slliw and addw for them brought nothing.)
class Products {
public:
    explicit Products(Function& f) : f_(f) {}

    bool run() {
        bool changed = false;
        for (Block* b : f_.blocks)
            for (usize at = 0; at < b->insts.size(); ++at) {
                Inst* i = b->insts[at];
                if (i->op != Op::Mul || i->dead || !i->ops[1]->is_const() || i->ty != Ty::I64) continue;
                const usize before = b->insts.size();
                IRBuilder ib = IRBuilder(f_).before(i);
                changed |= split(i, i->ops[1]->imm, ib);
                at += b->insts.size() - before;
            }
        return changed;
    }

private:
    Function& f_;

    static bool power(i64 k) { return k > 0 && std::has_single_bit(u64(k)); }
    static bool split(Inst* i, i64 k, IRBuilder& ib) {
        Inst* x = i->ops[0];
        const Ty ty = Ty::I64;
        auto times = [&](Inst* v, i64 by) {
            if (!power(by)) return ib.make(Op::Mul, ty, {v, ib.constant(ty, by)});
            return by == 1 ? v : ib.make(Op::Shl, ty, {v, ib.constant(ty, std::countr_zero(u64(by)))});
        };
        auto is = [&](Op op, Inst* a, Inst* b) { return i->set_op(op), set_operands(i, {a, b}), true; };
        if (k == INT64_MIN || k == 0 || k == 1 || one_shift_add(k)) return false;
        if (power(k - 1)) return is(Op::Add, times(x, k - 1), x);
        if (k < INT64_MAX && power(k + 1)) return is(Op::Sub, times(x, k + 1), x);
        if (k < 0 && power(1 - k)) return is(Op::Sub, x, times(x, 1 - k));
        if (k < 0) return false;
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
