// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

#pragma once
#include "ir/builder.h"
#include "ir/cfg.h"
#include "ir/passes.h"
#include "ir/util.h"

namespace Ftl::Backend {
using namespace IR;

// for (i = a; i < n; i++) that only needs i to know when to stop, while a pointer p walks along: p runs up to p + (n - a) * size
// and the counter goes. Something has to be read or written through p in every turn, so that p is an address and no multiple
// of n - a, small numbers both, leads around the end of memory. Numbers of 64 bits may be anything: there i counts by one and
// p has to meet its end, and that is what `!=` tells whatever n is.
class EndPointers {
public:
    using Bits = u64 (*)(const Inst*);
    using Test = bool (*)(const Inst*);
    // `bits`: those a value may have set. `word`: whether it is one of 32 bits with its sign.
    EndPointers(Function& f, Bits bits, Test word, const UseLists* uses) : f_(f), bits_(bits), word_(word), uses_(uses) {}

    // Needs dominators, loop depths and frequencies.
    bool run() {
        bool changed = false;
        in_.assign(f_.blocks.size(), 0);
        for (Block* h : f_.blocks) {
            if (!h->loop_depth || h->insts[0]->op != Op::Phi || !enter(h)) continue;
            bool again = true;
            while (again) {
                again = false;
                for (Inst* i : h->phis())
                    if (counter(i) && drop(i)) {
                        changed = again = true, uses_ = nullptr;
                        break;
                    }
            }
        }
        return changed;
    }

    // Whether the counter `i` of the loop `h`, of which `gone` uses go away, is only needed for the end then. For walk_pointers().
    bool only_ends(Block* h, const Inst* i, const auto& goes) {
        in_.assign(f_.blocks.size(), 0);
        return enter(h) && counter(i) && ends(i, goes);
    }

private:
    Function& f_;
    Bits bits_;
    Test word_;
    const UseLists* uses_;
    UseLists own_;
    Vec<u8> in_; // the blocks of the loop
    Vec<Block*> body_, latches_;
    Block *h_ = nullptr, *pre_ = nullptr;
    usize entry_ = 0;
    i64 by_ = 0; // what the counter counts by
    struct End {
        Inst *test, *v, *bound; // v is the counter, or the counter and its step
        Op op;
        bool meets; // p has to meet its end
    };
    Vec<End> ends_;
    Block* exit_ = nullptr;         // where the loop is left, if what comes after it wants the counter
    Vec<Pair<Inst*, usize>> after_; // the operands that do
    static constexpr i64 most = i64{1} << 33;

    bool enter(Block* h) {
        h_ = h, pre_ = nullptr, latches_.clear();
        for (usize k = 0; k < h->preds.size(); ++k)
            if (dominates(h, h->preds[k])) latches_.push_back(h->preds[k]);
            else if (pre_) return false;
            else pre_ = h->preds[k], entry_ = k;
        if (!pre_ || pre_->succs.size() != 1 || latches_.empty()) return false;
        for (Block* b : body_) in_[b->id] = 0;
        loop_body(h, latches_, body_, in_);
        return true;
    }
    bool inside(const Inst* v) const { return v->block && in_[v->block->id]; }
    // A phi that steps by the same constant on every way back.
    bool steps(const Inst* p, i64& by) const {
        if (p->ty != Ty::I64) return false;
        by = 0;
        for (usize k = 0; k < p->ops.size(); ++k) {
            const Inst* n = p->ops[k];
            if (k == entry_) continue;
            if (n->op != Op::Add || n->ops[0] != p || !n->ops[1]->is_const() || (by && by != n->ops[1]->imm)) return false;
            by = n->ops[1]->imm;
        }
        return by != 0;
    }
    bool counter(const Inst* i) { return steps(i, by_); }
    bool small(const Inst* v, int depth = 0) const {
        if (v->is_const()) return v->imm > -most && v->imm < most;
        if (word_(v) || bits_(v) < u64(most)) return true;
        return depth < 2 && (v->op == Op::Add || v->op == Op::Sub) && small(v->ops[0], depth + 1) && small(v->ops[1], depth + 1);
    }

    bool test(Inst* u, Inst* v, const Inst* start) {
        const Inst* t = u->block->terminator();
        if (!is_int_compare(u->op) || t->op != Op::CondBr || t->ops[0] != u || uses_->of(u).end() - uses_->of(u).begin() != 1) return false;
        const bool left = u->ops[0] == v;
        End e{u, v, u->ops[left], left ? u->op : mirrored_compare(u->op), false};
        if (e.bound == v || inside(e.bound)) return false;
        if (e.op != Op::Eq && e.op != Op::Ne) {
            const bool sign = e.op < Op::Ult, near = small(e.bound) && small(start);
            const bool positive = by_ > 0 && bits_(e.bound) < u64(most) && bits_(start) < u64(most);
            if (near && (sign || positive)) { // the comparison of the addresses is one with a sign
                if (!sign) e.op = Op(int(e.op) - int(Op::Ult) + int(Op::Slt));
            } else {
                const bool stays = e.op == Op::Slt || e.op == Op::Ult; // while it holds
                if (by_ != 1 || !(stays || e.op == Op::Sge || e.op == Op::Uge) || in_[u->block->succs[stays ? 1 : 0]->id]) return false;
                e.meets = true;
            }
        }
        return ends_.push_back(e), true;
    }
    bool outside(Inst* u, const Inst* v) {
        for (usize k = 0; k < u->ops.size(); ++k) {
            if (u->ops[k] != v) continue;
            Block* at = u->op == Op::Phi ? u->block->preds[k] : u->block;
            while (!exit_ && at && !in_[at->id]) {
                if (at->preds.size() == 1 && in_[at->preds[0]->id]) exit_ = at;
                at = at->idom;
            }
            if (!exit_ || (at && !in_[at->id] && !dominates(exit_, at))) return false;
            after_.push_back({u, k});
        }
        return true;
    }
    bool ends(const Inst* i, const auto& goes) {
        if (!uses_) own_.build(f_), uses_ = &own_;
        ends_.clear(), after_.clear(), exit_ = nullptr;
        auto step = [&](const Inst* u) { return contains(i->ops, u) && u != i->ops[entry_]; };
        auto ok = [&](Inst* v) {
            return std::ranges::all_of(uses_->of(v), [&](Inst* u) {
                if (u == i || step(u) || goes(u)) return true;
                return inside(u) ? test(u, v, i->ops[entry_]) : outside(u, v);
            });
        };
        if (!ok(const_cast<Inst*>(i))) return false;
        for (usize k = 0; k < i->ops.size(); ++k)
            if (k != entry_ && usize(std::ranges::find(i->ops, i->ops[k]) - i->ops.begin()) == k && !ok(i->ops[k])) return false;
        // Getting the counter back from the pointer is work. After a loop from the middle on, which may be short, it is too much.
        return !ends_.empty() && (after_.empty() || i->ops[entry_]->is_const());
    }

    // The pointer that walks along with `i`, whose step is `size` times that of `i`.
    Inst* pointer(const Inst* i, u32& shift) {
        for (Inst* p : h_->phis()) {
            i64 by;
            if (p == i || !steps(p, by) || by % by_ || by / by_ <= 0 || by / by_ > 4096 || !std::has_single_bit(u64(by / by_))) continue;
            shift = u32(std::countr_zero(u64(by / by_)));
            auto always = [&](const Block* b) { return std::ranges::all_of(ends_, [&](const End& e) { return dominates(b, e.test->block); }); };
            auto access = [&](const Inst* a) {
                return std::ranges::any_of(uses_->of(a), [&](const Inst* u) {
                    return (u->op == Op::Load || u->op == Op::Store) && u->ops[0] == a && inside(u) && always(u->block);
                });
            };
            if (access(p) || std::ranges::any_of(uses_->of(p), [&](const Inst* u) { return u->op == Op::Add && u->ops[1]->is_const() && access(u); }))
                return p;
        }
        return nullptr;
    }
    // p where i is v, for what comes after `b`.
    Inst* along(const Inst* p, const Inst* i, const Inst* v, const Block* b) const {
        if (v == i) return const_cast<Inst*>(p);
        for (usize k = 0; k < i->ops.size(); ++k)
            if (k != entry_ && i->ops[k] == v && dominates(p->ops[k]->block, b)) return p->ops[k];
        return nullptr;
    }
    // base, where p is base + (i << shift).
    static Inst* base_of(const Inst* p, const Inst* i, u32 shift) {
        if (p->op != Op::Add) return nullptr;
        for (usize k = 0; k < 2; ++k) {
            const Inst* x = p->ops[k];
            if (shift ? x->op == Op::Shl && x->ops[0] == i && x->ops[1]->is_const(shift) : x == i) return p->ops[1 - k];
        }
        return nullptr;
    }
    // Whether a branch on the way to the loop says that n is `more` than `start`.
    bool enters(Op more, const Inst* n, const Inst* start) const {
        for (const Block *at = pre_, *up = at->idom; up && up != at && at->preds.size() == 1 && at->preds[0] == up; at = up, up = up->idom) {
            const Inst* t = up->terminator();
            if (t->op != Op::CondBr || up->succs[0] == up->succs[1] || !is_int_compare(t->ops[0]->op)) continue;
            const Inst *c = t->ops[0], *x = c->ops[0], *y = c->ops[1];
            Op op = up->succs[0] == at ? c->op : inverted_compare(c->op);
            if (y == n) op = mirrored_compare(op), std::swap(x, y);
            if (x != n) continue;
            if (op == more && (y == start || (y->is_const() && start->is_const(y->imm)))) return true;
            if (op == Op::Ne && more == Op::Ugt && y->is_const(0) && start->is_const(0)) return true;
        }
        return false;
    }
    bool drop(Inst* i) {
        u32 shift = 0;
        if (!ends(i, [](const Inst*) { return false; })) return false;
        Inst* p = pointer(i, shift);
        if (!p) return false;
        for (const End& e : ends_)
            if (!along(p, i, e.v, e.test->block)) return false;
        for (auto [u, k] : after_)
            if (!along(p, i, u->ops[k], exit_)) return false;
        Inst *start = i->ops[entry_], *from = p->ops[entry_];
        IRBuilder b = IRBuilder(f_).before_terminator(pre_);
        auto plus = [&](IRBuilder& at, Inst* x, i64 k) {
            if (x->is_const()) return at.constant(Ty::I64, i64(u64(x->imm) + u64(k)));
            return k ? at.make(Op::Add, Ty::I64, {x, at.constant(Ty::I64, k)}) : x;
        };
        for (const End& e : ends_) {
            Inst* bound = e.bound;
            Op op = e.op;
            if (e.meets) {
                const Op more = op == Op::Slt || op == Op::Sge ? Op::Sgt : Op::Ugt;
                if (!enters(more, bound, start)) {
                    Inst* first = e.v == i ? start : plus(b, start, 1);
                    bound = b.select(b.cmp(more, bound, first), bound, first);
                }
                op = op == Op::Slt || op == Op::Ult ? Op::Ne : Op::Eq;
            }
            auto far = [&](Inst* base, Inst* n) {
                if (n->is_const()) return plus(b, base, i64(u64(n->imm) << shift));
                return b.make(Op::Add, Ty::I64, {base, shift ? b.make(Op::Shl, Ty::I64, {n, b.constant(Ty::I64, shift)}) : n});
            };
            Inst* end;
            if (Inst* base = start->is_const() ? nullptr : base_of(from, start, shift)) end = far(base, bound);
            else end = far(from, start->is_const() ? plus(b, bound, i64(0 - u64(start->imm))) : b.make(Op::Sub, Ty::I64, {bound, start}));
            Inst* t = e.test->block->terminator();
            set_operand(t, 0, IRBuilder(f_).before_terminator(t->block).cmp(op, along(p, i, e.v, t->block), end));
        }
        Vec<Pair<Inst*, Inst*>> counted; // what the counter was, and what it is now
        for (auto [u, k] : after_) {
            Inst* v = u->ops[k];
            auto c = std::ranges::find(counted, v, &Pair<Inst*, Inst*>::first);
            if (c == counted.end()) {
                IRBuilder a = IRBuilder(f_).after_phis(exit_);
                Inst* n = a.make(Op::Sub, Ty::I64, {along(p, i, v, exit_), from});
                if (shift) n = a.make(Op::Shr, Ty::I64, {n, a.constant(Ty::I64, shift)});
                counted.push_back({v, start->is_const() ? plus(a, n, start->imm) : a.make(Op::Add, Ty::I64, {n, start})}), c = counted.end() - 1;
            }
            set_operand(u, k, c->second);
        }
        for (Inst* n : i->ops)
            if (n != start) n->dead = true;
        for (const End& e : ends_) e.test->dead = true;
        i->dead = true;
        for (Block* x : body_) x->erase_if([](const Inst* v) { return v->dead; });
        return true;
    }
};

}
