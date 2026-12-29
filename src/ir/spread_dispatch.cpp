// MIT License, see LICENSE

#include "ir/builder.h"
#include "ir/cfg.h"
#include "ir/passes.h"
#include "ir/util.h"

// for (;;) switch (*pc++) { ... }, the loop of an interpreter: the block that reads the next instruction and jumps goes to the
// end of every case. That saves the way back, and each jump has a past of its own to be guessed by.
namespace Ftl::IR {
namespace {

struct DispatchSpreader {
    static constexpr usize max_insts = 8, min_ways = 4, max_ways = 64;
    Function& f;
    Vec<Block*> ways;         // the blocks that led to the dispatch and have a copy at their end now
    Vec<Vec<Inst*>> copies;   // of each instruction in it, by the number of the way
    Vec<u32> way_of;          // by block, 1 more than the number
    Vec<Vec<Inst*>> starts;   // of each instruction, by block: its value where the block begins
    Vec<Pair<Inst*, usize>> open; // phis without operands, and the instruction they are for
    Block* gone = nullptr;    // the dispatch

    bool wanted(const Block* b) const {
        const Inst* t = b->terminator();
        if (!t || t->op != Op::Switch || b->cold || b == f.blocks[0]) return false;
        if (b->preds.size() < min_ways || b->preds.size() > max_ways || b->insts.size() - b->count_leading(Op::Phi) > max_insts) return false;
        if (any_of(b->insts, [&](const Inst* i) { return i != t && (has_side_effects(i->op) || i->op == Op::Alloca); })) return false;
        usize back = 0;
        for (const Block* p : b->preds) {
            if (p == b || p->succs.size() != 1) return false;
            back += contains(b->succs, p) || (p->preds.size() == 1 && contains(b->succs, p->preds[0]));
        }
        return back >= min_ways;
    }
    void copy_to_ways(Block* b) {
        gone = b;
        ways.assign(b->preds.begin(), b->preds.end());
        copies.assign(b->insts.size(), {});
        way_of.assign(f.blocks.size(), 0);
        const usize phis = b->count_leading(Op::Phi);
        for (usize w = 0; w < ways.size(); ++w) {
            Block* p = ways[w];
            auto mapped = [&](Inst* v) {
                if (v->block != b) return v;
                return copies[b->index_of(v)][w];
            };
            p->take_last();
            for (usize k = 0; k < b->insts.size(); ++k) {
                Inst* i = b->insts[k];
                if (k < phis) {
                    copies[k].push_back(i->ops[w]);
                    continue;
                }
                Inst* c = clone_inst(f, i);
                c->ops = i->ops;
                for (Inst*& o : c->ops) o = mapped(o);
                p->append(c);
                copies[k].push_back(c);
            }
            p->succs = b->succs;
            for (Block* s : b->succs) {
                const usize at = pred_index(s, b);
                s->preds.push_back(p);
                for (Inst* phi : s->phis()) add_operand(phi, mapped(phi->ops[at]));
            }
            way_of[p->id] = u32(w) + 1;
        }
        for (Block* s : b->succs) remove_pred(s, b);
        b->succs.clear(), b->preds.clear();
    }
    // What instruction k of the dispatch had given when `b` begins, or at the end of the way w.
    Inst* at_start(Block* b, usize k) {
        for (;; b = b->preds[0]) {
            if (Inst* v = starts[k][b->id]) return v;
            if (b->preds.size() != 1) break;
            if (const u32 w = way_of[b->preds[0]->id]) return at_end(w - 1, k);
        }
        Inst* phi = f.new_inst(Op::Phi, gone->insts[k]->ty);
        b->insert_at(0, phi);
        open.push_back({phi, k});
        return starts[k][b->id] = phi;
    }
    Inst* at_end(usize w, usize k) {
        Inst* v = copies[k][w];
        return v->block == gone ? at_start(ways[w], gone->index_of(v)) : v;
    }
    void replace_uses() {
        starts.assign(gone->insts.size(), Vec<Inst*>(f.blocks.size(), nullptr));
        for (Block* b : f.blocks)
            for (usize n = b == gone ? b->insts.size() : 0; n < b->insts.size(); ++n) {
                Inst* u = b->insts[n];
                for (usize j = 0; j < u->ops.size(); ++j)
                    if (const Inst* v = u->ops[j]; v->block == gone && !v->is_const())
                        set_operand(u, j, at_start(u->op == Op::Phi ? b->preds[j] : b, gone->index_of(v)));
            }
        while (!open.empty()) {
            const auto [phi, k] = take_back(open);
            for (Block* p : Vec<Block*>(phi->block->preds.begin(), phi->block->preds.end()))
                add_operand(phi, way_of[p->id] ? at_end(way_of[p->id] - 1, k) : at_start(p, k));
        }
    }
};

}

bool spread_dispatch(Function& f) {
    DispatchSpreader s{f};
    bool changed = false;
    for (usize n = 0; n < f.blocks.size(); ++n) {
        Block* b = f.blocks[n];
        if (!s.wanted(b)) continue;
        s.copy_to_ways(b);
        s.replace_uses();
        changed = true;
    }
    if (changed) f.cfg_changed(), remove_unreachable(f);
    return changed;
}

}
