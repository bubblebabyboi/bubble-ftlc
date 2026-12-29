// MIT License, see LICENSE

#include "ir/alias.h"
#include "ir/builder.h"
#include "ir/passes.h"
#include "ir/util.h"

// A load of what every way to it has in a register already, from an earlier load or store, becomes that value, with a phi where
// the ways bring different ones. `while (*i < x) i++; while (*j > x) j--; swap(i, j)` then loads each element once.
namespace Ftl::IR {
namespace {

// base + index * scale + off, where the index may be the extension of a 32-bit value.
struct Place {
    Inst *base = nullptr, *index = nullptr;
    Op extension = Op::Copy;
    i64 scale = 0, off = 0;
    bool same_object(const Place& p) const {
        return base == p.base && index == p.index && extension == p.extension && scale == p.scale;
    }
    bool operator==(const Place&) const = default;

    static Place of(Inst* address) {
        Place p;
        p.base = address;
        while (p.simpler()) {}
        return p;
    }
    bool simpler() {
        if (base->op == Op::Copy) return base = base->ops[0], true;
        if (base->op == Op::Add && base->ty == Ty::I64) {
            if (base->ops[1]->is_const()) return off += base->ops[1]->imm, base = base->ops[0], true;
            if (index) return false;
            for (usize k = 2; k-- > 0;)
                if (Inst* s = base->ops[k]; s->op == Op::Shl && s->ops[1]->is_const() && u64(s->ops[1]->imm) < 8)
                    return index = s->ops[0], scale = i64{1} << s->ops[1]->imm, base = base->ops[1 - k], true;
            return index = base->ops[1], scale = 1, base = base->ops[0], true;
        }
        if (!index) return false;
        if (index->op == Op::Copy) return index = index->ops[0], true;
        if (index->is_const()) {
            const i64 k = extension == Op::ZExt ? i64(u32(index->imm)) : extension == Op::SExt ? i64(i32(index->imm)) : index->imm;
            return off += k * scale, index = nullptr, extension = Op::Copy, scale = 0, true;
        }
        if (extension == Op::ZExt && index->op == Op::Trunc && known_umax(index->ops[0]) <= UINT32_MAX)
            return extension = Op::Copy, index = index->ops[0], true;
        if (extension != Op::Copy) return false;
        if (index->op == Op::Add && index->ops[1]->is_const()) return off += index->ops[1]->imm * scale, index = index->ops[0], true;
        if ((index->op == Op::ZExt || index->op == Op::SExt) && index->ops[0]->ty == Ty::I32)
            return extension = index->op, index = index->ops[0], true;
        return false;
    }
    // The same place as seen from the end of the j-th block before b.
    bool before(const Block* b, usize j) {
        for (Inst** v : {&base, &index}) {
            if (!*v || (*v)->block != b || (*v)->op == Op::GlobalAddr || (*v)->op == Op::StrAddr || (*v)->op == Op::Alloca) continue;
            if ((*v)->op != Op::Phi) return false;
            *v = (*v)->ops[j];
        }
        while (simpler()) {}
        return true;
    }
    Inst* address(IRBuilder ib) const {
        Inst* a = base;
        if (index) {
            Inst* x = extension == Op::Copy ? index : ib.make(extension, Ty::I64, {index});
            if (scale > 1) x = ib.make(Op::Shl, Ty::I64, {x, ib.constant(Ty::I64, std::countr_zero(u64(scale)))});
            a = ib.make(Op::Add, Ty::I64, {a, x});
        }
        return ib.offset(a, off);
    }
};

struct JoinLoads {
    Function& f;
    const AliasInfo& ai;
    Inst* l = nullptr;
    int budget = 0;
    struct Made {
        Block* b;
        Place at;
        Inst* phi;
    };
    Vec<Made> made;
    struct Lacking { // a way without the value
        Block* from;
        Place at;
        Inst* phi;
        usize operand;
    };
    Vec<Lacking> lacking;
    Vec<Inst*> copies;

    static bool plain(const Inst* i) { return is_int_ty(i->mem) && (i->op == Op::Store || i->ty == Ty::I32 || i->ty == Ty::I64); }
    // The value of the place after i, if i says so.
    Inst* known(Inst* i, const Place& p) const {
        if ((i->op != Op::Load && i->op != Op::Store) || i->mem != l->mem || Place::of(i->ops[0]) != p) return nullptr;
        if (i->op == Op::Load) return i->ty == l->ty && i->mem_signed == l->mem_signed ? i : nullptr;
        return i->ops[1]->ty == l->ty && ty_size(l->ty) == ty_size(l->mem) ? i->ops[1] : nullptr;
    }
    bool may_change(const Inst* i, const Place& p) const {
        if (!has_side_effects(i->op) || is_terminator(i->op) || is_prefetch(i)) return false;
        if (i->op != Op::Store) return true;
        const Place s = Place::of(i->ops[0]);
        if (s.same_object(p) && (s.off + i64(ty_size(i->mem)) <= p.off || p.off + i64(ty_size(l->mem)) <= s.off)) return false;
        return !tbaa_disjoint(i, l) && !ai.disjoint(i->ops[0], l->ops[0]);
    }
    // The value of the place in front of the instruction `end` of b.
    Inst* find(Block* b, usize end, Place p) {
        for (;;) {
            for (usize k = end; k-- > 0 && b->insts[k]->op != Op::Phi;) {
                Inst* i = b->insts[k];
                if (--budget < 0) return nullptr;
                if (Inst* v = known(i, p)) return v;
                if (may_change(i, p)) return nullptr;
            }
            if (b->preds.size() != 1) return b->preds.empty() ? nullptr : join(b, p, b == l->block && made.empty());
            if (!p.before(b, 0)) return nullptr;
            b = b->preds[0], end = b->insts.size();
        }
    }
    Inst* join(Block* b, const Place& p, bool certain) {
        for (const Made& m : made)
            if (m.b == b && m.at == p) return m.phi;
        if (made.size() == 6 || b->preds.size() > 6) return nullptr;
        Inst* phi = f.new_inst(Op::Phi, l->ty);
        phi->block = b;
        made.push_back({b, p, phi});
        Vec<Inst*> values;
        for (usize j = 0; j < b->preds.size(); ++j) {
            Block* from = b->preds[j];
            Place q = p;
            if (!q.before(b, j)) return nullptr;
            const usize had = made.size();
            Inst* v = find(from, from->insts.size(), q);
            if (!v) {
                // The load is certain to run from here on: one way in may do it itself, if it goes nowhere else.
                if (!certain || !lacking.empty() || from->rpo >= b->rpo || from->succs.size() != 1 || made.size() != had) return nullptr;
                lacking.push_back({from, q, phi, j});
                v = l;
            }
            values.push_back(v);
        }
        for (Inst* v : values) phi->ops.push_back(v);
        return phi;
    }
    void run(Block* b, usize k) {
        l = b->insts[k];
        if (l->op != Op::Load || l->dead || !plain(l)) return;
        budget = 200, made.clear(), lacking.clear();
        Inst* v = find(b, k, Place::of(l->ops[0]));
        if (!v || v == l) return;
        if (!lacking.empty() && b->preds.size() - 1 < lacking.size()) return;
        for (const Lacking& w : lacking) {
            Inst* c = clone_inst(f, l);
            c->ops.push_back(w.at.address(IRBuilder(f).before_terminator(w.from)));
            w.from->insert_before_terminator(c);
            w.phi->ops[w.operand] = c;
        }
        for (const Made& m : made) m.b->insert_at(0, m.phi);
        set_form(l, Op::Copy, {v}); // until all loads are looked at
        copies.push_back(l);
    }
};
}

bool join_loads(const Module& m, Function& f) {
    compute_rpo(f);
    AliasInfo ai(m, f);
    JoinLoads j{f, ai};
    for (usize k = 0; k < f.blocks.size(); ++k)
        for (usize i = 0; i < f.blocks[k]->insts.size(); ++i) j.run(f.blocks[k], i);
    if (j.copies.empty()) return false;
    Replacer rep(f);
    for (Inst* c : j.copies) rep.set(c, c->ops[0]), kill(c);
    rep.apply(f);
    drop_dead(f);
    return true;
}

}
