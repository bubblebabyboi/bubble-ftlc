// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

#pragma once
#include "backend/funcalloc.h"

namespace Ftl::Backend {

// What a processor without x64's addresses wants done to loops before registers are chosen: pointers that step instead of an
// address made from the index each time, and one register instead of two for a value and the same value one step on.
template <class Gen>
class LoopSteps : public FuncAlloc<Gen> {
    using Base = FuncAlloc<Gen>;

   protected:
    using Base::Base, Base::f_, Base::uses_, Base::find_loops, Base::block_freq, Base::dom;
    bool uses_fresh_ = false;
    void refresh_uses() {
        if (!uses_fresh_) uses_.build(f_), uses_fresh_ = true;
    }
    struct Linear {
        Inst* iv = nullptr;
        Inst* times = nullptr;
        i64 scale = 0, off = 0;
        Vec<Pair<Inst*, i64>> terms;
        bool ok = false;
        bool same_line(const Linear& o) const {
            return iv == o.iv && times == o.times && scale == o.scale && terms == o.terms;
        }
        void add_term(Inst* v, i64 k) {
            auto it = std::ranges::lower_bound(terms, v->id, {}, [](const auto& t) { return t.first->id; });
            if (it != terms.end() && it->first == v) it->second = i64(u64(it->second) + u64(k));
            else it = terms.insert(it, {v, k});
            if (!it->second) terms.erase(it);
        }
        void add(const Linear& o, i64 k) {
            if (o.iv) {
                if (iv && (iv != o.iv || times != o.times)) return void(ok = false);
                iv = o.iv, times = o.times, scale = i64(u64(scale) + u64(o.scale) * u64(k));
                if (!scale) iv = times = nullptr;
            }
            off = i64(u64(off) + u64(o.off) * u64(k));
            for (auto [v, m] : o.terms) add_term(v, i64(u64(m) * u64(k)));
            ok = ok && terms.size() <= 4;
        }
    };
    void walk_pointers() {
        if (none_of(f_.blocks, [](const Block* b) { return b->loop_depth > 0; })) return;
        Vec<Block*> headers;
        Vec<Vec<Block*>> bodies;
        find_loops(headers, bodies);
        bool any = false;
        Vec<u8> in(f_.blocks.size(), 0);
        for (usize k = 0; k < headers.size(); ++k) {
            refresh_uses();
            for (Block* x : bodies[k]) in[x->id] = 1;
            if (std::ranges::all_of(bodies[k], [&](const Block* x) { return x->loop_depth == headers[k]->loop_depth; })
                && walk_loop_pointers(headers[k], bodies[k], in)) {
                eliminate_dead_code(f_);
                uses_fresh_ = false;
                any = true;
            }
            for (Block* x : bodies[k]) in[x->id] = 0;
        }
        if (any) f_.cross_valid = false;
    }
    bool walk_loop_pointers(Block* h, const Vec<Block*>& body, const Vec<u8>& in) {
        if (h->preds.size() < 2 || h->preds.size() - 1 > Gen::most_latches || h->insts[0]->op != Op::Phi) return false;
        const usize entry = usize(std::ranges::find_if(h->preds, [&](const Block* b) { return !in[b->id]; }) - h->preds.begin());
        if (entry == h->preds.size() || std::ranges::count_if(h->preds, [&](const Block* b) { return !in[b->id]; }) != 1) return false;
        Block* pre = h->preds[entry];
        if (pre->succs.size() != 1) return false;
        f32 turns = 0;
        for (const Block* b : h->preds)
            if (b != pre) turns += block_freq(b);
        for (Block* b : body)
            if (any_of(b->insts, [](const Inst* i) { return i->op == Op::Call || i->op == Op::Syscall; })) return false;
        auto inside = [&](const Inst* v) { return v->block && in[v->block->id]; };
        UnorderedMap<Inst*, Linear> known;
        struct Step {
            Inst* phi;
            Inst* next; // on the first way back
            i64 by;
            Inst* by_value;
        };
        auto each_next = [&](const Inst* phi, auto&& ok) { // on every way back, each once
            for (usize k = 0; k < phi->ops.size(); ++k)
                if (k != entry && usize(std::ranges::find(phi->ops, phi->ops[k]) - phi->ops.begin()) == k && !ok(phi->ops[k])) return false;
            return true;
        };
        Vec<Step> ivs;
        for (Inst* phi : h->phis()) {
            Inst* n = phi->ops[entry ? 0 : 1];
            if (phi->ty != Ty::I64 || (n->op != Op::Add && n->op != Op::Sub) || n->ops[0] != phi || !inside(n)) continue;
            Inst* s = n->ops[1];
            if (!each_next(phi, [&](const Inst* m) { return m == n || (m->op == n->op && m->ops[0] == phi && s->op == Op::Const && m->ops[1]->is_const(s->imm)); }))
                continue;
            if (s->op == Op::Const) ivs.push_back({phi, n, n->op == Op::Add ? s->imm : i64(0 - u64(s->imm)), nullptr});
            else if (n->op == Op::Add && !inside(s)) ivs.push_back({phi, n, 1, s});
        }
        if (ivs.empty()) return false;
        auto linear = [&](auto&& self, Inst* v, int depth) -> Linear {
            if (auto it = known.find(v); it != known.end()) return it->second;
            Inst* key = v;
            Linear r;
            r.ok = true;
            auto of = [&](usize k) { return self(self, v->ops[k], depth + 1); };
            if (v->op == Op::Const) {
                r.off = v->imm;
            } else if (!inside(v)) {
                if (v->ty == Ty::I64 && v->op == Op::Add && v->ops[1]->op == Op::Const) r.off = v->ops[1]->imm, v = v->ops[0];
                r.add_term(v, 1);
            } else if (any_of(ivs, [&](const Step& s) { return s.phi == v; })) {
                r.iv = v, r.scale = 1;
            } else if (v->ty != Ty::I64 || depth > 8) {
                r.ok = false;
            } else if (v->op == Op::Add || v->op == Op::Sub) {
                r = of(0);
                Linear y = of(1);
                if (r.ok && y.ok) r.add(y, v->op == Op::Add ? 1 : -1);
                else r.ok = false;
            } else if ((v->op == Op::Shl || v->op == Op::Mul) && v->ops[1]->op == Op::Const) {
                Linear x = of(0);
                r.ok = x.ok;
                if (x.ok) r.add(x, v->op == Op::Mul ? v->ops[1]->imm : i64(u64{1} << (v->ops[1]->imm & 63)));
            } else if (v->op == Op::Mul) {
                usize varies = inside(v->ops[0]) ? 0 : 1;
                Linear x = of(varies);
                Inst* by = v->ops[1 - varies];
                if (inside(by) || !x.ok || !x.iv || x.times || !x.terms.empty()) r.ok = false;
                else r.iv = x.iv, r.scale = x.scale, r.times = by, r.add_term(by, x.off);
            } else {
                r.ok = false;
            }
            known[key] = r;
            return r;
        };
        struct Use {
            Inst* user;
            i64 off;
        };
        struct Line {
            Linear at;
            Vec<Use> uses;
        };
        Vec<Line> lines;
        for (Block* b : body)
            for (Inst* u : b->insts) {
                if (u->dead || (u->op != Op::Load && u->op != Op::Store) || !inside(u->ops[0]) || u->ops[0]->op == Op::Phi) continue;
                Linear a = linear(linear, u->ops[0], 0);
                if (!a.ok || !a.iv || (u->op == Op::Store && u->ops[1] == u->ops[0])) continue;
                Line* l = nullptr;
                for (Line& x : lines)
                    if (x.at.same_line(a) && std::abs(x.at.off - a.off) < Gen::line_reach) l = &x;
                if (!l) lines.push_back({a, {}}), l = &lines.back();
                l->uses.push_back({u, a.off});
            }
        auto folds = [&](const Inst* a) {
            if (a->op != Op::Add) return false;
            const Inst* y = a->ops[1];
            return std::ranges::all_of(uses_[a->id], [&](const Inst* u) {
                if (!Gen::mem_user(u, a)) return false;
                if (y->op == Op::Const) return Gen::reaches(y->imm, Gen::access_log2(u));
                if (!Gen::index_registers) return false;
                return y->op != Op::Shl || uses_[y->id].size() == 1 || (y->ops[1]->op == Op::Const && y->ops[1]->imm == Gen::access_log2(u));
            }) && (y->op != Op::Shl || y->ops[1]->op != Op::Const || !inside(y)
                   || std::ranges::all_of(uses_[a->id], [&](const Inst* u) { return y->ops[1]->imm == Gen::access_log2(u); }));
        };
        auto pays = [&] {
            if (lines.empty() || lines.size() > 6) return false;
            UnorderedMap<Inst*, i32> left;
            Vec<Inst*> gone;
            auto drop = [&](auto&& self, Inst* v) -> void {
                if (!inside(v) || v->op == Op::Load) return;
                auto [it, fresh] = left.insert({v, i32(uses_[v->id].size())});
                if (--it->second > 0 || v->op == Op::Phi) return;
                gone.push_back(v);
                for (Inst* o : v->ops) self(self, o);
            };
            for (const Line& l : lines)
                for (const Use& u : l.uses) drop(drop, u.user->ops[0]);
            f32 now = 0;
            for (const Inst* v : gone) {
                auto users = uses_[v->id];
                bool merges = !Gen::index_registers ? Gen::merges(v, users) : (v->op == Op::Shl || v->op == Op::Mul)
                    && ((users.size() == 1 && users[0]->op == Op::Add && (v->op == Op::Mul || v->ops[1]->op == Op::Const))
                        || (v->op == Op::Shl && std::ranges::all_of(users, [&](const Inst* u) { return folds(u); })));
                if (v->op == Op::Mul || (!merges && !folds(v))) now += block_freq(v->block);
            }
            f32 setup = 0;
            for (const Step& s : ivs) {
                auto it = left.find(s.phi);
                if (it == left.end()) continue;
                i32 nexts = 0;
                if (each_next(s.phi, [&](const Inst* n) { return ++nexts, std::ranges::all_of(uses_[n->id], [&](const Inst* u) { return u == s.phi; }); })
                    && it->second == nexts)
                    now += turns;
                else if (Gen::steps_to_end && !s.by_value && static_cast<Gen*>(this)->only_ends(h, s.phi, gone)
                         && std::ranges::any_of(lines, [&](const Line& l) {
                                return l.at.iv == s.phi && !l.at.times && l.at.scale > 0 && std::has_single_bit(u64(l.at.scale))
                                    && std::ranges::any_of(l.uses, [&](const Use& u) { return std::ranges::all_of(h->preds, [&](const Block* b) { return b == pre || dom(u.user->block, b); }); });
                            }))
                    now += turns, setup += 2;
            }
            f32 gain = now - f32(lines.size()) * turns;
            for (const Line& l : lines) setup += f32(1 + l.at.terms.size() + (l.at.times ? 2 : 0));
            return gain >= 0.9f * turns && gain >= 0.25f * setup * block_freq(pre);
        };
        if (!pays()) {
            erase_if(lines, [&](const Line& l) {
                return std::ranges::all_of(l.uses, [&](const Use& u) { return folds(u.user->ops[0]); });
            });
            if (!pays()) return false;
        }
        auto before = [&](Block* b, Op op, Inst* x, Inst* y) {
            Inst* i = f_.new_inst(op, Ty::I64);
            i->ops.push_back(x), i->ops.push_back(y);
            b->insert_before_terminator(i);
            return i;
        };
        auto constant = [&](i64 v) {
            Inst* c = f_.new_inst(Op::Const, Ty::I64);
            c->imm = v;
            pre->insert_before_terminator(c);
            return c;
        };
        auto times = [&](Inst* v, i64 k) {
            if (v->op == Op::Const) return constant(i64(u64(v->imm) * u64(k)));
            if (k == 1) return v;
            if (k > 0 && std::has_single_bit(u64(k))) return before(pre, Op::Shl, v, constant(std::countr_zero(u64(k))));
            return before(pre, Op::Mul, v, constant(k));
        };
        auto sum = [&](Inst* x, Inst* y) {
            if (!x || x->is_const(0)) return y;
            if (y->is_const(0)) return x;
            return before(pre, Op::Add, x, y);
        };
        for (Line& l : lines) {
            const Step& s = *find_if(ivs, [&](const Step& x) { return x.phi == l.at.iv; });
            i64 low = l.uses.back().off;
            for (const Use& u : l.uses)
                if (u.off - low >= Gen::line_reach || u.off - low <= -Gen::line_reach || body.size() > 2 || l.uses.back().user->op == Op::Store) low = min(low, u.off);
            Inst* start = nullptr;
            Inst* bias = nullptr;
            for (auto [v, k] : l.at.terms)
                if (k == 1 && !start) start = v;
                else bias = sum(bias, times(v, k));
            Inst* first = times(s.phi->ops[entry], l.at.scale);
            if (l.at.times && !first->is_const(0)) first = before(pre, Op::Mul, first, l.at.times);
            if (!bias || !first->is_const(0)) bias = sum(bias, first);
            start = sum(start, bias);
            if (low) start = before(pre, Op::Add, start, constant(low));
            i64 by = i64(u64(s.by) * u64(l.at.scale));
            Inst* step = s.by_value ? times(s.by_value, by) : l.at.times ? times(l.at.times, by) : constant(by);
            if (s.by_value && l.at.times) step = before(pre, Op::Mul, step, l.at.times);
            Inst* p = f_.new_inst(Op::Phi, Ty::I64);
            for (Block* bump : h->preds) {
                if (bump != pre)
                    while (bump->insts.size() == 1 && bump->preds.size() == 1 && bump != h) bump = bump->preds[0];
                p->ops.push_back(bump == pre ? start : before(bump, Op::Add, p, step));
            }
            h->insert_at(0, p);
            for (const Use& u : l.uses) {
                Inst* a = p;
                if (u.off != low) {
                    a = f_.new_inst(Op::Add, Ty::I64);
                    a->ops.push_back(p), a->ops.push_back(constant(u.off - low));
                    Vec<Inst*>& v = u.user->block->insts;
                    u.user->block->insert_at(usize(std::ranges::find(v, u.user) - v.begin()), a);
                }
                set_operand(u.user, 0, a);
            }
        }
        eliminate_dead_code(f_);
        uses_.build(f_);
        for (const Step& s : ivs) {
            usize nexts = 0;
            if (!each_next(s.phi, [&](const Inst* n) { return ++nexts, std::ranges::all_of(uses_[n->id], [&](const Inst* u) { return u == s.phi; }); })
                || uses_[s.phi->id].size() != nexts)
                continue;
            each_next(s.phi, [&](const Inst* n) {
                n->block->edit_insts([&](Vec<Inst*>& v) { erase_if(v, [&](const Inst* i) { return i == n; }); });
                return true;
            });
            h->edit_insts([&](Vec<Inst*>& v) { erase_if(v, [&](const Inst* i) { return i == s.phi; }); });
        }
        return true;
    }
    void sink_to_exits() {
        if (f_.blocks.size() < 3 || !any_of(f_.blocks, [](const Block* b) { return b->loop_depth > 0; })) return;
        refresh_uses();
        struct Site {
            Inst* user;
            usize k;
            Block* home;
        };
        Vec<Site> cold;
        Vec<Pair<Block*, Inst*>> made;
        Vec<Pair<Block*, Inst*>> placed;
        for (Block* b : f_.blocks) {
            if (!b->loop_depth) continue;
            for (Inst* i : b->insts) {
                bool one = i->ops.size() == 1 || (i->ops.size() == 2 && i->ops[1]->op == Op::Const);
                if (i->dead || !one || i->ops[0]->op == Op::Const || !is_int_alu(i->op) || is_int_compare(i->op)) continue;
                cold.clear();
                bool ok = true;
                for (Inst* u : uses_[i->id])
                    for (usize k = 0; k < u->ops.size() && ok; ++k) {
                        if (u->ops[k] != i) continue;
                        Block* home = u->op == Op::Phi ? u->block->preds[k] : u->block;
                        if (home->loop_depth < b->loop_depth) cold.push_back({u, k, home});
                        else ok = i->op == Op::Add && i->ty == Ty::I64 && i->ops[1]->op == Op::Const && Gen::mem_user(u, i)
                                && Gen::reaches(i->ops[1]->imm, Gen::access_log2(u));
                    }
                if (!ok || cold.empty()) continue;
                made.clear();
                for (const Site& s : cold)
                    if (none_of(made, [&](const auto& m) { return m.first == s.home; })) {
                        Inst* c = f_.new_inst(i->op, i->ty);
                        c->imm = i->imm, c->mem = i->mem;
                        for (Inst* o : i->ops) c->ops.push_back(o);
                        made.push_back({s.home, c});
                    }
                if (made.size() > 4) continue;
                for (const Site& s : cold)
                    set_operand(s.user, s.k, find_if(made, [&](const auto& m) { return m.first == s.home; })->second);
                placed.insert(placed.end(), made.begin(), made.end());
            }
        }
        for (auto [home, c] : placed) {
            usize at = 0;
            while (at + 1 < home->insts.size() && (home->insts[at]->op == Op::Phi || !contains(home->insts[at]->ops, c))) ++at;
            home->insert_at(at, c);
        }
        if (placed.empty()) return;
        uses_fresh_ = false;
        eliminate_dead_code(f_);
        f_.cross_valid = false;
    }
    struct Reached {
        Vec<i32> seen;
        Vec<Block*> work;
        i32 round = 0;
        explicit Reached(const Function& f) : seen(f.blocks.size(), 0) {}
        bool from(Block* b, const Block* stop) {
            ++round, work.assign(1, b);
            for (usize n = 0; !work.empty(); ++n) {
                if (n == 64) return false;
                for (Block* t : take_back(work)->succs)
                    if (t != stop && t != b && seen[t->id] != round) seen[t->id] = round, work.push_back(t);
            }
            return true;
        }
        bool has(const Block* b) const { return seen[b->id] == round; }
    };
    void rebase_steps() {
        if (none_of(f_.blocks, [](const Block* b) { return b->loop_depth > 0; })) return;
        refresh_uses();
        bool edited = false;
        Vec<i32> at;
        const Block* placed = nullptr;
        Reached reached(f_);
        auto address_step = [&](const Inst* a, const Inst* p) {
            return a->op == Op::Add && a->ty == Ty::I64 && a->ops[0] == p && a->ops[1]->op == Op::Const
                && std::ranges::all_of(uses_[a->id], [&](const Inst* u) { return Gen::mem_user(u, a); });
        };
        for (Block* b : f_.blocks) {
            if (!b->loop_depth) continue;
            struct Edit {
                Inst *user, *x;
                i64 off;
            };
            Vec<Edit> edits;
            for (Inst* x : b->insts) {
                Inst* p = x->op == Op::Add && x->ty == Ty::I64 && x->ops[1]->op == Op::Const ? x->ops[0] : nullptr;
                if (x->dead || !p || p->op != Op::Phi || uses_[p->id].size() < 2 || address_step(x, p)
                    || none_of(uses_[x->id], [&](const Inst* u) { return u->op == Op::Phi; }))
                    continue;
                if (placed != b) {
                    if (at.empty()) at.assign(usize(f_.next_id), 0);
                    placed = b;
                    for (usize k = 0; k < b->insts.size(); ++k) at[b->insts[k]->id] = i32(k);
                }
                i64 c = x->ops[1]->imm, off = 0;
                usize first = edits.size();
                bool ok = reached.from(b, p->block);
                auto past = [&](const Block* q) { return reached.has(q); };
                for (Inst* u : uses_[p->id]) {
                    if (u == x) continue;
                    if (u->op == Op::Phi) {
                        for (usize k = 0; k < u->ops.size(); ++k)
                            if (u->ops[k] == p) ok = ok && u->block->preds[k] != b && !past(u->block->preds[k]);
                    } else if (address_step(u, p)) {
                        bool fits = !__builtin_sub_overflow(u->ops[1]->imm, c, &off) && Gen::reaches(off, 0);
                        for (Inst* m : uses_[u->id])
                            if (m->block != b) ok = ok && !past(m->block);
                            else if (at[m->id] > at[x->id]) ok = ok && fits, edits.push_back({m, x, off});
                    } else if (u->block != b) {
                        ok = ok && !past(u->block);
                    } else if (at[u->id] > at[x->id]) {
                        ok = ok && Gen::mem_user(u, p) && c >= -256 && c <= 256;
                        edits.push_back({u, x, -c});
                    }
                }
                if (!ok) edits.resize(first);
            }
            for (const Edit& e : edits) {
                IRBuilder ib = IRBuilder(f_).before(e.user);
                Inst* a = e.x;
                if (e.off) {
                    Inst* k = ib.constant(Ty::I64, e.off);
                    a = ib.make(Op::Add, Ty::I64, {e.x, k});
                }
                set_operand(e.user, 0, a);
            }
            edited |= !edits.empty();
        }
        if (edited) eliminate_dead_code(f_), uses_fresh_ = false;
    }
    static bool before(const Block* b, const Inst* i, usize k) {
        for (usize n = 0; n < k; ++n)
            if (b->insts[n] == i) return true;
        return false;
    }
    void simplify_steps() {
        bool any = false;
        for (Inst* i : insts_of(f_)) {
            if (i->dead || (i->ty != Ty::I32 && i->ty != Ty::I64)) continue;
            if (i->op == Op::Sub && i->ops[0]->is_const(0)) set_form(i, Op::Neg, {i->ops[1]}), uses_fresh_ = false;
            any |= i->op == Op::Select || (i->op == Op::Add && (i->ops[0]->op == Op::Phi || i->ops[0]->op == Op::Add));
        }
        if (!any) return;
        refresh_uses();
        Reached reached(f_);
        for (Block* b : f_.blocks)
            for (usize k = 0; k < b->insts.size(); ++k) {
                Inst* i = b->insts[k];
                if (i->dead || usize(i->id) + 1 >= uses_.start.size()) continue;
                if (i->op == Op::Select) {
                    Inst* c = i->ops[0];
                    const Inst* n = i->ops[1];
                    if (n->op == Op::Neg && n->ops[0] == i->ops[2] && c->op == Op::Sgt && c->ops[0] == n && c->ops[1]->is_const(0)
                        && uses_[c->id].size() == 1 && uses_[n->id].size() == 2) {
                        set_operand(c, 0, i->ops[2]);
                        c->set_op(Op::Slt), uses_fresh_ = false;
                    }
                    continue;
                }
                Inst* p = i->op == Op::Add && i->ops[1]->op == Op::Const ? i->ops[0] : nullptr;
                if (p && p->op == Op::Add && p->ty == i->ty && p->ops[1]->op != Op::Const && uses_[p->id].size() == 1) {
                    Inst* sum = nullptr;
                    usize side = 0;
                    for (usize n = 0; n < 2 && !sum; ++n)
                        if (usize(p->ops[n]->id) + 1 < uses_.start.size() && uses_[p->ops[n]->id].size() <= 64)
                            for (Inst* u : uses_[p->ops[n]->id])
                                if (u->op == Op::Add && u->ty == i->ty && u->ops[0] == p->ops[n] && u->ops[1]->op == Op::Const && u->ops[1]->imm == i->ops[1]->imm
                                    && u->block && !uses_[u->id].empty() && none_of(uses_[u->id], [&](const Inst* m) { return Gen::mem_user(m, u); })
                                    && (u->block == b ? before(b, u, k) : dom(u->block, b)))
                                    sum = u, side = n;
                    if (sum) {
                        set_operands(i, {p->ops[1 - side], sum}), uses_fresh_ = false;
                        i->nsw = false;
                        continue;
                    }
                }
                if (!p || p->op != Op::Phi || uses_[p->id].size() < 2 || uses_[p->id].size() > 4) continue;
                Inst* x = nullptr;
                for (Inst* u : uses_[p->id])
                    if (u != i && u->op == Op::Add) x = u;
                i64 step = 0;
                if (!x || x->op != Op::Add || x->ty != i->ty || x->ops[0] != p || x->ops[1]->op != Op::Const || x->block == b
                    || !x->block || uses_[x->id].size() < 2 || !dom(x->block, b)
                    || __builtin_sub_overflow(i->ops[1]->imm, x->ops[1]->imm, &step) || !Gen::step_ok(step))
                    continue;
                if (uses_[p->id].size() > 2) {
                    if (!reached.from(x->block, p->block)) continue;
                    auto past = [&](const Block* q) { return q == x->block || reached.has(q); };
                    if (!std::ranges::all_of(uses_[p->id], [&](const Inst* u) {
                            if (u == x || u == i) return true;
                            if (u->op != Op::Phi) return !past(u->block);
                            for (usize n = 0; n < u->ops.size(); ++n)
                                if (u->ops[n] == p && past(u->block->preds[n])) return false;
                            return true;
                        }))
                        continue;
                }
                Inst* s = IRBuilder(f_).at_index(b, k++).constant(i->ty, step);
                set_operands(i, {x, s}), uses_fresh_ = false;
                i->nsw = false;
            }
    }
};

} // namespace Ftl::Backend
