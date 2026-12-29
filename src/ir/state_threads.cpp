// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

#include "ir/builder.h"
#include "ir/cfg.h"
#include "ir/passes.h"
#include "ir/util.h"

namespace Ftl::IR {
namespace {

struct StateThreads {
    Function& f;

    static constexpr usize max_body = 8, max_growth = 200;

    static bool copyable(const Block* b) {
        usize n = 0;
        for (const Inst* i : b->insts) {
            if (i->op == Op::Phi || is_terminator(i->op) || i->is_const()) continue;
            if (has_side_effects(i->op) || i->op == Op::Alloca || (i->op != Op::Load && !is_pure(i->op)) || ++n > max_body)
                return false;
        }
        return true;
    }
    static bool slot_ty(Ty t) { return t == Ty::I32 || t == Ty::I64 || t == Ty::F32 || t == Ty::F64; }

    bool merges_only(const Block* p, const Block* b) const {
        if (p == f.blocks[0] || p->succs.size() != 1 || p->succs[0] != b || p->preds.size() < 2) return false;
        if (p->count_leading(Op::Phi) + 1 != p->insts.size() || p->insts.back()->op != Op::Br) return false;
        for (const Block* q : p->preds)
            if (contains(b->preds, q) || std::ranges::count(q->succs, p) != 1) return false;
        usize at = pred_index(b, p);
        return !any_inst(f, [&](const Inst* u) {
            for (usize k = 0; k < u->ops.size(); ++k)
                if (u->ops[k]->block == p && !(u->op == Op::Phi && u->block == b && k == at)) return true;
            return false;
        });
    }
    static void forward(Block* p, Block* b) {
        usize at = pred_index(b, p);
        for (usize k = 0; k < p->preds.size(); ++k) {
            Block* q = p->preds[k];
            for (Inst* i : b->phis()) {
                Inst* v = i->ops[at];
                add_operand(i, v->op == Op::Phi && v->block == p ? v->ops[k] : v);
            }
            b->preds.push_back(q);
            q->succs.replace(p, b);
        }
        remove_pred(b, p);
        p->preds.clear(), p->succs.clear();
    }

    // A short block in which several states meet, do the same and go to b. Each could have its own copy.
    bool can_copy(const Block* p, const Block* b) const {
        if (!target_threads_long_paths || p == f.blocks[0] || p->succs.size() != 1 || p->succs[0] != b || p->preds.size() < 2 || p->preds.size() > 6) return false;
        for (const Block* q : p->preds)
            if (std::ranges::count(q->succs, p) != 1) return false;
        for (const Inst* i : p->insts)
            if (i->op != Op::Phi && i->op != Op::Br && i->op != Op::Load && i->op != Op::Store && !is_pure(i->op)) return false;
        const usize at = pred_index(b, p);
        return p->insts.size() - p->count_leading(Op::Phi) <= 7 && !any_inst(f, [&](const Inst* u) {
            for (usize k = 0; k < u->ops.size(); ++k)
                if (u->ops[k]->block == p && u->block != p && !(u->op == Op::Phi && u->block == b && k == at)) return true;
            return false;
        });
    }
    void copy_into_preds(Block* p, Block* b) {
        const usize at = pred_index(b, p);
        for (usize k = 0; k < p->preds.size(); ++k) {
            Block *q = p->preds[k], *n = f.new_block();
            n->loop_depth = p->loop_depth, n->in_handler = p->in_handler, n->count = min(q->count, p->count);
            ValueMap vm;
            for (Inst* i : p->phis()) vm.set(i, i->ops[k]);
            copy_insts(p, n, vm);
            IRBuilder(f, n).make(Op::Br, Ty::None);
            for (Inst* i : b->phis()) add_operand(i, vm.get(i->ops[at]));
            n->preds = {q}, n->succs = {b};
            b->preds.push_back(n);
            q->succs.replace(p, n);
        }
        remove_pred(b, p);
        p->preds.clear(), p->succs.clear();
    }
    void copy_insts(const Block* from, Block* to, ValueMap& vm) {
        for (Inst* i : from->insts) {
            if (i->op == Op::Phi || is_terminator(i->op)) continue;
            if (i->is_const()) {
                vm.set(i, IRBuilder(f, to).constant(i->ty, i->imm));
                continue;
            }
            Inst* c = clone_inst(f, i);
            for (Inst* o : i->ops) c->ops.push_back(vm.get(o));
            IRBuilder(f, to).put(c);
            vm.set(i, c);
        }
    }

    struct Edge {
        Block* from;
        Block* arm;
        bool enters; // into the loop, not from one turn to the next
    };

    // Puts the blocks that lead from `from` to `to` in front of the path. Each has only the one before it, and tests at most
    // whether to go on.
    static bool walk_up(Block* to, const Block* from, Vec<Block*>& path) {
        for (Block* b = to;; b = b->preds[0]) {
            if (!copyable(b) || path.size() == 6) return false;
            if (!path.empty()) {
                const Op op = b->terminator()->op;
                if ((op != Op::Br && op != Op::CondBr) || std::ranges::count(b->succs, path.front()) != 1) return false;
            }
            path.insert(path.begin(), b);
            if (b == from) return true;
            if (!target_threads_long_paths || b->preds.size() != 1) return false;
        }
    }

    const SwitchCase* only_case(const Inst* sw, const Block* arm) const {
        const SwitchCase* only = nullptr;
        for (auto [c, end] = switch_cases(f, sw); c != end; ++c) {
            if (sw->block->succs[c->succ] != arm) continue;
            if (only || c->lo != c->hi) return nullptr;
            only = c;
        }
        return only && sw->block->succs[0] != arm ? only : nullptr;
    }

    bool run(Block* sb) {
        const Inst* sw = sb->terminator();
        if (!sw || sw->op != Op::Switch || sb == f.blocks[0] || sb->cold) return false;
        Inst* st = sw->ops[0];
        if (st->op != Op::Phi) return false;
        // The path that each turn takes: from the block where the arms meet over the loop's start h to the switch.
        Vec<Block*> path;
        Block* h = st->block;
        if (h == f.blocks[0] || !walk_up(sb, h, path)) return false;
        Block* last = nullptr;
        usize back = 0;
        for (usize k = 0; k < h->preds.size(); ++k)
            if (Block* p = h->preds[k]; dominates(h, p)) {
                if (last) return false;
                last = p, back = k;
            }
        if (!last || contains(path, last)) return false;
        Inst* next = st->ops[back];
        Block* latch = next->block;
        if (next->op != Op::Phi || latch == h || !walk_up(last, latch, path)) return false;
        if (latch->preds.size() < 2 || latch->preds.size() > 64) return false;

        auto arm_of = [&](Block* p, const Inst* v) -> Block* {
            if ((p != latch && contains(path, p)) || std::ranges::count(p->succs, latch) > 1) return nullptr;
            Block* arm = nullptr;
            if (v->is_const()) arm = sb->succs[switch_succ(f, sw, v->imm)];
            else if (v == st)
                for (Block* s : sb->succs)
                    if (s != latch && s->preds.size() == 1 && dominates(s, p)) arm = s;
            return arm && !contains(path, arm) && std::ranges::count(sb->succs, arm) == 1 ? arm : nullptr;
        };
        usize known = 0, all = 0;
        auto count = [&](auto&& self, Block* b, const Inst* n, int depth) -> void {
            for (usize k = 0; k < b->preds.size(); ++k) {
                Block* p = b->preds[k];
                const Inst* v = n->ops[k];
                if (depth < 8 && v->op == Op::Phi && v->block == p && (merges_only(p, b) || can_copy(p, b))) self(self, p, v, depth + 1);
                else ++all, known += arm_of(p, v) != nullptr;
            }
        };
        count(count, latch, next, 0);
        usize body = 0;
        for (const Block* b : path) body += b->insts.size() - b->count_leading(Op::Phi);
        if (known < 2 || known * 2 < all || all > 64 || known * body > max_growth) return false;

        for (const Block* b : path)
            for (const Inst* i : b->insts)
                if (!is_terminator(i->op) && !i->is_const() && !slot_ty(i->ty)) return false;
        for (bool again = true; again;) {
            again = false;
            for (Block* p : latch->preds)
                if (Inst* v = next->ops[pred_index(latch, p)]; v->block == p && v->op == Op::Phi && (merges_only(p, latch) || can_copy(p, latch))) {
                    merges_only(p, latch) ? forward(p, latch) : copy_into_preds(p, latch);
                    again = true;
                    break;
                }
        }
        Vec<Edge> edges;
        for (usize k = 0; k < latch->preds.size(); ++k)
            if (Block* arm = arm_of(latch->preds[k], next->ops[k])) {
                edges.push_back({latch->preds[k], arm, false});
                // The arm of a single state: where that has not changed it is known.
                if (const SwitchCase* c = target_threads_long_paths && next->ops[k] == st ? only_case(sw, arm) : nullptr)
                    set_operand(next, k, IRBuilder(f).before_terminator(latch->preds[k]).constant(st->ty, i64(c->lo)));
            }
        if (target_threads_long_paths)
            for (usize k = 0; k < h->preds.size(); ++k)
                if (Block* arm = k != back && st->ops[k]->is_const() ? arm_of(h->preds[k], st->ops[k]) : nullptr; arm && std::ranges::count(h->preds[k]->succs, h) == 1)
                    edges.push_back({h->preds[k], arm, true});

        // The latch's own edge comes last: the other copies leave to the latch as it is.
        std::ranges::stable_partition(edges, [&](const Edge& e) { return e.from != latch; });
        Vec<Block*> in_order = path;
        std::ranges::rotate(in_order, std::ranges::find(in_order, h));
        Vec<Inst*> defs, slots;
        for (Block* b : in_order)
            for (Inst* i : b->insts) {
                if (is_terminator(i->op) || i->is_const()) continue;
                bool outside = any_inst(f, [&](const Inst* u) {
                    if (u->op != Op::Phi) return u->block != b && contains(u->ops, i);
                    for (usize k = 0; k < u->ops.size(); ++k)
                        if (u->ops[k] == i && u->block->preds[k] != b) return true;
                    return false;
                });
                if (!outside) continue;
                defs.push_back(i);
            }
        IRBuilder top = IRBuilder(f).at_index(f.blocks[0], f.blocks[0]->count_leading(Op::Alloca));
        for (Inst* d : defs) {
            Inst* a = top.make(Op::Alloca, ptr_ty);
            set_imm(a, 8), a->set_align(8);
            slots.push_back(a);
        }
        auto slot = [&](const Inst* v) -> Inst* {
            auto it = std::find(defs.begin(), defs.end(), v);
            return it == defs.end() ? nullptr : slots[usize(it - defs.begin())];
        };
        for (Block* b : Vec<Block*>(f.blocks.begin(), f.blocks.end()))
            for (usize k = 0; k < b->insts.size(); ++k) {
                Inst* u = b->insts[k];
                for (usize o = 0; o < u->ops.size(); ++o) {
                    Inst* d = u->ops[o];
                    Inst* a = slot(d);
                    if (!a) continue;
                    Block* at = u->op == Op::Phi ? b->preds[o] : b;
                    if (at == d->block) continue;
                    IRBuilder ib = u->op == Op::Phi ? IRBuilder(f).before_terminator(at) : IRBuilder(f).at(b, k);
                    set_operand(u, o, ib.load(d->ty, d->ty, a));
                }
            }
        for (usize k = 0; k < defs.size(); ++k) {
            Block* b = defs[k]->block;
            usize at = max(b->index_of(defs[k]) + 1, b->count_leading(Op::Phi));
            IRBuilder(f).at_index(b, at).store(defs[k]->ty, slots[k], defs[k]);
        }

        for (const Edge& e : edges) {
            const usize start = e.enters ? usize(std::ranges::find(path, h) - path.begin()) : 0;
            Vec<Block*> copies(start, nullptr);
            for (usize k = start; k < path.size(); ++k) {
                Block* n = k > start && path[k - 1]->terminator()->op == Op::Br ? copies.back() : f.new_block();
                copies.push_back(n);
                n->loop_depth = h->loop_depth, n->in_handler = h->in_handler, n->count = min(e.from->count, h->count);
            }
            ValueMap vm;
            const usize in = pred_index(path[start], e.from);
            auto copy = [&](Block* from, Block* to, usize pred) {
                Vec<Inst*> vals;
                for (Inst* p : from->phis()) vals.push_back(vm.get(p->ops[pred]));
                usize n = 0;
                for (Inst* p : from->phis()) vm.set(p, vals[n++]);
                copy_insts(from, to, vm);
            };
            for (usize k = start; k < path.size(); ++k) {
                Block *b = path[k], *n = copies[k];
                copy(b, n, k == start ? in : back);
                const Inst* t = b->terminator();
                Block* out = e.arm; // where this copy leaves the path
                if (b == sb) {
                    IRBuilder(f, n).make(Op::Br, Ty::None);
                    n->succs = {out};
                } else {
                    if (t->op == Op::Br) continue;
                    const bool first = b->succs[0] == path[k + 1];
                    out = b->succs[first ? 1 : 0];
                    IRBuilder(f, n).make(Op::CondBr, Ty::None, {vm.get(t->ops[0])});
                    n->succs = {first ? copies[k + 1] : out, first ? out : copies[k + 1]};
                    copies[k + 1]->preds.push_back(n);
                }
                usize from = pred_index(out, b);
                out->preds.push_back(n);
                for (Inst* p : out->phis()) add_operand(p, vm.get(p->ops[from]));
            }
            remove_pred(path[start], e.from);
            e.from->succs.replace(path[start], copies[start]);
            copies[start]->preds.push_back(e.from);
        }
        f.cfg_changed();
        remove_unreachable(f);
        promote_allocas(f, &slots);
        return true;
    }
};
}

bool thread_state_machines(Function& f) {
    if (f.switches.empty() || std::ranges::none_of(f.blocks, [](const Block* b) {
            const Inst* t = b->terminator();
            return t && t->op == Op::Switch && t->ops[0]->op == Op::Phi && (target_threads_long_paths || t->ops[0]->block == b);
        }))
        return false;
    bool changed = false;
    for (int round = 0; round < 8; ++round) {
        compute_rpo(f);
        compute_dominators(f);
        compute_loop_depth(f);
        bool any = false;
        for (usize k = 0; k < f.blocks.size() && !any; ++k) any = StateThreads{f}.run(f.blocks[k]);
        if (!any) break;
        changed = true;
    }
    return changed;
}

}
