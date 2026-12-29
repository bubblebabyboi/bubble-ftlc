// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

#pragma once
#include "ir/builder.h"
#include "ir/cfg.h"
#include "ir/passes.h"
#include "ir/util.h"

namespace Ftl::Backend {
using namespace IR;

// Parts of one value that are put together again. (x & 255) | (x >> 16 & 255) << 16 is x & 0xFF00FF, and two loads side by
// side are one of twice the size when the address is known to be aligned for that. So are two stores.
class Parts {
public:
    using MaybeSet = u64 (*)(const Inst*);
    Parts(Function& f, const Module& m, MaybeSet maybe_set) : f_(f), m_(m), maybe_set_(maybe_set) {}

    bool run() {
        uses_.build(f_);
        for (Block* b : f_.blocks) {
            for (usize k = 0; k < b->insts.size(); ++k) {
                Inst* i = b->insts[k];
                if (i->dead || !is_word(i->ty)) continue;
                const usize before = b->insts.size();
                if (i->op == Op::Or || i->op == Op::Xor) share_mask(i);
                if (i->op == Op::Or) join(i);
                k += b->insts.size() - before;
            }
            join_stores(b);
        }
        if (changed_) drop_dead(f_); // the allocator would count a dead store as a reader
        return changed_;
    }

private:
    struct Part { // (from << by, or >> -by) & mask, which has no bits that are zero anyway
        Inst* from;
        i32 by;
        u64 mask;
    };
    using List = SmallVec<Part, 8>;
    Function& f_;
    const Module& m_;
    MaybeSet maybe_set_;
    UseLists uses_;
    bool changed_ = false;

    static bool is_word(Ty t) { return t == Ty::I32 || t == Ty::I64; }
    static u64 all(Ty t) { return t == Ty::I32 ? 0xFFFFFFFFu : ~u64{0}; }
    static u64 value(const Inst* c) { return u64(c->imm) & all(c->ty); }
    static u64 bytes(u32 n) { return ~u64{0} >> (64 - 8 * n); }
    static u64 moved(u64 v, i32 by) { return by >= 0 ? v << by : v >> -by; }
    bool known(const Inst* v) const { return usize(v->id) + 1 < uses_.start.size(); } // not made here
    bool used_once(const Inst* v) const { return !known(v) || uses_.start[v->id + 1] - uses_.start[v->id] == 1; }

    Part part_of(Inst* v, int depth = 0) const {
        const Inst* c = v->ops.size() == 2 && v->ops[1]->is_const() ? v->ops[1] : nullptr;
        const Part whole{v, 0, is_word(v->ty) ? maybe_set_(v) : 0};
        auto inner = [&](u64 mask, i32 by = 0) {
            Part x = part_of(v->ops[0], depth + 1);
            x.by += by, x.mask = moved(x.mask, by) & mask;
            return x.mask && x.by > -64 && x.by < 64 ? x : whole;
        };
        const bool shifts = c && c->imm >= 0 && c->imm < (v->ty == Ty::I32 ? 32 : 64);
        if (depth < 6 && is_word(v->ty) && !v->ops.empty() && is_word(v->ops[0]->ty)) switch (v->op) {
                case Op::And: if (c) return inner(value(c)); break;
                case Op::ZExt8: return inner(0xFF);
                case Op::ZExt16: return inner(0xFFFF);
                case Op::ZExt:
                case Op::Trunc: return inner(0xFFFFFFFFu);
                case Op::Shl: if (shifts) return inner(all(v->ty), i32(c->imm)); break;
                case Op::Shr: if (shifts) return inner(all(v->ty), -i32(c->imm)); break;
                default: break;
            }
        return whole;
    }
    Inst* make(const Part& x, Ty ty, IRBuilder& at) {
        Inst* v = x.from;
        u64 bits = maybe_set_(v);
        if (v->ty == Ty::I32 && ty == Ty::I64) v = at.make(Op::ZExt, ty, {v});
        if (v->ty == Ty::I64 && ty == Ty::I32 && x.by >= 0) v = at.make(Op::Trunc, ty, {v}), bits &= all(ty);
        if (x.by) v = at.make(x.by > 0 ? Op::Shl : Op::Shr, v->ty, {v, at.constant(v->ty, x.by > 0 ? x.by : -x.by)});
        bits = moved(bits, x.by) & all(v->ty);
        if (v->ty != ty) v = at.make(Op::Trunc, ty, {v}), bits &= all(ty);
        return bits & ~x.mask ? at.make(Op::And, ty, {v, at.constant(ty, ty == Ty::I32 ? i64(i32(x.mask)) : i64(x.mask))}) : v;
    }

    // (x & c) ^ (y & c) is (x ^ y) & c.
    void share_mask(Inst* i) {
        Inst *x = i->ops[0], *y = i->ops[1];
        if (x == y || x->op != Op::And || y->op != Op::And || !x->ops[1]->is_const() || !y->ops[1]->is_const()) return;
        if (value(x->ops[1]) != value(y->ops[1]) || !used_once(x) || !used_once(y)) return;
        Inst* both = IRBuilder(f_).before(i).make(i->op, i->ty, {x->ops[0], y->ops[0]});
        i->set_op(Op::And), set_operands(i, {both, x->ops[1]}), changed_ = true;
    }

    void join(Inst* i) {
        auto inside = [&](const Inst* v) { return v->op == Op::Or && v->ty == i->ty && known(v) && used_once(v); };
        if (const Inst* reader = inside(i) ? *uses_.of(i).begin() : i; reader != i && reader->op == Op::Or && reader->ty == i->ty) return; // looks at all of them
        SmallVec<Inst*, 8> open;
        List parts;
        usize had = 0;
        open.push_back(i);
        while (!open.empty()) {
            Inst* v = open.back();
            open.pop_back();
            if (v == i || inside(v)) {
                open.push_back(v->ops[1]), open.push_back(v->ops[0]);
                continue;
            }
            if (++had > 8) return;
            const Part x = part_of(v);
            auto same = std::ranges::find_if(parts, [&](const Part& y) { return y.from == x.from && y.by == x.by; });
            if (same != parts.end() && !x.from->is_const()) same->mask |= x.mask;
            else parts.push_back(x);
        }
        while (join_loads(parts, i->block)) {}
        if (parts.size() == had) return;
        IRBuilder at = IRBuilder(f_).before(i);
        Inst *sum = nullptr, *last = nullptr;
        for (const Part& x : parts) {
            if (last) sum = sum ? at.make(Op::Or, i->ty, {sum, last}) : last;
            last = make(x, i->ty, at);
        }
        set_operands(i, {sum ? sum : last, sum ? last : at.constant(i->ty, 0)}), changed_ = true;
    }

    // Whether `high` is what follows `low` in memory, and both may be one access.
    bool side_by_side(const Inst* low, const Inst* high) const {
        const u32 size = ty_size(low->mem);
        if (low->mem != high->mem || size == 8) return false;
        const AddrTerms p(low->ops[0], 3), q(high->ops[0], 3);
        return q.same_terms(p) && q.off == p.off + size && max(known_align(low->ops[0], &m_), low->align()) >= 2 * size;
    }
    static Ty twice(Ty mem) { return mem == Ty::I8 ? Ty::I16 : mem == Ty::I16 ? Ty::I32 : Ty::I64; }

    bool join_loads(List& parts, Block* b) {
        for (Part& x : parts)
            for (Part& y : parts) {
                Inst *low = x.from, *high = y.from;
                if (low->op != Op::Load || high->op != Op::Load || low == high || low->block != b || high->block != b) continue;
                if (!is_int_ty(low->mem) || !used_once(low) || !used_once(high) || !side_by_side(low, high)) continue;
                const u32 size = ty_size(low->mem);
                if (y.by != x.by + i32(8 * size) || x.mask & ~moved(bytes(size), x.by) || y.mask & ~moved(bytes(size), y.by)) continue;
                const auto [first, last] = std::minmax(b->index_of(low), b->index_of(high));
                if (std::any_of(b->insts.begin() + first, b->insts.begin() + last, [](const Inst* i) { return has_side_effects(i->op); })) continue;
                Inst* w = IRBuilder(f_).at_index(b, last).load(size == 4 ? Ty::I64 : Ty::I32, twice(low->mem), low->ops[0]);
                w->set_align(2 * size);
                x = {w, x.by, x.mask | y.mask};
                parts.erase(&y);
                return true;
            }
        return false;
    }

    // Stores of parts of one value, with nothing but such stores to other bytes of the same object between them.
    void join_stores(Block* b) {
        SmallVec<Inst*, 8> open;
        for (usize k = 0; k < b->insts.size(); ++k) {
            Inst* s = b->insts[k];
            if (s->dead || (s->op != Op::Store && s->op != Op::Load && !has_side_effects(s->op))) continue;
            if (s->op != Op::Store || !is_int_ty(s->mem) || open.size() == 8) {
                open.clear();
                if (s->op != Op::Store || !is_int_ty(s->mem)) continue;
            }
            const AddrTerms p(s->ops[0], 3);
            const i64 end = p.off + i64(ty_size(s->mem));
            if (std::ranges::any_of(open, [&](const Inst* o) {
                    const AddrTerms q(o->ops[0], 3);
                    return !q.same_terms(p) || (q.off < end && p.off < q.off + i64(ty_size(o->mem)));
                }))
                open.clear();
            while (Inst* o = neighbour(open, s)) {
                const bool below = AddrTerms(o->ops[0], 3).off < AddrTerms(s->ops[0], 3).off;
                Inst* low = below ? o : s;
                Part x = part_of(low->ops[1]);
                const Ty mem = twice(s->mem), ty = mem == Ty::I64 ? Ty::I64 : Ty::I32;
                x.mask = all(ty); // the store drops the rest
                IRBuilder at = IRBuilder(f_).before(s);
                const usize before = b->insts.size();
                Inst* v = make(x, ty, at);
                k += b->insts.size() - before;
                set_operands(s, {low->ops[0], v}), s->mem = mem, s->tbaa = 0, s->set_align(ty_size(mem));
                kill(o), open.erase(std::ranges::find(open, o)), changed_ = true;
            }
            open.push_back(s);
        }
    }
    Inst* neighbour(const SmallVec<Inst*, 8>& open, const Inst* s) const {
        for (Inst* o : open)
            for (const auto& [low, high] : {std::pair<const Inst*, const Inst*>{o, s}, {s, o}}) {
                const u32 size = ty_size(low->mem);
                if (!is_word(low->ops[1]->ty) || !is_word(high->ops[1]->ty) || !side_by_side(low, high)) continue;
                const Part x = part_of(low->ops[1]), y = part_of(high->ops[1]);
                if (x.from != y.from || x.from->is_const() || y.by != x.by - i32(8 * size) || x.by > 0) continue;
                if (size == 4 && x.from->ty != Ty::I64) continue;
                const u64 bits = maybe_set_(x.from);
                const u64 lost = (moved(bits, x.by) & ~x.mask) | (moved(bits, y.by) & ~y.mask);
                if (!(lost & bytes(size))) return o;
            }
        return nullptr;
    }
};

}
