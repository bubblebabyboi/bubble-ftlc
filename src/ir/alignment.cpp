// MIT License, see LICENSE

#include "ir/builder.h"
#include "ir/passes.h"
#include "ir/util.h"

// For targets on which a misaligned access traps. align_log of a load, a store or a copy says what is known of its address;
// 0 says nothing. The passes may merge and widen accesses as on any target: what they make starts with 0, or keeps what
// was known of the same address, and split_misaligned() takes apart what is not proven to be aligned.
namespace Ftl::IR {

namespace {
struct AlignmentOf {
    const Module* m;
    SmallVec<const Inst*, 8> phis; // being looked at
    int left = 40;
    static constexpr u32 most = 16;

    u32 of(const Inst* p) {
        if (--left < 0) return 1;
        auto shifted = [](u32 a, u64 by) { return by < 4 ? min(a << by, most) : most; };
        switch (p->op) {
            case Op::Alloca: return max<u32>(p->align(), 8);
            case Op::GlobalAddr: return m && p->imm >= 0 ? max<u32>(m->globals[p->imm].align, 1) : p->align();
            case Op::StrAddr: return m && m->strings[p->imm].size() >= 7 ? 8 : 1;
            case Op::Const: return p->imm ? u32(min<u64>(u64(p->imm) & -u64(p->imm), most)) : most;
            case Op::Add:
            case Op::Sub:
            case Op::Or:
            case Op::Xor: return min(of(p->ops[0]), of(p->ops[1]));
            case Op::Select: return min(of(p->ops[1]), of(p->ops[2]));
            case Op::And: return max(of(p->ops[0]), of(p->ops[1]));
            case Op::Mul: return min(of(p->ops[0]) * of(p->ops[1]), most);
            case Op::Shl: return p->ops[1]->is_const() ? shifted(of(p->ops[0]), u64(p->ops[1]->imm)) : 1;
            case Op::Copy:
            case Op::SExt:
            case Op::ZExt:
            case Op::Trunc: return of(p->ops[0]);
            case Op::Phi: {
                // Inside itself it counts as aligned: whatever is added to it on the way round is looked at.
                if (contains(phis, p)) return most;
                phis.push_back(p);
                u32 a = most;
                for (const Inst* o : p->ops) a = min(a, of(o));
                phis.pop_back();
                return a;
            }
            default: return 1;
        }
    }
};

Inst* load_parts(IRBuilder& ib, const Inst* l, u32 part) {
    const u32 size = ty_size(l->mem);
    const Ty ty = l->ty == Ty::I64 || size == 8 ? Ty::I64 : Ty::I32;
    Inst* v = nullptr;
    for (u32 at = 0; at < size; at += part) {
        Inst* x = ib.load(ty, int_ty_of_width(part), ib.offset(l->ops[0], at), at + part == size && l->mem_signed);
        x->set_align(part);
        if (at) x = ib.make(Op::Shl, ty, {x, ib.constant(ty, 8 * at)});
        v = v ? ib.make(Op::Or, ty, {v, x}) : x;
    }
    if (l->mem == Ty::F64 || l->mem == Ty::F32) v = ib.make(Op::Bitcast, l->mem, {v});
    if (v->ty == Ty::F32 && l->ty == Ty::F64) v = ib.make(Op::FExt, Ty::F64, {v});
    if (v->ty == Ty::I64 && l->ty == Ty::I32) v = ib.make(Op::Trunc, Ty::I32, {v});
    return v;
}

void store_parts(IRBuilder& ib, const Inst* s, u32 part) {
    const u32 size = ty_size(s->mem);
    Inst* v = s->ops[1];
    if (v->op == Op::Const || v->op == Op::FConst) {
        const u64 bits = v->op == Op::Const ? u64(v->imm) : s->mem == Ty::F32 ? std::bit_cast<u32>(f32_value(v->fimm)) : std::bit_cast<u64>(v->fimm);
        for (u32 at = 0; at < size; at += part) {
            const i64 x = i64(bits << (64 - 8 * (at + part))) >> (64 - 8 * part);
            ib.store(int_ty_of_width(part), ib.offset(s->ops[0], at), ib.constant(Ty::I32, x))->set_align(part);
        }
        return;
    }
    if (s->mem == Ty::F32 && v->ty == Ty::F64) v = ib.make(Op::FTrunc, Ty::F32, {v});
    if (v->ty == Ty::F64 || v->ty == Ty::F32) v = ib.make(Op::Bitcast, v->ty == Ty::F64 ? Ty::I64 : Ty::I32, {v});
    for (u32 at = 0; at < size; at += part) {
        Inst* x = at ? ib.make(Op::Shr, v->ty, {v, ib.constant(v->ty, 8 * at)}) : v;
        ib.store(int_ty_of_width(part), ib.offset(s->ops[0], at), x)->set_align(part);
    }
}
}

u32 known_align(const Inst* p, const Module* m) { return AlignmentOf{m}.of(p); }

bool split_misaligned(Function& f, const Module& m) {
    Replacer rep(f);
    bool any = false;
    Vec<Inst*> out;
    for (Block* b : f.blocks) {
        bool changed = false;
        out.clear();
        for (Inst* i : b->insts) {
            const bool copy = i->op == Op::MemCopy;
            const u32 size = copy ? 8 : (i->op == Op::Load || i->op == Op::Store) && i->mem != Ty::None ? ty_size(i->mem) : 1;
            if (i->dead || i->align() >= size) {
                out.push_back(i);
                continue;
            }
            u32 known = known_align(i->ops[0], &m);
            if (copy) known = min(known, known_align(i->ops[1], &m));
            known = max(known, i->align());
            if (copy || known >= size) {
                i->set_align(known);
                out.push_back(i);
                continue;
            }
            auto ib = IRBuilder(f).collect(b, out);
            if (i->op == Op::Load) rep.set(i, load_parts(ib, i, known));
            else store_parts(ib, i, known);
            changed = any = true;
        }
        if (changed) b->set_insts(Vec<Inst*>(out));
    }
    if (any) rep.apply(f), f.cross_valid = false;
    return any;
}

}
