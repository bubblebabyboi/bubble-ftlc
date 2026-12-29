// MIT License, see LICENSE

#include "ir/builder.h"
#include "ir/passes.h"
#include "ir/util.h"

// p[i + 1].b lies at p + (i + 1) * size + offset. The constants move out of such an address: (p + i * size) + (size + offset). A load
// has a place for them there, and what is left is the same for p[i], p[i + 1] and p[i - 1], so that it is computed once.
namespace Ftl::IR {
namespace {

class OuterOffsets {
public:
    explicit OuterOffsets(Function& f) : f_(f) {}

    bool run() {
        Vec<Inst*> found;
        UnorderedMap<u32, u32> readers;
        for (Inst* i : insts_of(f_))
            if (i->op == Op::Load || i->op == Op::Store)
                if (++readers[split(i->ops[0]).number], split(i->ops[0]).off) found.push_back(i);
        bool changed = false;
        for (Inst* i : found) {
            Inst* address = i->ops[0];
            const Split at = split(address);
            if (address->op == Op::Add && address->ops[1]->is_const(at.off)) continue; // it is outside already
            // What does not fit into the load takes two instructions: then the rest has to be there for others, too.
            const bool fits = at.off >= -2048 && at.off <= 2040;
            if (!fits && (readers[at.number] < 2 || at.off != i32(at.off))) continue;
            Inst* rest = without_offset(address);
            set_operand(i, 0, IRBuilder(f_).before(i).offset(rest, at.off));
            changed = true;
        }
        return changed;
    }

private:
    struct Split {
        u32 number; // the same for what is the same without its offset
        i64 off;
    };
    Function& f_;
    UnorderedMap<const Inst*, Split> splits_;
    UnorderedMap<const Inst*, Inst*> rests_;
    UnorderedMap<u64, u32> numbers_;
    u32 next_ = 0;

    u32 number_of(Op op, u64 x, u64 y) {
        const auto [it, fresh] = numbers_.try_emplace(Hasher().add_u64(u64(op)).add_u64(x).add_u64(y).finish().lo, next_);
        next_ += fresh;
        return it->second;
    }
    Split split(const Inst* v) {
        if (const auto it = splits_.find(v); it != splits_.end()) return it->second;
        Split s{0, 0};
        const Inst* k = v->ops.size() == 2 && v->ty == Ty::I64 && v->ops[1]->is_const() ? v->ops[1] : nullptr;
        if (v->op == Op::Add && k) {
            s = split(v->ops[0]);
            s.off = i64(u64(s.off) + u64(k->imm));
        } else if (v->op == Op::Add && v->ty == Ty::I64) {
            const Split x = split(v->ops[0]), y = split(v->ops[1]);
            s = {number_of(Op::Add, min(x.number, y.number), max(x.number, y.number)), i64(u64(x.off) + u64(y.off))};
        } else if (k && (v->op == Op::Mul || (v->op == Op::Shl && u64(k->imm) < 64))) {
            const Split x = split(v->ops[0]);
            s = {number_of(v->op, x.number, u64(k->imm)), i64(v->op == Op::Mul ? u64(x.off) * u64(k->imm) : u64(x.off) << k->imm)};
        } else {
            s.number = number_of(Op::Copy, u64(v->id), 0);
        }
        return splits_[v] = s;
    }
    Inst* without_offset(Inst* v) {
        if (!split(v).off) return v;
        if (v->op == Op::Add && v->ops[1]->is_const()) return without_offset(v->ops[0]);
        if (const auto it = rests_.find(v); it != rests_.end()) return it->second;
        Inst* x = without_offset(v->ops[0]);
        Inst* y = v->op == Op::Add ? without_offset(v->ops[1]) : v->ops[1];
        return rests_[v] = IRBuilder(f_).before(v).make(v->op, Ty::I64, {x, y});
    }
};

}

bool outer_offsets(Function& f) { return OuterOffsets(f).run(); }

}
