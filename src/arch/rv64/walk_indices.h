// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

#pragma once
#include "ir/builder.h"
#include "ir/cfg.h"
#include "ir/util.h"

namespace Ftl::Backend {
using namespace IR;

// 32-bit indices like k * n + j in the innermost loops get a counter of their own, so that a turn adds n and does not multiply.
// (64-bit ones are part of the addresses that walk_pointers() handles.)
class IndexWalker {
public:
    explicit IndexWalker(Function& f) : f_(f) {}

    bool run() {
        Vec<Block*> body;
        Vec<u8> mark;
        for (usize k = 0; k < f_.blocks.size(); ++k) { // no blocks are made
            Block* h = f_.blocks[k];
            if (h->loop_depth == 0 || h->preds.size() != 2 || h->insts[0]->op != Op::Phi) continue;
            const usize back = dominates(h, h->preds[1]) ? 1 : 0;
            if (!dominates(h, h->preds[back]) || dominates(h, h->preds[1 - back]) || h->preds[1 - back]->succs.size() != 1) continue;
            mark.assign(f_.blocks.size(), 0);
            loop_body(h, {h->preds[back]}, body, mark);
            if (std::ranges::all_of(body, [&](const Block* b) { return b->loop_depth == h->loop_depth; })) loop(h, back, body, mark);
        }
        if (changed_)
            for (Inst* i : insts_of(f_))
                for (usize k = 0; k < i->ops.size(); ++k)
                    if (Inst* v = now_.find(i->ops[k])) set_operand(i, k, v);
        return changed_;
    }

private:
    struct Index { // (iv + k) * times + plus; without `times` it is a sum
        Inst *iv = nullptr, *times = nullptr, *plus = nullptr;
        i64 k = 0;
        bool same_line(const Index& o) const { return iv == o.iv && times == o.times && plus == o.plus; }
    };
    struct Line {
        Index at;
        Vec<Pair<Inst*, i64>> places;
    };
    Function& f_;
    bool changed_ = false;
    ValueMap now_; // what stands for an index now

    void loop(Block* h, usize back, const Vec<Block*>& body, const Vec<u8>& in) {
        Block *latch = h->preds[back], *pre = h->preds[1 - back];
        auto outside = [&](const Inst* v) { return !v->is_const() && !(v->block && in[v->block->id]); };
        auto counter = [&](Inst* v, Index& x) {
            x.k = 0;
            if (v->op == Op::Add && v->ops[1]->is_const()) x.k = v->ops[1]->imm, v = v->ops[0];
            if (v->op != Op::Phi || v->block != h) return false;
            const Inst* next = v->ops[back];
            return x.iv = v, next->op == Op::Add && next->ops[0] == v && next->ops[1]->is_const();
        };
        auto product = [&](const Inst* v, Index& x) {
            if (v->op != Op::Mul) return false;
            for (usize k = 0; k < 2; ++k)
                if (outside(v->ops[k]) && counter(v->ops[1 - k], x)) return x.times = v->ops[k], true;
            return false;
        };
        auto index = [&](const Inst* v, Index& x) {
            x = {};
            if (v->ty != Ty::I32) return false;
            if (product(v, x)) return true;
            if (v->op != Op::Add) return false;
            for (usize k = 0; k < 2; ++k)
                if (outside(v->ops[k]) && (product(v->ops[1 - k], x) || counter(v->ops[1 - k], x))) return x.plus = v->ops[k], true;
            return false;
        };
        Vec<Line> lines;
        Vec<const Inst*> inner; // products that are part of a sum
        for (const bool sums : {true, false})
            for (Block* b : body)
                for (Inst* v : b->insts) {
                    Index x;
                    if ((v->op == Op::Add) != sums || !dominates(b, latch) || !index(v, x) || contains(inner, v)) continue;
                    if (sums && x.times) inner.push_back(v->ops[v->ops[0] == x.plus ? 1 : 0]);
                    auto l = std::ranges::find_if(lines, [&](const Line& l) { return l.at.same_line(x); });
                    if (l == lines.end()) lines.push_back({x, {}}), l = lines.end() - 1;
                    l->places.push_back({v, x.k});
                }
        // A sum without a product has to be there twice before its own counter is worth it.
        erase_if(lines, [](const Line& l) { return !l.at.times && l.places.size() < 2; });
        if (lines.empty() || lines.size() > 4) return;
        for (const Line& l : lines) replace(l, h, back, pre, latch);
        changed_ = true;
    }
    void replace(const Line& l, Block* h, usize back, Block* pre, Block* latch) {
        const Index& x = l.at;
        IRBuilder b = IRBuilder(f_).before_terminator(pre);
        auto times = [&](i64 k) { // k * times
            if (!x.times) return b.constant(Ty::I32, k);
            return k == 1 ? x.times : b.make(Op::Mul, Ty::I32, {x.times, b.constant(Ty::I32, k)});
        };
        Inst* at = x.iv->ops[1 - back];
        if (x.times) at = at->is_const(0) ? nullptr : b.make(Op::Mul, Ty::I32, {at, x.times});
        if (x.plus) at = at && !at->is_const(0) ? b.make(Op::Add, Ty::I32, {at, x.plus}) : x.plus;
        if (!at) at = b.constant(Ty::I32, 0);
        Inst* phi = f_.new_inst(Op::Phi, Ty::I32);
        h->insert_at(0, phi);
        // It steps where iv does: the latch may be nothing but the way back.
        Block* steps = x.iv->ops[back]->block;
        if (std::ranges::any_of(l.places, [&](const auto& p) { return p.first->block != steps && !dominates(p.first->block, steps); })) steps = latch;
        Inst* next = IRBuilder(f_).before_terminator(steps).make(Op::Add, Ty::I32, {phi, times(x.iv->ops[back]->ops[1]->imm)});
        set_operands(phi, back ? OpList{at, next} : OpList{next, at});
        for (auto [v, k] : l.places)
            if (k) v->set_op(Op::Add), set_operands(v, {phi, times(k)});
            else now_.set(v, phi);
    }
};

}
