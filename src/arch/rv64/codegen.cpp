// MIT License, see LICENSE

#include "backend/backend.h"

#include "arch/rv64/rv64_asm.h"
#include "arch/rv64/choices.h"
#include "arch/rv64/needed_bits.h"
#include "arch/rv64/end_pointers.h"
#include "arch/rv64/parts.h"
#include "arch/rv64/products.h"
#include "arch/rv64/schedule.h"
#include "backend/loop_steps.h"
#include "backend/memo.h"
#include "ir/cfg.h"
#include "ir/passes.h"
#include "ir/util.h"
#include "support/parallel.h"

// RV64GC with Zba, Zbb, Zbs and Zicond, for cores on which a misaligned access traps. What every part relies on:
// a 32-bit value lies sign-extended in its register, whatever its signedness, and everything that writes one keeps that.
namespace Ftl::Backend {

using namespace IR;
using namespace RV64;

namespace {
thread_local const char* codegen_fn = "?";

// Never given to a value: for what an instruction needs in between.
constexpr u32 S0 = 5, S1 = 6, S2 = 7, S3 = GP;
constexpr u32 FS0 = 29, FS1 = 30, FS2 = 31;
constexpr i32 V = 32;
u64 tls_bound = ~u64{0};

struct DataFix {
    u32 at;
    i32 index;
    i64 addend;
    bool is_string;
    RelocKind kind;
};
struct CallFix {
    u32 at;
    Function* target;
};
struct FuncCode {
    Asm a;
    Vec<DataFix> data;
    Vec<CallFix> calls;
    FuncCodeCache::Code cached;
    bool handwritten = false, has_far_jumps = false;
    Vec<Pair<u32, u32>> code_words; // of the jump tables: where, and to what place
    Vec<Pair<u32, u32>> table_uses; // the auipc of jump_table(), and its table
    Vec<CallFix> table_calls;       // the auipc of call_through_table(), and whose table it is
    Vec<Function*> functions;       // of one that is nothing but a table of functions, a word for each
    Vec<Pair<u32, u32>> as_written; // the words of inline assembly, each with 0 or with what its place is to be a multiple of
    void addr(u32 r, i32 index, i64 addend, bool is_string) {
        data.push_back({u32(a.pos()), index, addend, is_string, RelocKind::RvHi20});
        a.ins(lui(r, 0));
        data.push_back({u32(a.pos()), index, addend, is_string, RelocKind::RvLo12});
        a.ins(addi(r, r, 0));
    }
};

bool is_fp(Ty t) { return t == Ty::F64 || t == Ty::F32; }
bool wide(Ty t) { return t != Ty::I32 && t != Ty::I16 && t != Ty::I8; }
u32 dbl_of(Ty t) { return t == Ty::F64 ? 1 : 0; }
u32 log2_size(Ty t) { return u32(std::countr_zero(ty_size(t))); }
i64 imm_of(const Inst* c) { return wide(c->ty) ? c->imm : i64(i32(c->imm)); }
bool same_value(const Inst* a, const Inst* b) { return a == b || (a->op == Op::Const && b->op == Op::Const && imm_of(a) == imm_of(b)); }
// The register of the next argument, or -1 - k for the k-th word on the stack.
i32 next_arg(bool fp, u32 (&n)[3]) { return n[fp] < 8 ? (fp ? V : 0) + i32(A0 + n[fp]++) : -1 - i32(n[2]++); }

enum class LinkReg : u8 { Reserved, CallerSaved, Preserved };
const RegisterFile& rv64_register_file(LinkReg lr) {
    static const auto make = [](LinkReg link) {
        RegisterFile f;
        f.order[RegisterFile::Int] = {15, 14, 13, 12, 11, 10, 17, 16, 28, 29, 30, 31}; // 16-bit instructions reach 8 to 15
        if (link == LinkReg::CallerSaved) f.order[RegisterFile::Int].push_back(RA);
        for (i8 r : {8, 9, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27}) f.order[RegisterFile::Int].push_back(r);
        if (link == LinkReg::Preserved) f.order[RegisterFile::Int].push_back(RA);
        for (i8 r : {15, 14, 13, 12, 11, 10, 17, 16, 28, 7, 6, 5, 4, 3, 2, 1, 0, 8, 9, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27})
            f.order[RegisterFile::Float].push_back(i8(V + r));
        f.vector = ~RegMask{0} << V;
        for (i32 r = 0; r < 32; ++r) {
            bool kept = r == 8 || r == 9 || (r >= 18 && r <= 27);
            if (!kept) f.caller_saved |= RegMask{1} << (V + r);
            if (!kept && (r != RA || link != LinkReg::Preserved)) f.caller_saved |= RegMask{1} << r;
        }
        for (u8 c = 0; c < RegisterFile::NumClasses; ++c) {
            for (i8 r : f.order[c]) f.all.push_back(r), f.masks[c] |= RegMask{1} << r;
            f.all_mask |= f.masks[c];
        }
        return f;
    };
    static const RegisterFile files[3] = {make(LinkReg::Reserved), make(LinkReg::CallerSaved), make(LinkReg::Preserved)};
    return files[u8(lr)];
}

// How a value without a register of its own reaches its readers: made anew at each, as a branch's condition, as an
// address, as part of the reader's instruction, as a global's low 12 bits, or by the low half of its operand.
enum class Fold : u8 { None, Remat, Fused, Address, Operand, Page, Low };
bool reads_operands(Fold k) { return k != Fold::None && k != Fold::Remat; }

Cc cc_of(Op op) { // Sgt, Sle, Ugt and Ule: with the operands swapped.
    static constexpr Cc c[] = {Cc::Eq, Cc::Ne, Cc::Lt, Cc::Ge, Cc::Lt, Cc::Ge, Cc::Ltu, Cc::Geu, Cc::Ltu, Cc::Geu};
    return c[int(op) - int(Op::Eq)];
}
bool swapped(Op op) { return op == Op::Sgt || op == Op::Sle || op == Op::Ugt || op == Op::Ule; }

// The three instructions of jump_table() that load from the table: the first and the last, `last` bytes on, hold the distance.
void aim_at_table(char* use, i64 distance, usize last) {
    u32 w[2];
    std::memcpy(&w[0], use, 4), std::memcpy(&w[1], use + last, 4);
    w[0] = (w[0] & 0xFFF) | (u32(distance + 0x800) & 0xFFFFF000);
    w[1] = (w[1] & 0xFFFFF) | u32(distance) << 20;
    std::memcpy(use, &w[0], 4), std::memcpy(use + last, &w[1], 4);
}

class FuncGen : public LoopSteps<FuncGen> {
    friend class FuncAlloc<FuncGen>;
    friend class LoopSteps<FuncGen>;

   public:
    FuncGen(Function& f, const Module& m, FuncCode& out, bool optimized)
        : LoopSteps(f, false), mod_(m), out_(out), a_(out.a), optimized_(optimized) {
        spares([](auto&... c) { borrow_bundle(c...); });
    }
    ~FuncGen() {
        spares([](auto&... c) { give_back_bundle(c...); });
        if (spare_intervals().empty()) swap(spare_intervals(), intervals_);
    }
    template <class F>
    void spares(F&& f) {
        f(skip_, fixes_, block_pos_, alloca_off_, fwd_, allocas_, materials_, frame_need_, loc_, pos_, block_from_, block_to_,
          live_idx_, live_val_, live_in_, call_positions_, call_insts_, fixed_insts_, uses_.start, uses_.list, remat_, seg_at_,
          slot_of_, block_segs_, pre_loads_, entry_loads_, home_loc_, child_at_p_, child_at_s_, split_home_, def_slot_,
          inst_of_, split_stamp_, outer_of_, call_freq_, call_block_, call_saves_, save_stamp_, block_regions_, spill_at_);
    }

    void run() {
        split_misaligned(f_, mod_);
        compact_ids(f_);
        prepare();
        opt_ = optimized_ && f_.blocks.size() > 1 && !lone_switch();
        frame_facts();
        rf_ = &rv64_register_file(!optimized_ ? LinkReg::Reserved : saves_ra() ? LinkReg::CallerSaved : LinkReg::Preserved);
        analyze();
        allocate();
        if (opt_) promote_spilled_uses();
        layout_frame();
        shrink_wrap();
        emit();
    }

   private:
    // A place that names a block: a branch, a jump, or a word of a jump table.
    struct Fix {
        usize at;
        i32 block;
        enum Kind : u8 { Branch, Jump, Far, Word } kind;
    };
    struct Table {
        Vec<Block*> to;
        Vec<usize> uses;
        usize at = 0;
    };
    const Module& mod_;
    FuncCode& out_;
    Asm& a_;
    bool optimized_;
    Vec<Fold> skip_;
    usize at_ = 0;
    Vec<bool> page_only_;
    Vec<Fix> fixes_;
    Vec<Table> tables_;
    Vec<usize> block_pos_;
    Vec<i64> alloca_off_;
    i64 spill_off_ = 0;
    // The frame from the top: the saved registers (upper_), then the locals, the spill slots and the arguments of calls.
    u64 upper_ = 0, lower_ = 0;
    bool frame_ = false, may_tail_ = false, facts_ = false, has_call_ = false, stack_params_ = false, reads_ra_ = false;
    Inst* tail_ret_ = nullptr;
    Vec<Inst*> allocas_, materials_;
    Vec<i32> saved_;
    bool folded(usize id) const { return skip_[id] != Fold::None; }
    template <class F>
    void for_each_use(Inst* i, F&& fn) {
        for_each_use_by(i, [&](Inst*, Inst* o) { fn(o); });
    }
    template <class F>
    void for_each_use_by(Inst* i, F&& fn) {
        if (i->op == Op::CallHi) return;
        for (Inst* o : i->ops) {
            Fold s = skip_[o->id];
            if (s == Fold::None) fn(i, o);
            else if (reads_operands(s)) for_each_use_by(o, fn);
        }
    }
    static bool calls(const Inst* i) {
        return i->op == Op::Call || (i->op == Op::Syscall && !in_place_asm(i));
    }
    static bool in_place_asm(const Inst* i) {
        if (i->op != Op::Syscall) return false;
        AsmOp k = asm_kind(i);
        if (k == AsmOp::Pause || k == AsmOp::Isb || k == AsmOp::Nop || k == AsmOp::Mfence || k == AsmOp::Barrier
            || k == AsmOp::AtomicLoad || k == AsmOp::AtomicStore || k == AsmOp::A64Word
            || (k == AsmOp::Blob && (asm_arg(i) & asm_blob_in_place)))
            return true;
        // Bytes and halves need more registers: they go through a loop on the word around them.
        return k >= AsmOp::AtomicXchg && k <= AsmOp::AtomicXor && (asm_arg(i) & 15) >= 4;
    }
    static bool fixed_reg_op(Op op) { return op == Op::Call || op == Op::Syscall; }
    RegMask allowed_regs(Ty t, const RegMask* cls) const { return cls[is_fp(t) ? RegisterFile::Float : RegisterFile::Int]; }
    static bool cheap_remat(const Inst* o) { return o->op == Op::Const && Asm::li_length(imm_of(o)) <= 2; }
    bool takes_imm(const Inst* u, const Inst* c) const { return !opt_ || imm_use(u, c); }
    void def_hints(Inst* i, LiveInterval& iv, Block*, usize) {
        if ((i->op == Op::Copy || i->op == Op::Trunc || i->op == Op::ZExt || i->op == Op::SExt) && !folded(i->ops[0]->id))
            iv.add_hint(i->ops[0]->id);
        if (is_asm(i, AsmOp::Blob) && !calls(i) && !i->ops.empty() && !folded(i->ops[0]->id)) iv.add_hint(i->ops[0]->id);
        if (calls(i)) iv.fixed_hint = i8(result_reg(i, nullptr));
        if (i->op == Op::CallHi) iv.fixed_hint = i8(result_reg(i->ops[0], i));
    }
    void operand_hints(Inst* i) {
        auto hint = [&](Inst* o, i32 r) {
            if (!folded(o->id) && intervals_[o->id].fixed_hint < 0) intervals_[o->id].fixed_hint = i8(r);
        };
        if (i->op == Op::Ret)
            for (usize k = 0; k < i->ops.size() && k < 2; ++k) hint(i->ops[k], result_reg(i->ops[0], k ? i->ops[1] : nullptr));
        if (i->op == Op::Call) {
            u32 n[3] = {};
            for (Inst* o : i->ops)
                if (i32 r = next_arg(is_fp(o->ty), n); r >= 0) hint(o, r);
        }
    }
    void arg_hints() {
        Vec<i32> reg(f_.params.size(), -1);
        u32 n[3] = {};
        for (usize k = 0; k < f_.params.size(); ++k) reg[k] = next_arg(is_fp(f_.params[k]), n);
        for (Inst* i : f_.blocks[0]->insts)
            if (i->op == Op::Arg && usize(i->imm) < reg.size() && reg[i->imm] >= 0)
                intervals_[i->id].fixed_hint = i8(reg[i->imm]);
    }
    f32 spill_cost(i32 v) {
        Inst* d = inst_of_[v];
        f32 c = d && d->block && d->op != Op::Phi ? 0.5f * block_freq(d->block) : 0;
        for_each_reader(v, [&](const Block* b, const Inst*) { c += block_freq(b); });
        return c;
    }
    template <class F>
    void for_each_reader(i32 v, F&& fn, int depth = 0) {
        for (Inst* u : uses_[v]) {
            if (!u->block || u->op == Op::Phi) continue;
            if (reads_operands(skip_[u->id]) && depth < 8) for_each_reader(u->id, fn, depth + 1);
            else fn(u->block, u);
        }
    }
    template <class F>
    void split_uses(i32 v, F&& add) {
        const Inst* d = inst_of_[v];
        for_each_reader(v, [&](const Block* b, const Inst* u) {
            if (d && d->op == Op::Const && imm_use(u, d)) return;
            add(b);
        });
    }
    bool lone_switch() const {
        return any_of(f_.blocks, [](const Block* b) {
            return b->succs.size() == 1 && b->terminator() && b->terminator()->op == Op::Switch;
        });
    }
    static bool is_xmm_ty(Ty t) { return is_fp(t); }
    static bool reads_slot_operand(const Inst*, const Inst*) { return false; }
    static const Block* edge_owner(const Block* p, const Block* s) { return p->succs.size() != 1 ? s : p; }
    static bool table_target(i32) { return false; }
    static bool is_table_root(const Block*) { return false; }
    static bool table_touch(const Block*) { return false; }
    static constexpr bool follow_outer_part = true;
    static bool rematerializable(const Inst* i) {
        return i->op == Op::Const || i->op == Op::FConst || i->op == Op::GlobalAddr || i->op == Op::StrAddr;
    }
    enum RematKind : u8 { RematValue = 1, RematChild = 2 };
    void finish_allocation() {
        for (i32 l : loc_)
            if (l >= 0) used_mask_ |= RegMask{1} << l;
        remat_.assign(usize(f_.next_id), 0);
        for (const Inst* i : materials_)
            if (skip_[i->id] == Fold::None && is_slot(loc_[i->id]))
                skip_[i->id] = Fold::Remat, remat_[i->id] = RematValue;
        if (!opt_) return;
        if (any_split_)
            for (const auto& list : region_children_)
                for (auto& [v, c] : list) {
                    usize u = usize(v);
                    const Inst* i = inst_of_[u];
                    if (!remat_[u] && is_slot(loc_[c]) && loc_[u] >= 0 && skip_[u] == Fold::None && i
                        && rematerializable(i))
                        remat_[u] = RematChild;
                }
        assign_call_saves();
        find_def_slots();
    }
    void assign_call_saves() {
        call_saves_.clear();
        first_save_slot_ = n_spills_;
        if (call_positions_.empty()) return;
        const Vec<i32>& c = call_positions_;
        for (usize v = 0; v < intervals_.size(); ++v) {
            const LiveInterval& iv = intervals_[v];
            if (!iv.saved || loc_[v] < 0) continue;
            if (call_saves_.empty()) call_saves_.assign(c.size(), {});
            i32 slot = n_spills_++;
            usize root = v;
            while (intervals_[root].parent >= 0) root = usize(intervals_[root].parent);
            Inst* k = inst_of_[root];
            save_vals_.push_back(k);
            if (k && !rematerializable(k)) k = nullptr;
            Vec<i32> stored_in;
            for (const LiveRange& r : iv.ranges)
                for (auto it = std::lower_bound(c.begin(), c.end(), r.from); it != c.end() && *it < r.to; ++it) {
                    usize j = usize(it - c.begin());
                    call_saves_[j].push_back({k, slot, i8(loc_[v])});
                    if (iv.parent >= 0 || k) continue;
                    i32 bj = call_block_[j];
                    bool stored = any_of(stored_in, [&](i32 q) {
                        return dom(f_.blocks[q], f_.blocks[bj]);
                    });
                    call_saves_[j].back().dom_saved = stored;
                    if (!stored && stored_in.size() < 8) stored_in.push_back(bj);
                }
        }
    }
    const Vec<CallSave>* saves_at(const Inst* i) const {
        if (call_saves_.empty()) return nullptr;
        auto it = std::ranges::lower_bound(call_positions_, pos_[i->id]);
        return &call_saves_[it - call_positions_.begin()];
    }
    void save_before_call(const Inst* i) {
        if (const Vec<CallSave>* s = saves_at(i))
            for (const CallSave& cs : *s)
                if (!cs.konst && (!cs.dom_saved || wrap_)) move(-1 - cs.slot, cs.reg, saved_val(cs));
    }
    void restore_after_call(const Inst* i) {
        if (const Vec<CallSave>* s = saves_at(i))
            for (const CallSave& cs : *s) move(cs.reg, cs.konst ? no_loc : -1 - cs.slot, cs.konst ? cs.konst : saved_val(cs));
    }
    const Inst* saved_val(const CallSave& cs) const { return save_vals_[cs.slot - first_save_slot_]; }
    Vec<const Inst*> save_vals_;

    bool tail_call(const Inst* c) const {
        if (c->op != Op::Call || !may_tail_ || !c->block) return false;
        const Vec<Inst*>& v = c->block->insts;
        usize k = v.size();
        while (k > 0 && v[k - 1]->dead) --k;
        if (k < 2 || v[k - 1]->op != Op::Ret) return false;
        const Inst* r = v[--k];
        while (k > 0 && v[k - 1]->dead) --k;
        if (!k || v[k - 1] != c || !(r->ops.empty() || (r->ops.size() == 1 && r->ops[0] == c))) return false;
        u32 n[3] = {};
        for (const Inst* o : c->ops) next_arg(is_fp(o->ty), n);
        return n[2] == 0;
    }
    void frame_facts() {
        if (facts_) return;
        facts_ = true;
        // Before analyze(): the registers it may use depend on this.
        Scratch<Vec<const Inst*>> calls;
        for (Inst* i : insts_of(f_)) {
            if (i->dead) continue;
            if (i->op == Op::Call) calls.push_back(i);
            else if (i->op == Op::Alloca) allocas_.push_back(i);
            else if (is_asm(i, AsmOp::ReturnAddr) || is_asm(i, AsmOp::FrameAddr)) reads_ra_ = true;
        }
        may_tail_ = allocas_.empty() && !f_.calls_setjmp && !reads_ra_;
        u32 n[3] = {};
        for (Ty t : f_.params) next_arg(is_fp(t), n);
        stack_params_ = n[2] > 0;
        has_call_ = any_of(calls, [&](const Inst* i) { return !tail_call(i); });
    }
    bool saves_ra() const { return has_call_ || reads_ra_; }
    bool stack_params() { return frame_facts(), stack_params_; }
    bool frame_can_move() { return frame_facts(), has_call_ && wrappable(); }
    bool wrappable() const { return opt_ && !stack_params_ && !reads_ra_ && !f_.calls_setjmp; }
    bool reads_frame(const Inst* i) const {
        return any_of(i->ops, [&](const Inst* o) {
            return o->op == Op::Alloca || (o != i && reads_operands(skip_[o->id]) && reads_frame(o));
        });
    }
    Vec<u8> frame_need_;
    void find_frame_need() {
        Vec<u8>& need = frame_need_;
        need.assign(f_.blocks.size(), 0);
        for (const Inst* i : call_insts_)
            if (!i->dead && i->op == Op::Call && !tail_call(i)) need[i->block->id] = 1;
        if (allocas_.empty()) return;
        for (Block* b : f_.blocks) {
            if (need[0]) return;
            if (!need[b->id])
                need[b->id] = any_of(b->insts, [&](const Inst* i) {
                    return !i->dead && i->op != Op::Phi && skip_[i->id] == Fold::None && (i->op == Op::Alloca || reads_frame(i));
                });
            for (Block* s : b->succs) {
                usize k = pred_index(s, b);
                // The address is made at the end of b. A block s before b counts too, one after b does not.
                for (const Inst* phi : s->phis())
                    if (phi->ops[k]->op == Op::Alloca) need[b->id] = 1, need[s->id] |= s->id < b->id;
            }
        }
    }
    // When the entry block needs the frame, the answer for the other blocks is left out: nobody reads it.
    Vec<u8> blocks_needing_frame(bool locations) {
        frame_facts();
        if (frame_need_.empty()) find_frame_need();
        usize nb = f_.blocks.size();
        Vec<u8> need = frame_need_;
        if (!locations || need[0]) return need;
        auto frame_loc = [&](i32 l) { return l != no_loc && (l < 0 || l == i32(RA) || rf_->preserved(l)); };
        auto slotless = [&](usize v) {
            if (v < remat_.size()) return remat_[v] == RematValue;
            i32 p = intervals_[v].parent;
            while (usize(p) >= remat_.size() && p >= 0) p = intervals_[p].parent;
            return p >= 0 && remat_[p] != 0;
        };
        Vec<i32> depth(nb + 1, 0);
        for (usize v = 0; v < intervals_.size(); ++v) {
            if (!frame_loc(loc_[v]) || (loc_[v] < 0 && !remat_.empty() && slotless(v))) continue;
            for (const LiveRange& r : intervals_[v].ranges) {
                usize first = usize(std::ranges::upper_bound(block_from_, r.from) - block_from_.begin());
                first = first ? first - 1 : 0;
                usize past = usize(std::ranges::lower_bound(block_from_, r.to) - block_from_.begin());
                if (first >= past) continue;
                if (first == 0) return need[0] = 1, need;
                ++depth[first], --depth[past];
            }
        }
        for (i32 k = 0, run = 0; k < i32(nb); ++k)
            if ((run += depth[k]) > 0) need[k] = 1;
        for (usize k = 0; k < call_saves_.size(); ++k)
            for (const CallSave& cs : call_saves_[k])
                if (!cs.konst) need[call_block_[k]] = 1;
        Vec<PMove> moves;
        for (Block* b : f_.blocks)
            for (Block* s : b->succs) {
                moves.clear();
                split_moves(b, s, moves);
                for (const Inst* phi : s->phis()) {
                    if (frame_loc(loc_[phi->id])) need[b->id] = 1;
                    if (b->succs.size() != 1) need[s->id] = 1;
                }
                if (!moves.empty()) need[edge_owner(b, s)->id] = 1;
            }
        for (usize b = 0; b < block_segs_.size(); ++b)
            if (!block_segs_[b].empty() || !pre_loads_[b].empty()) need[b] = 1;
        for (usize b = 0; b < entry_loads_.size(); ++b)
            if (!entry_loads_[b].empty()) need[b] = 1;
        return need;
    }
    Vec<u8> wrap_roots_, framed_blocks_, restore_at_;
    bool wrap_ = false, framed_ = false;
    void shrink_wrap() {
        framed_ = frame_;
        if (!frame_ || !wrappable()) return;
        Vec<u8> in;
        Vec<Block*> roots;
        bool def_slots = exchange(any_def_slot_, false);
        if (!wrap_regions(blocks_needing_frame(true), in, roots)) return void(any_def_slot_ = def_slots);
        wrap_ = true, framed_blocks_ = std::move(in);
        wrap_roots_.assign(f_.blocks.size(), 0), restore_at_.assign(f_.blocks.size(), 0);
        for (const Block* r : roots) wrap_roots_[r->id] = 1;
        for (auto [x, y] : exits_) restore_at_[edge_owner(x, y)->id] = 1;
    }

    static void strip_atomic(Inst* i) {
        i64 arg = asm_arg(i);
        AsmOp k = asm_kind(i);
        if (arg & asm_stripped || k < AsmOp::AtomicLoad || k > AsmOp::AtomicXor) return;
        usize n = k == AsmOp::AtomicLoad ? 2 : 3;
        i64 order = asm_acquire | asm_release | asm_full;
        if (i->ops.size() > n) {
            const Inst* o = i->ops[n];
            i64 s = o->op == Op::Const ? o->imm & 7 : 5, fail = o->op == Op::Const ? o->imm >> 3 & 7 : 5;
            auto acquires = [](i64 x) { return x != 0 && x != 3; };
            order = (acquires(s) || acquires(fail) ? asm_acquire : 0) | (s >= 3 || fail == 5 ? asm_release : 0);
            i->ops.pop_back();
        }
        if (k == AsmOp::AtomicLoad && !(order & asm_acquire)) arg |= asm_plain_access;
        if (k == AsmOp::AtomicStore && !(order & asm_release)) arg |= asm_plain_access;
        if (k != AsmOp::AtomicCas) i->ops.erase(i->ops.begin());
        i->imm = asm_imm(k, arg | order | asm_stripped);
    }
    // Ops for which the type of an operand says what the operand means.
    static bool reads_type(const Inst* u, const Inst* o) {
        switch (u->op) {
            case Op::Popcnt: case Op::Switch: case Op::Bitcast: return true;
            case Op::UIToF: return maybe_set(o->ops[0]) >> 31 != 0;
            case Op::Store: return u->ops[1] == o && u->mem == Ty::None;
            default: return false;
        }
    }
    // A sign extension of 32 bits is nothing here, and neither is a zero extension of a value that is not negative or the
    // truncation of one that is a sign-extended word.
    void drop_extensions() {
        uses_.build(f_);
        bool any = false;
        for (Inst* i : insts_of(f_)) {
            if (i->dead || !(i->op == Op::SExt || i->op == Op::ZExt || i->op == Op::Trunc)) continue;
            Inst* x = i->ops[0];
            if (i->op == Op::ZExt ? maybe_set(x) >> 31 != 0 : i->op == Op::Trunc && !fits_word(x)) continue;
            for (Inst* u : uses_[i->id])
                if (!reads_type(u, i))
                    for (usize k = 0; k < u->ops.size(); ++k)
                        if (u->ops[k] == i) set_operand(u, k, x), any = true;
        }
        if (any) eliminate_dead_code(f_), f_.cross_valid = false;
    }
    // A load of which only the low byte or half is read loads no more than that.
    void narrow_loads() {
        uses_.build(f_);
        auto part = [](const Inst* u, const Inst* l) -> Pair<Ty, bool> {
            if (u->ty != l->ty) return {Ty::None, false};
            if (u->op == Op::ZExt8 || (u->op == Op::And && u->ops[1]->is_const(0xFF))) return {Ty::I8, false};
            if (u->op == Op::ZExt16 || (u->op == Op::And && u->ops[1]->is_const(0xFFFF))) return {Ty::I16, false};
            return {u->op == Op::SExt8 ? Ty::I8 : u->op == Op::SExt16 ? Ty::I16 : Ty::None, true};
        };
        bool any = false;
        for (Inst* l : insts_of(f_)) {
            if (l->op != Op::Load || l->dead || !is_int_ty(l->mem) || uses_[l->id].empty()) continue;
            const auto first = part(uses_[l->id][0], l);
            if (first.first == Ty::None || ty_size(first.first) >= ty_size(l->mem)) continue;
            if (!std::ranges::all_of(uses_[l->id], [&](const Inst* u) { return part(u, l) == first; })) continue;
            l->mem = first.first, l->mem_signed = first.second;
            for (Inst* u : uses_[l->id])
                for (Inst* r : uses_[u->id])
                    for (usize k = 0; k < r->ops.size(); ++k)
                        if (r->ops[k] == u) set_operand(r, k, l), any = true;
        }
        if (any) eliminate_dead_code(f_), f_.cross_valid = false;
    }
    // The address of a local array that is indexed gets a register. That is not in the entry block when only later blocks
    // index: a way out before them then needs no frame.
    void sink_frame_addresses() {
        Block* entry = f_.blocks[0];
        bool any = false;
        uses_.build(f_);
        for (usize k = 0; k < entry->insts.size(); ++k) {
            Inst* a = entry->insts[k];
            if (a->op != Op::Alloca || a->dead) continue;
            auto indexes = [&](const Inst* u) { return u->op == Op::Add && u->ops[0] == a && u->ops[1] != a && !u->ops[1]->is_const(); };
            Block* top = nullptr;
            for (const Inst* u : uses_[a->id])
                if (indexes(u))
                    for (top = top ? top : u->block; !dom(top, u->block);) top = top->idom;
            while (top && top->loop_depth > 0 && top->idom) top = top->idom;
            if (!top || top == entry) continue;
            IRBuilder b = IRBuilder(f_).after_phis(top);
            Inst* zero = b.constant(Ty::I64, 0);
            Inst* at = b.make(Op::Add, Ty::I64, {a, zero});
            for (Inst* u : uses_[a->id])
                if (indexes(u)) set_operand(u, 0, at), any = true;
        }
        if (any) f_.cross_valid = false;
    }
    // A branch on (x < y) == 0 is one on x >= y.
    void branch_on_compares() {
        bool any = false;
        for (Block* b : f_.blocks) {
            Inst* t = b->terminator();
            while (t && t->op == Op::CondBr) {
                const Inst* c = t->ops[0];
                if ((c->op != Op::Eq && c->op != Op::Ne) || !c->ops[1]->is_const(0) || !is_int_compare(c->ops[0]->op)) break;
                Inst* x = c->ops[0];
                if (c->op == Op::Eq) x = IRBuilder(f_).before_terminator(b).cmp(inverted_compare(x->op), x->ops[0], x->ops[1]);
                set_operand(t, 0, x), any = true;
            }
        }
        if (any) eliminate_dead_code(f_), f_.cross_valid = false;
    }
    void prepare() {
        for (Inst* i : insts_of(f_))
            if (i->op == Op::Syscall && !i->dead) strip_atomic(i);
        expand_ovf(f_);
        if (optimized_ && form_switches(f_)) spread_dispatch(f_);
        remove_unreachable(f_);
        if (any_of(f_.blocks, [](const Block* b) { return !b->insts.empty() && b->insts[0]->op == Op::Phi; })) {
            remove_trivial_phis(f_);
            split_critical_edges(f_);
        }
        if (optimized_) {
            Vec<Block*> layout = f_.blocks;
            compute_rpo(f_);
            compute_dominators(f_);
            number_dominators(f_);
            compute_loop_depth(f_);
            f_.blocks = std::move(layout);
        }
        number_blocks(f_);
        place_call_hi_insts(f_);
        f_.cfg_changed();
        if (optimized_) {
            compute_block_freq(f_);
            freq_known_ = true;
            if (Parts(f_, mod_, [](const Inst* v) { return maybe_set(v); }).run()) eliminate_dead_code(f_), f_.cross_valid = false;
            if (NeededBits(f_).run()) eliminate_dead_code(f_), f_.cross_valid = false;
            if (Choices(f_).run()) eliminate_dead_code(f_), f_.cross_valid = false;
            drop_extensions();
            narrow_loads();
            branch_on_compares();
            if (walk_indices(f_)) eliminate_dead_code(f_), f_.cross_valid = false;
            sink_to_exits();
            walk_pointers();
            if (end_pointers(nullptr).run()) eliminate_dead_code(f_), f_.cross_valid = uses_fresh_ = false;
            simplify_steps();
            rebase_steps();
            refresh_uses();
            if (Products(f_, uses_).run()) f_.cross_valid = uses_fresh_ = false;
            split_far_offsets();
            sink_frame_addresses();
            place_constants();
        }
    }
    // An offset beyond the 12 bits of a load: its upper part is added first, once for all the fields around it.
    void split_far_offsets() {
        refresh_uses();
        struct Base {
            Inst *x;
            i64 high;
            usize readers = 0;
            Vec<Inst*> made = {};
        };
        Vec<Base> bases;
        auto far = [&](const Inst* i) {
            if (i->dead || i->op != Op::Add || i->ty != Ty::I64 || i->ops[1]->op != Op::Const || usize(i->id) + 1 >= uses_.start.size()) return false;
            const i64 off = i->ops[1]->imm;
            return !fits12(off) && off == i32(off) && i->ops[0]->op != Op::Alloca && !tls_global(i->ops[0])
                && any_of(uses_[i->id], [&](const Inst* u) { return mem_user(u, i); });
        };
        auto base_of = [&](const Inst* i) -> Base& {
            const i64 high = (i->ops[1]->imm + 0x800) & ~i64{0xFFF};
            auto b = std::ranges::find_if(bases, [&](const Base& y) { return y.x == i->ops[0] && y.high == high; });
            return b != bases.end() ? *b : bases.emplace_back(Base{i->ops[0], high});
        };
        for (const Inst* i : insts_of(f_))
            if (far(i)) ++base_of(i).readers;
        for (Block* b : f_.blocks)
            for (usize k = 0; k < b->insts.size(); ++k) {
                Inst* i = b->insts[k];
                if (!far(i)) continue;
                Base& base = base_of(i);
                if (base.x->op == Op::GlobalAddr && base.readers < 2) continue; // `lui` and the load reach it
                auto known = std::ranges::find_if(base.made, [&](const Inst* y) { return dom(y->block, b); });
                IRBuilder at = IRBuilder(f_).at(b, k);
                Inst* sum = known != base.made.end() ? *known : base.made.emplace_back(at.offset(base.x, base.high));
                set_operands(i, {sum, at.constant(Ty::I64, i->ops[1]->imm - base.high)});
            }
        if (!bases.empty()) f_.cross_valid = uses_fresh_ = false;
    }
    void place_constants() {
        if (f_.blocks.size() < 2) return;
        struct Use {
            Inst* user;
            u32 operand;
            i32 at, next;
        };
        // The uses that need the constant in a register, those of one constant linked in program order. Built from the end.
        Scratch<Vec<Use>> uses;
        Scratch<Vec<i32>> first_use;
        Scratch<Vec<Inst*>> cs;
        first_use.assign(usize(f_.next_id), -1);
        for (usize bi = f_.blocks.size(); bi-- > 0;) {
            const Vec<Inst*>& insts = f_.blocks[bi]->insts;
            for (usize at = insts.size(); at-- > 0;) {
                Inst* u = insts[at];
                if (rematerializable(u) && !u->dead) cs.push_back(u);
                for (usize k = u->ops.size(); k-- > 0;) {
                    const Inst* c = u->ops[k];
                    if (!rematerializable(c) || (c->op == Op::Const && imm_use(u, c))
                        || (c->op == Op::FConst && fp_bits(c->fimm, c->ty == Ty::F32) == 0 && stores_zero(u, c)))
                        continue;
                    uses.push_back({u, u32(k), i32(at), first_use[c->id]});
                    first_use[c->id] = i32(uses.size() - 1);
                }
            }
        }
        if (uses.empty()) return;
        usize nb = f_.blocks.size();
        struct Node {
            f32 below = 0;
            bool direct = false, on = false;
            i32 depth = 0, first = INT32_MAX;
            Inst* rep = nullptr;
        };
        Vec<Node> node(nb);
        Vec<Block*> work(1, f_.blocks[0]);
        while (!work.empty()) {
            Block* x = take_back(work);
            for (Block* c : x->dom_children()) node[c->id].depth = node[x->id].depth + 1, work.push_back(c);
        }
        struct New {
            Block* b;
            i32 at;
            Inst* c;
        };
        Vec<New> made;
        Vec<Block*> path;
        Vec<Use> sites;
        for (usize ci = cs.size(); ci-- > 0;) {
            const Inst* c = cs[ci];
            sites.clear(), path.clear();
            for (i32 k = first_use[c->id]; k >= 0; k = uses[k].next) sites.push_back(uses[k]);
            if (sites.empty()) continue;
            auto home = [](const Use& s) { return s.user->op == Op::Phi ? s.user->block->preds[s.operand] : s.user->block; };
            Block* top = home(sites[0]);
            for (const auto& s : sites)
                for (Block* b = home(s); b != top;) {
                    if (node[b->id].depth >= node[top->id].depth) b = b->idom;
                    else top = top->idom;
                }
            while (top->idom && top->loop_depth > 0) top = top->idom;
            for (const auto& s : sites) {
                Block* b = home(s);
                node[b->id].direct = true;
                if (s.user->op != Op::Phi) node[b->id].first = std::min(node[b->id].first, s.at);
                for (; !node[b->id].on; b = b->idom) {
                    node[b->id].on = true, path.push_back(b);
                    if (b == top) break;
                }
            }
            stable_sort(path, [&](const Block* x, const Block* y) {
                return node[x->id].depth > node[y->id].depth;
            });
            for (Block* b : path) {
                Node& n = node[b->id];
                if (n.direct || freq_of(f_, b).freq < n.below * 0.99f)
                    n.direct = true, n.below = freq_of(f_, b).freq;
                if (b != top) node[b->idom->id].below += n.below;
            }
            for (usize k = path.size(); k-- > 0;) {
                Block* b = path[k];
                Node& n = node[b->id];
                n.rep = b != top ? node[b->idom->id].rep : nullptr;
                if (n.rep || !n.direct) continue;
                Inst* d = f_.new_inst(c->op, c->ty);
                d->imm = c->imm, d->mem = c->mem;
                n.rep = d;
                usize p = std::min(b->insts.size() - 1, usize(n.first));
                while (p > 0 && b->insts[p - 1]->op == b->insts[p]->op
                       && (b->insts[p]->op == Op::Load || b->insts[p]->op == Op::Store))
                    --p;
                made.push_back({b, i32(p), d});
            }
            for (const auto& s : sites) set_operand(s.user, s.operand, node[home(s)->id].rep);
            for (Block* b : path) node[b->id] = {0, false, false, node[b->id].depth, INT32_MAX, nullptr};
        }
        if (made.empty()) return;
        stable_sort(made, [](const New& x, const New& y) {
            return x.b->id != y.b->id ? x.b->id < y.b->id : x.at > y.at;
        });
        for (const New& n : made) n.b->insert_at(usize(n.at), n.c);
        eliminate_dead_code(f_);
        f_.cross_valid = false;
    }

    // The bits that may be set in a value.
    static u64 maybe_set(const Inst* v, int depth = 0) {
        u64 all = wide(v->ty) ? ~u64{0} : 0xFFFFFFFFu;
        // A 32-bit operand of a 64-bit operation counts as the sign-extended word it is in its register.
        auto in = [&](usize k) {
            u64 m = maybe_set(v->ops[k], depth + 1);
            if (!wide(v->ty)) return m & all;
            return !wide(v->ops[k]->ty) && v->op != Op::ZExt && m >> 31 ? m | ~u64{0} << 32 : m;
        };
        if (v->op == Op::Const) return u64(v->imm) & all;
        if (depth > 5) return all;
        u32 k = v->ops.size() == 2 && v->ops[1]->op == Op::Const ? u32(v->ops[1]->imm) & (wide(v->ty) ? 63 : 31) : 64;
        switch (v->op) {
            case Op::And: return in(0) & in(1);
            case Op::SExt: return in(0) >> 31 ? all : in(0);
            case Op::Or:
            case Op::Xor: return in(0) | in(1);
            case Op::Sar:
                if (const u64 m = in(0); m >> (wide(v->ty) ? 63 : 31)) return all;
                [[fallthrough]];
            case Op::Shr: return k < 64 ? in(0) >> k : all;
            case Op::ZExt: return in(0);
            case Op::ZExt8: return in(0) & 0xFF;
            case Op::ZExt16: return in(0) & 0xFFFF;
            case Op::Trunc: return in(0) & all;
            case Op::Select: {
                const Inst* c = v->ops[0];
                u64 x = in(1), y = in(2);
                bool least = ((c->op == Op::Ult || c->op == Op::Ule) && c->ops[0] == v->ops[1] && same_value(c->ops[1], v->ops[2]))
                    || ((c->op == Op::Ugt || c->op == Op::Uge) && c->ops[0] == v->ops[2] && same_value(c->ops[1], v->ops[1]));
                if (!least) return x | y;
                u64 m = std::min(x, y);
                return m ? ~u64{0} >> std::countl_zero(m) & all : 0;
            }
            case Op::URem: return v->ops[1]->is_const() && v->ops[1]->imm > 0 ? ~u64{0} >> std::countl_zero(u64(v->ops[1]->imm)) & all : all;
            case Op::Shl: return k < 64 ? in(0) << k & all : all;
            case Op::Load:
                return v->mem != Ty::None && !v->mem_signed && !is_fp(v->mem) && ty_size(v->mem) < 8 ? all & ((u64{1} << 8 * ty_size(v->mem)) - 1) : all;
            case Op::Syscall:
                return is_asm(v, AsmOp::AtomicLoad) && (asm_arg(v) & 15) < 8 ? all & ((u64{1} << 8 * (asm_arg(v) & 15)) - 1) : all;
            default: return is_compare(v->op) ? 1 : all;
        }
    }
    // The value is a sign-extended word.
    static bool fits_word(const Inst* v, int depth = 0) {
        if (!wide(v->ty) || maybe_set(v) >> 31 == 0) return true;
        switch (v->op) {
            case Op::SExt: case Op::SExt8: case Op::SExt16: return true;
            case Op::Const: return v->imm == i64(i32(v->imm));
            case Op::Load: return !is_fp(v->mem) && v->mem != Ty::None && ty_size(v->mem) <= 4 && v->mem_signed;
            case Op::Sar: return v->ops[1]->op == Op::Const && ((v->ops[1]->imm & 63) >= 32 || (depth < 4 && fits_word(v->ops[0], depth + 1)));
            case Op::And: case Op::Or: case Op::Xor: return depth < 4 && fits_word(v->ops[0], depth + 1) && fits_word(v->ops[1], depth + 1);
            default: return false;
        }
    }

    // The reader has a place for the constant: it needs no register.
    bool imm_use(const Inst* u, const Inst* c) const {
        i64 v = imm_of(c);
        bool second = u->ops.size() > 1 && u->ops[1] == c && u->ops[0] != c;
        if (v == 0 && u->op != Op::Add && !is_vec_ty(u->ty)) return true;
        switch (u->op) {
            case Op::Phi:
            case Op::Call:
            case Op::Ret: return true;
            case Op::Add: return fits12(v) || sums_global(u);
            case Op::Sub: return second && v != -2048 && fits12(v);
            case Op::And: return fits12(v) || std::has_single_bit(~u64(v)) || zero_extends(v) || (low_ones(v) && !u->block->loop_depth);
            case Op::Or:
            case Op::Xor: return fits12(v) || std::has_single_bit(u64(v));
            case Op::Mul: return second && wide(u->ty) && one_shift_add(v);
            case Op::Shl:
            case Op::Shr:
            case Op::Sar:
            case Op::Rotl: return second;
            case Op::Eq:
            case Op::Ne: return second && v != -2048 && fits12(v) && !branches(u);
            case Op::Slt:
            case Op::Sge:
            case Op::Ult:
            case Op::Uge: return second && fits12(v) && (!branches(u) || (v == 1 && u->op != Op::Ult && u->op != Op::Uge));
            case Op::Sle:
            case Op::Sgt: return second && fits12(v + 1) && (!branches(u) || v == -1);
            case Op::Ule:
            case Op::Ugt: return second && fits12(v + 1) && v != -1 && !branches(u);
            default: return false;
        }
    }
    // Most 16-bit instructions reach only s0, s1 and a0 to a5. How often a value is in one that would be short with them.
    Vec<f32> short_gain_, hint_cost_;
    void short_registers(RegAllocConfig& cfg) {
        const usize n = usize(f_.next_id);
        short_gain_.assign(n, 0), hint_cost_.assign(n, 0);
        for (const Block* b : f_.blocks) {
            const f32 w = weight_of(b);
            const auto gain = [&](std::initializer_list<const Inst*> vs) {
                for (const Inst* v : vs) short_gain_[v->id] += w / f32(vs.size());
            };
            for (const Inst* i : b->insts) {
                if (i->dead || skip_[i->id] == Fold::Remat) continue;
                const Inst* x = i->ops.empty() ? nullptr : i->ops[0];
                const Inst* y = i->ops.size() > 1 ? i->ops[1] : nullptr;
                const i64 k = y && y->op == Op::Const ? imm_of(y) : -1;
                const f32 move = 3 * w; // what a move costs beside the two bytes that a short instruction saves
                switch (i->op) {
                    case Op::Load:
                    case Op::Store: {
                        const i64 off = skip_[x->id] == Fold::Address ? imm_of(x->ops[1]) : 0;
                        const Inst* base = skip_[x->id] == Fold::Address ? x->ops[0] : x;
                        const i64 size = i64(ty_size(i->mem)), end = size == 1 ? 4 : size == 2 ? 4 : 32 * size;
                        if (base->op == Op::Alloca || base->op == Op::GlobalAddr || off < 0 || off >= end || off % size) break;
                        const Inst* value = i->op == Op::Load ? i : y;
                        if (is_fp(value->ty)) gain({base});
                        else if (value->op != Op::Const) gain({base, value});
                        break;
                    }
                    case Op::And: case Op::Or: case Op::Xor: case Op::Sub: case Op::Mul:
                        if (y->op != Op::Const) gain({i, x, y});
                        else if (i->op == Op::And && (k == 255 || (k >= -32 && k < 32))) gain({i, x});
                        break;
                    case Op::Add:
                        if (i->ty == Ty::I32 && y->op != Op::Const) gain({i, x, y});
                        break;
                    case Op::Shr: case Op::Sar:
                        if (wide(i->ty) && y->op == Op::Const) gain({i, x});
                        break;
                    case Op::SExt8: case Op::SExt16: case Op::ZExt8: case Op::ZExt16: gain({i, x}); break;
                    case Op::CondBr:
                        if (skip_[x->id] != Fold::Fused) gain({x});
                        else if ((x->op == Op::Eq || x->op == Op::Ne) && x->ops[1]->is_const(0)) gain({x->ops[0]});
                        break;
                    case Op::Call: hint_cost_[i->id] += move; [[fallthrough]];
                    case Op::Ret:
                        for (const Inst* o : i->ops) hint_cost_[o->id] += move;
                        break;
                    case Op::Arg: hint_cost_[i->id] += move; break;
                    default: break;
                }
            }
        }
        cfg.short_regs = RegMask{0xFF} << 8;
        cfg.short_gain = &short_gain_, cfg.hint_cost = &hint_cost_;
    }
    static bool stores_zero(const Inst* u, const Inst* c) { return u->op == Op::Store && u->ops[1] == c; }
    bool branches(const Inst* c) const {
        return std::ranges::all_of(uses_[c->id], [](const Inst* u) { return u->op == Op::CondBr; });
    }
    static bool low_ones(i64 v) { return v > 0 && std::has_single_bit(u64(v) + 1); }
    static bool zero_extends(i64 v) { return v == 0xFFFF || v == 0xFFFFFFFF; }
    // A global and an offset that no load has a place for are one address, made in two instructions.
    bool sums_global(const Inst* u) const {
        const Inst *g = u->ops[0], *k = u->ops[1];
        return optimized_ && u->op == Op::Add && u->ty == Ty::I64 && g->op == Op::GlobalAddr && g->imm >= 0 && !tls_global(g) && k->op == Op::Const
            && !fits12(k->imm) && k->imm == i32(k->imm);
    }
    bool tls_global(const Inst* g) const { return g->op == Op::GlobalAddr && g->imm >= 0 && mod_.globals[g->imm].tls; }
    static bool cond_reader(const Inst* u, const Inst* i) {
        return u->op == Op::CondBr || (u->op == Op::Select && u->ops[0] == i && u->ops[1] != i && u->ops[2] != i);
    }
    static bool mem_user(const Inst* u, const Inst* a) {
        return (u->op == Op::Load || (u->op == Op::Store && u->ops[1] != a) || (plain_access(u) && (u->ops.size() == 1 || u->ops[1] != a)))
            && u->ops[0] == a;
    }
    // What LoopSteps asks.
    static constexpr bool index_registers = false, steps_to_end = true;
    static constexpr usize most_latches = 3;
    // Whether the counter `i` of the loop at `h` is only there for the end of it when `gone` have gone.
    bool only_ends(Block* h, const Inst* i, const Vec<Inst*>& gone) {
        return end_pointers(&uses_).only_ends(h, i, [&](const Inst* u) { return contains(gone, u); });
    }
    EndPointers end_pointers(const UseLists* uses) {
        return {f_, [](const Inst* v) { return maybe_set(v); }, [](const Inst* v) { return fits_word(v); }, uses};
    }
    static constexpr i64 line_reach = 2000;
    static bool reaches(i64 off, u32) { return fits12(off); }
    static bool step_ok(i64 step) { return fits12(step); }
    static u32 access_log2(const Inst*) { return 0; }
    static bool merges(const Inst* v, const auto& users) { // sh1add to sh3add
        return v->op == Op::Shl && wide(v->ty) && v->ops[1]->op == Op::Const && u64(v->ops[1]->imm) - 1 < 3
            && std::ranges::all_of(users, [](const Inst* u) { return u->op == Op::Add; });
    }
    static bool plain_access(const Inst* u) {
        return (is_asm(u, AsmOp::AtomicLoad) || is_asm(u, AsmOp::AtomicStore)) && (asm_arg(u) & asm_plain_access);
    }
    void analyze() {
        usize n = usize(f_.next_id);
        skip_.assign(n, Fold::None);
        page_only_.assign(n, false);
        uses_.build(f_);
        alloca_off_.assign(n, 0);
        auto indexed = [&](const Inst* a) {
            return optimized_ && any_of(uses_[a->id], [&](const Inst* u) {
                return u->op == Op::Add && u->ty == Ty::I64 && u->ops[0] == a && u->ops[1] != a && u->ops[1]->op != Op::Const;
            });
        };
        auto made_in_place = [&](const Inst* i) {
            return (i->op == Op::Alloca && !indexed(i)) || !i->block || (!optimized_ && rematerializable(i));
        };
        auto fold_reader = [&](Inst* i, Fold k) {
            skip_[i->id] = k;
            for (const Inst* o : i->ops)
                if (o->block && o->block != i->block) f_.cross_valid = false;
            for (const Inst* u : uses_[i->id])
                if (u->block != i->block) f_.cross_valid = false;
        };
        for (Block* b : f_.blocks)
            for (Inst* i : b->insts) {
                if (optimized_ && rematerializable(i)) materials_.push_back(i);
                if (i->dead) continue;
                auto users = uses_[i->id];
                for (Inst* o : i->ops)
                    if (skip_[o->id] != Fold::Remat && made_in_place(o)) skip_[o->id] = Fold::Remat;
                if (made_in_place(i) || (i->op == Op::Const && std::ranges::all_of(users, [&](Inst* u) { return imm_use(u, i); }))
                    || (i->op == Op::FConst && fp_bits(i->fimm, i->ty == Ty::F32) == 0 && std::ranges::all_of(users, [&](Inst* u) { return stores_zero(u, i); }))) {
                    skip_[i->id] = Fold::Remat;
                } else if (is_compare(i->op) && !users.empty()
                           && (users.size() == 1 || ((i->op == Op::Eq || i->op == Op::Ne) && i->ops[1]->is_const(0)))
                           && std::ranges::all_of(users, [&](Inst* u) { return u->block == b && cond_reader(u, i); })) {
                    fold_reader(i, Fold::Fused);
                }
            }
        for (Block* b : f_.blocks)
            for (Inst* i : b->insts)
                if (!i->dead && skip_[i->id] == Fold::None) fold(i, fold_reader);
        compute_positions();
        build_intervals(compute_live_out());
    }
    // In program order, so the operands of `i` are decided.
    template <class FoldReader>
    void fold(Inst* i, FoldReader& fold_reader) {
        auto users = uses_[i->id];
        if (users.empty()) return;
        auto plain = [&](const Inst* o) { return skip_[o->id] == Fold::None || skip_[o->id] == Fold::Remat || skip_[o->id] == Fold::Low; };
        auto near = [&](const Inst* u) { return u->block == i->block || optimized_; };
        Inst* x = i->ops.empty() ? nullptr : i->ops[0];
        switch (i->op) {
            case Op::Add: {
                if (skip_[x->id] == Fold::Page) {
                    if (uses_[x->id].size() == 1 && offsets_global(i, x)) fold_reader(i, Fold::Address);
                    return; // else the sum has a register of its own
                }
                if (i->ty != Ty::I64 || x == i->ops[1] || i->ops[1]->op != Op::Const || !fits12(i->ops[1]->imm)) return;
                if (skip_[x->id] != Fold::None && x->op != Op::Alloca) return;
                if (std::ranges::all_of(users, [&](Inst* u) { return near(u) && mem_user(u, i); })) fold_reader(i, Fold::Address);
                return;
            }
            case Op::GlobalAddr: {
                if (!optimized_ || i->imm < 0 || (tls_global(i) && !near_tls())) return;
                if (tls_global(i) ? std::ranges::all_of(users, [&](Inst* u) { return near(u) && mem_user(u, i); })
                                  : users.size() == 1 && users[0]->block == i->block && (mem_user(users[0], i) || offsets_global(users[0], i)))
                    skip_[i->id] = Fold::Page;
                else if (!tls_global(i) && std::ranges::all_of(users, [&](Inst* u) { return sums_global(u); })) skip_[i->id] = Fold::Page;
                else if (!tls_global(i) && !target_os_bare) page_only_[i->id] = std::ranges::all_of(users, [&](Inst* u) { return mem_user(u, i); });
                return;
            }
            case Op::Trunc:
                if (skip_[x->id] == Fold::None && std::ranges::all_of(users, [&](Inst* u) { return u->block == i->block && low_reader(u, i); }))
                    fold_reader(i, Fold::Low);
                return;
            case Op::Shl:
                if (wide(i->ty) && i->ops[1]->op == Op::Const && u64(i->ops[1]->imm) - 1 < 3 && optimized_ && users.size() <= 8
                    && (plain(x) || (x->op == Op::ZExt && skip_[x->id] == Fold::Operand))
                    && std::ranges::all_of(users, [&](Inst* u) { return adds(u, i); }))
                    fold_reader(i, Fold::Operand);
                return;
            case Op::ZExt:
                if (users.size() <= 8 && plain(x) && std::ranges::all_of(users, [&](Inst* u) {
                        return u->block == i->block && (adds(u, i) || (u->op == Op::Shl && u->ops[0] == i && u->ops[1]->op == Op::Const));
                    }))
                    fold_reader(i, Fold::Operand);
                return;
            case Op::Shr:
            case Op::Sar:
                if (optimized_ && users.size() == 1 && users[0]->block == i->block && users[0]->op == Op::And && users[0]->ty == i->ty
                    && users[0]->ops[0] == i && users[0]->ops[1]->is_const(1) && plain(x) && plain(i->ops[1])
                    && (wide(i->ty) || (i->ty == Ty::I32 && i->ops[1]->op == Op::Const)))
                    fold_reader(i, Fold::Operand);
                return;
            case Op::Not:
                if (users.size() == 1 && users[0]->block == i->block && plain(x)
                    && (users[0]->op == Op::And || users[0]->op == Op::Or || users[0]->op == Op::Xor) && takes(users[0], i))
                    fold_reader(i, Fold::Operand);
                return;
            case Op::FNeg:
                if (users.size() == 1 && users[0]->block == i->block && users[0]->op == Op::FFma && plain(x)) fold_reader(i, Fold::Operand);
                return;
            default: return;
        }
    }
    // `u` reads `i` once, and its other operand is a value in a register.
    bool takes(const Inst* u, const Inst* i) const {
        const Inst* o = u->ops[u->ops[0] == i];
        return o != i && o->op != Op::Const && (skip_[o->id] == Fold::None || skip_[o->id] == Fold::Remat);
    }
    bool adds(const Inst* u, const Inst* i) const { return u->op == Op::Add && wide(u->ty) && skip_[u->id] == Fold::None && takes(u, i); }
    bool offsets_global(const Inst* u, const Inst* g) const {
        return u->op == Op::Add && u->ops[0] == g && u->ops[1]->op == Op::Const && uses_[u->id].size() == 1 && uses_[u->id][0]->block == u->block
            && mem_user(uses_[u->id][0], u);
    }
    static bool low_reader(const Inst* u, const Inst* t) {
        switch (u->op) {
            case Op::Store: return u->ops[1] == t && u->ops[0] != t && !is_fp(u->mem) && (u->mem == Ty::None || ty_size(u->mem) <= 4);
            case Op::ZExt: case Op::SExt8: case Op::SExt16: case Op::ZExt8: case Op::ZExt16: case Op::SIToF: case Op::UIToF: return true;
            case Op::Add: case Op::Sub: case Op::Mul: case Op::SDiv: case Op::UDiv: case Op::SRem: case Op::URem: case Op::Shl: case Op::Shr:
            case Op::Sar: case Op::Rotl: case Op::Neg: case Op::Clz: case Op::Ctz: case Op::Bswap: return u->ty == Ty::I32;
            default: return false;
        }
    }

    void layout_frame() {
        u64 out_area = 0;
        frame_facts();
        for (const Inst* i : call_insts_) {
            if (i->dead || i->op != Op::Call) continue;
            u32 n[3] = {};
            for (const Inst* o : i->ops) next_arg(is_fp(o->ty), n);
            out_area = max<u64>(out_area, 8 * n[2]);
        }
        if (saves_ra()) used_mask_ |= RegMask{1} << RA;
        for (i32 r = 0; r < 64; ++r)
            if (used_mask_ >> r & 1 && (r == i32(RA) || rf_->preserved(r))) saved_.push_back(r);
        spill_off_ = i64(out_area);
        u64 off = out_area + 8 * u64(n_spills_);
        // The small ones first: 12 bits reach 2 KB.
        std::ranges::stable_sort(allocas_, {}, [](const Inst* i) { return i->imm; });
        for (const Inst* i : allocas_) {
            u64 al = max<u64>(i->align(), 8);
            off = (off + al - 1) & ~(al - 1);
            alloca_off_[i->id] = i64(off);
            off += max<u64>(u64(i->imm), 1);
        }
        if (off >= u64{1} << 31) fatal("stack frame of '{}' exceeds 2 GiB", codegen_fn);
        upper_ = (8 * saved_.size() + 15) & ~u64{15};
        lower_ = (off + 15) & ~u64{15};
        frame_ = lower_ + upper_ > 0;
    }
    void move_sp(i64 n) {
        if (fits12(n)) return a_.ins(addi(SP, SP, i32(n)));
        a_.li(S2, n);
        a_.ins(alu(Alu::Add, false, SP, SP, S2));
    }
    void add_off(u32 rd, u32 base, i64 off) {
        if (fits12(off)) return a_.ins(addi(rd, base, i32(off)));
        a_.li(S2, off);
        a_.ins(alu(Alu::Add, false, rd, base, S2));
    }
    void save_regs(bool load, i32 at) {
        for (i32 r : saved_) {
            u32 k = u32(r >= V ? r - V : r);
            a_.ins(r >= V ? (load ? fload(3, k, SP, at) : fstore(3, k, SP, at)) : load ? RV64::load(3, true, k, SP, at) : RV64::store(3, k, SP, at));
            at += 8;
        }
    }
    bool one_step() const { return lower_ + upper_ < 2048; }
    void prologue() {
        if (!frame_) return;
        if (one_step()) return move_sp(-i64(lower_ + upper_)), save_regs(false, i32(lower_));
        if (upper_) move_sp(-i64(upper_)), save_regs(false, 0);
        if (lower_) move_sp(-i64(lower_));
    }
    void epilogue(bool ret_too = true) {
        if (framed_ && one_step()) {
            save_regs(true, i32(lower_));
            move_sp(i64(lower_ + upper_));
        } else if (framed_) {
            if (lower_) move_sp(i64(lower_));
            if (upper_) save_regs(true, 0), move_sp(i64(upper_));
        }
        if (ret_too) a_.ins(ret());
    }

    static i32 result_reg(const Inst* first, const Inst* second) {
        i32 a0 = i32(A0);
        if (!second) return is_fp(first->ty) ? V + a0 : a0;
        return (is_fp(second->ty) ? V : 0) + a0 + (is_fp(first->ty) == is_fp(second->ty));
    }
    Inst* next_inst(const Inst* i) const {
        const Vec<Inst*>& v = i->block->insts;
        if (at_ >= v.size() || v[at_] != i) fatal("internal: rv64: next_inst of an instruction not being emitted");
        auto at = v.begin() + at_ + 1;
        while (at != v.end() && (*at)->dead) ++at;
        return at == v.end() ? nullptr : *at;
    }
    static bool is_slot(i32 l) { return l < 0 && l != no_loc; }
    i64 slot_off(i32 l) const { return spill_off_ + 8 * (-1 - l); }
    i32 loc_of(const Inst* v) const { return skip_[v->id] == Fold::Remat ? no_loc : loc_[v->id]; }

    // One access of memory; `lo`: 0, or the relocation that fills the offset in.
    struct Access {
        bool load, sign, fp;
        u32 size, r;
    };
    u32 word_of(const Access& m, u32 base, i32 off) {
        if (m.fp) return m.load ? fload(m.size, m.r, base, off) : fstore(m.size, m.r, base, off);
        return m.load ? RV64::load(m.size, m.sign, m.r, base, off) : RV64::store(m.size, m.r, base, off);
    }
    void mem_access(const Access& m, u32 base, i64 off) {
        if (fits12(off)) return a_.ins(word_of(m, base, i32(off)));
        i64 lo = i64(u64(off) << 52) >> 52;
        a_.li(S2, off - lo);
        a_.ins(alu(Alu::Add, false, S2, S2, base));
        a_.ins(word_of(m, S2, i32(lo)));
    }
    void slot_access(bool load, bool fp, u32 r, i32 slot) { mem_access({load, true, fp, 3, r}, SP, slot_off(slot)); }

    // Thread-local data lies below the thread pointer; most programs have less than 2 KB of it.
    static bool near_tls() { return tls_bound <= 2048; }
    void remat(const Inst* v, u32 r) {
        if (page_only_[v->id]) {
            out_.data.push_back({u32(a_.pos()), i32(v->imm), 0, false, RelocKind::RvHi20});
            return a_.ins(lui(r, 0));
        }
        switch (v->op) {
            case Op::Alloca: return add_off(r, SP, alloca_off_[v->id]);
            case Op::Const: return constant(r, imm_of(v));
            case Op::FConst: return constant(r, i64(fp_bits(v->fimm, v->ty == Ty::F32)));
            case Op::StrAddr: return out_.addr(r, i32(v->imm), 0, true);
            case Op::GlobalAddr:
                if (!tls_global(v)) return out_.addr(r, i32(v->imm), 0, false);
                if (!near_tls()) {
                    out_.data.push_back({u32(a_.pos()), i32(v->imm), 0, false, RelocKind::RvTpHi20});
                    a_.ins(lui(r, 0));
                    a_.ins(alu(Alu::Add, false, r, r, TP));
                }
                out_.data.push_back({u32(a_.pos()), i32(v->imm), 0, false, RelocKind::RvTpLo12});
                return a_.ins(addi(r, near_tls() ? TP : r, 0));
            default: fatal("internal: rv64: {} is not made in place (in {})", op_name(v->op), codegen_fn);
        }
    }
    // The register with v's value: its own, or `scratch` after an instruction that brings it there.
    u32 R(const Inst* v, u32 scratch) {
        if (skip_[v->id] == Fold::Low) v = v->ops[0];
        if (v->op == Op::Const && imm_of(v) == 0) return ZERO;
        if (skip_[v->id] == Fold::Remat) {
            remat(v, scratch);
            return scratch;
        }
        i32 l = loc_[v->id];
        if (l >= V) {
            a_.ins(fmv_to_int(1, scratch, u32(l - V)));
            return scratch;
        }
        if (l >= 0) return u32(l);
        if (!is_slot(l)) fatal("internal: rv64: value {} ({}) has no location in {}", v->id, op_name(v->op), codegen_fn);
        slot_access(true, false, scratch, l);
        return scratch;
    }
    u32 F(const Inst* v, u32 scratch) {
        i32 l = loc_of(v);
        if (l >= V) return u32(l - V);
        if (is_slot(l)) slot_access(true, true, scratch, l);
        else if (v->op == Op::FConst) fp_const(v, scratch);
        else a_.ins(fmv_from_int(dbl_of(v->ty), scratch, R(v, S2)));
        return scratch;
    }
    u32 D(const Inst* i, u32 scratch) const {
        i32 l = loc_[i->id];
        return l >= V ? u32(l - V) : l >= 0 ? u32(l) : scratch;
    }
    void done(const Inst* i, u32 r) {
        if (is_slot(loc_[i->id])) slot_access(false, is_fp(i->ty), r, loc_[i->id]);
    }
    bool live(const Inst* i) const { return loc_[i->id] != no_loc; }
    void copy(u32 d, u32 r) {
        if (d != r) a_.ins(mv(d, r));
    }
    // The upper half of the address of a constant in memory goes to `high`; the answer is the lower half's relocation, still to be used.
    void pool(i64 bits, bool eight, u32 high, u32 load) {
        i32 g = pool_constant(mod_, f_, reinterpret_cast<const u8*>(&bits), eight ? 8 : 4);
        out_.data.push_back({u32(a_.pos()), g, 0, false, RelocKind::RvHi20});
        a_.ins(lui(high, 0));
        out_.data.push_back({u32(a_.pos()), g, 0, false, RelocKind::RvLo12});
        a_.ins(load);
    }
    // More than three instructions that wait for each other take longer than a load.
    void constant(u32 r, i64 v) {
        if (!optimized_ || Asm::li_length(v) <= 3) return a_.li(r, v);
        pool(v, true, r, RV64::load(3, true, r, r, 0));
    }
    // From memory even 0.0: a move from an integer register takes the float unit as long as an addition, a load does not.
    void fp_const(const Inst* v, u32 d) {
        bool dbl = v->ty != Ty::F32;
        i64 bits = i64(fp_bits(v->fimm, !dbl));
        pool(dbl ? bits : i32(bits), dbl, S2, fload(dbl ? 3 : 2, d, S2, 0));
    }

    void move(i32 dst, i32 src, const Inst* val) {
        if (dst == src || dst == no_loc) return;
        if (dst >= 0) {
            u32 d = u32(dst >= V ? dst - V : dst), s = u32(src >= V ? src - V : src);
            if (is_slot(src)) slot_access(true, dst >= V, d, src);
            else if (src == no_loc && dst >= V) fp_const(val, d);
            else if (src == no_loc) remat(val, d);
            else if (dst >= V && src >= V) a_.ins(fmv(d, s));
            else if (dst >= V) a_.ins(fmv_from_int(val->ty != Ty::F32, d, s));
            else if (src >= V) a_.ins(fmv_to_int(val->ty != Ty::F32, d, s));
            else a_.ins(mv(d, s));
            return;
        }
        if (src == no_loc && val->op == Op::FConst) fp_const(val, FS1), src = V + i32(FS1);
        if (src >= V) return slot_access(false, true, u32(src - V), dst);
        u32 r = src >= 0 ? u32(src) : S1;
        if (is_slot(src)) slot_access(true, false, S1, src);
        else if (src == no_loc && val->op == Op::Const && !imm_of(val)) r = ZERO;
        else if (src == no_loc) remat(val, S1);
        slot_access(false, false, r, dst);
    }
    void parallel(Vec<PMove>& moves) {
        sequence_moves(
            moves, [&](const PMove& m) { move(m.dst, m.src, m.val); },
            [&](Vec<PMove>& ms) {
                i32 park = is_fp(ms[0].val->ty) ? V + i32(FS0) : i32(S0);
                move(park, ms[0].src, ms[0].val);
                redirect(ms, ms[0].src, park);
            });
    }
    void edge_moves(Block* p, Block* s, bool from_p) {
        Vec<PMove> moves;
        plan_moves(p, s, moves);
        for (PMove& m : moves)
            if (from_p && is_slot(m.src) && skip_[m.val->id] == Fold::None && loc_[m.val->id] >= 0) m.src = loc_[m.val->id];
        if (from_p && !early_.empty())
            for (const PMove& e : early_[p->id]) erase_if(moves, [&](const PMove& m) { return m.dst == e.dst; });
        parallel(moves);
    }
    // The branch at the end of a loop often waits for the same load as the step to the next element. A branch has only the first ALU,
    // and what comes right behind it gets the other one. So moves that wait for nothing go before the branch, if the way out
    // does not read what they overwrite.
    Vec<Vec<PMove>> early_; // by the block that they are taken from, which goes back to the start and does nothing else
    void find_early_moves() {
        early_.clear();
        if (!opt_ || !block_segs_.empty()) return;
        early_.resize(f_.blocks.size());
        for (Block* b : order_) {
            const Inst* t = b->terminator();
            if (t->op != Op::CondBr || !b->loop_depth) continue;
            Block *back = b->succs[0], *out = b->succs[1];
            if (block_freq(back) < block_freq(out)) std::swap(back, out);
            if (back->insts.size() != 1 || back->insts[0]->op != Op::Br || back->preds.size() != 1 || out->insts[0]->op == Op::Phi) continue;
            Block* head = back->succs[0];
            if (!dom(head, b)) continue;
            Vec<PMove> moves, others;
            plan_moves(back, head, moves);
            split_moves(b, back, others);
            if (!others.empty()) continue;
            split_moves(b, out, others);
            RegSet read;
            for (const PMove& m : others) read.add(m.src);
            for_each_live_in(out, [&](usize v) { read.add(loc_[v]), read.add(loc_at(i32(v), out)), read.add(loc_at(i32(v), b)); });
            tested(t->ops[0], b, read);
            const auto old = [&](const Inst* v) { return dom(v->block, head) && (v->block != head || v->op == Op::Phi); };
            Vec<PMove>& early = early_[back->id];
            for (const PMove& m : moves) {
                const bool plain = m.dst >= 0 && m.dst < V && m.src >= 0 && m.src < V;
                if (plain && old(m.val) && !read.has(m.dst)) early.push_back(m);
                else read.add(m.src);
            }
            for (usize n = 0; n != early.size();) { // what stays may read what a move would overwrite
                n = early.size();
                erase_if(early, [&](const PMove& m) { return read.has(m.dst) && (read.add(m.src), true); });
            }
        }
    }
    struct RegSet {
        u64 bits = 0;
        void add(i32 r) {
            if (r >= 0 && r < V) bits |= u64(1) << r;
        }
        [[nodiscard]] bool has(i32 r) const { return bits >> r & 1; }
    };
    void tested(const Inst* v, Block* b, RegSet& read) {
        read.add(loc_[v->id]), read.add(loc_at(v->id, b));
        if (skip_[v->id] != Fold::None && skip_[v->id] != Fold::Remat)
            for (const Inst* o : v->ops) tested(o, b, read);
    }
    i32 loc_out(const Inst* v, Block* b) const {
        i32 l = any_split_ ? loc_at(v->id, b) : loc_[v->id];
        if (remat_[v->id]) return l >= 0 ? l : no_loc;
        return skip_[v->id] == Fold::Remat ? no_loc : l;
    }
    void plan_moves(Block* p, Block* s, Vec<PMove>& moves) {
        split_moves(p, s, moves);
        if (s->insts.empty() || s->insts[0]->op != Op::Phi) return;
        usize k = pred_index(s, p);
        if (k == SIZE_MAX) return;
        for (Inst* phi : s->phis()) {
            if (phi->dead) continue;
            i32 dst = any_split_ ? loc_at(phi->id, s) : loc_[phi->id], src = loc_out(phi->ops[k], p);
            if (dst != no_loc && src != dst) moves.push_back({dst, src, phi->ops[k]});
        }
    }

    void branch_to(Block* to, u32 word, Fix::Kind kind) {
        fixes_.push_back({a_.pos(), fwd_[to->id]->id, kind});
        a_.ins(word);
    }
    static bool moves_at_entry(const Block* b) { return b->preds.size() == 1 && b->preds[0]->succs.size() > 1; }
    Vec<Block*> fwd_;
    void find_forwarders() {
        usize nb = f_.blocks.size();
        auto empty = [&](Block* b) {
            if (b->id == 0 || b->insts.size() != 1 || b->insts[0]->op != Op::Br) return false;
            if (wrap_ && (wrap_roots_[b->id] || restore_at_[b->id])) return false;
            if (!pre_loads_.empty() && !pre_loads_[b->id].empty()) return false;
            if (!entry_loads_.empty() && !entry_loads_[b->id].empty()) return false;
            Vec<PMove> moves;
            plan_moves(b, b->succs[0], moves);
            if (moves_at_entry(b)) split_moves(b->preds[0], b, moves);
            return moves.empty();
        };
        fwd_.assign(nb, nullptr);
        Vec<u8> kept(nb, 0);
        for (Block* b : f_.blocks) {
            Block* t = b;
            usize steps = 0;
            while (empty(t) && !kept[t->id] && steps++ <= nb) t = t->succs[0];
            if (steps > nb) t = b, kept[b->id] = 1;
            fwd_[b->id] = t;
        }
    }
    bool forwards(const Block* b) const { return fwd_[b->id] != b; }
    // The blocks in the order their code has, and the place of each in it.
    Vec<Block*> order_;
    Vec<i32> place_;
    // The way back to the start of a loop often is a block with moves only. In front of that start it needs no jump there,
    // and the entry of the loop jumps over it once.
    void order_blocks() {
        order_.clear();
        for (Block* b : f_.blocks)
            if (!forwards(b)) order_.push_back(b);
        if (opt_)
            for (usize k = 1; k < order_.size(); ++k) {
                Block *s = order_[k], *p = order_[k - 1];
                if (s->insts.size() != 1 || s->insts[0]->op != Op::Br || s->preds.size() != 1 || s->preds[0]->succs.size() != 2 || s->preds[0] != p)
                    continue;
                usize to = 1; // not before the entry block
                while (to < k && order_[to] != fwd_[s->succs[0]->id]) ++to;
                if (to < k && block_freq(s) > block_freq(order_[to - 1])) std::rotate(order_.begin() + to, order_.begin() + k, order_.begin() + k + 1);
            }
        if (opt_) { // The moves on a way out that is seldom taken go to the end, so that the usual way has no jump over them.
            Vec<Block*> kept, rare;
            for (usize k = 0; k < order_.size(); ++k) {
                Block* s = order_[k];
                const Block* p = k && k + 1 < order_.size() && s->insts.size() == 1 && s->insts[0]->op == Op::Br && s->preds.size() == 1 ? s->preds[0] : nullptr;
                const bool between = p && p == order_[k - 1] && p->succs.size() == 2 && fwd_[p->succs[p->succs[0] == s]->id] == order_[k + 1];
                (between && block_freq(s) < 0.5f * block_freq(order_[k + 1]) && fwd_[s->succs[0]->id] != order_[k + 1] ? rare : kept).push_back(s);
            }
            kept.insert(kept.end(), rare.begin(), rare.end());
            order_ = std::move(kept);
        }
        place_.assign(f_.blocks.size(), -1);
        for (usize k = 0; k < order_.size(); ++k) place_[order_[k]->id] = i32(k);
    }
    Block* next_block(const Block* b) const {
        const usize k = usize(place_[b->id]) + 1;
        return k < order_.size() ? order_[k] : nullptr;
    }
    void jump(Block* from, Block* to) {
        if (next_block(from) != fwd_[to->id]) branch_to(to, jal(ZERO), Fix::Jump);
    }
    // What a branch tests.
    struct Test {
        Cc cc;
        u32 a, b;
    };
    Test test(const Inst* c) {
        if (skip_[c->id] != Fold::Fused) return {Cc::Ne, R(c, S0), ZERO};
        if (is_fcompare(c->op)) return {fp_compare(c, S0) ? Cc::Eq : Cc::Ne, S0, ZERO};
        const Inst *x = c->ops[0], *y = c->ops[1];
        Op op = c->op;
        if (y->op == Op::Const) { // Against zero where a constant beside it allows that.
            i64 k = imm_of(y);
            if (k == 1 && op == Op::Slt) return {Cc::Ge, ZERO, R(x, S0)};
            if (k == 1 && op == Op::Sge) return {Cc::Lt, ZERO, R(x, S0)};
            if (k == -1 && op == Op::Sle) return {Cc::Lt, R(x, S0), ZERO};
            if (k == -1 && op == Op::Sgt) return {Cc::Ge, R(x, S0), ZERO};
        }
        if (swapped(op)) std::swap(x, y);
        u32 a = R(x, S0);
        return {cc_of(op), a, R(y, S1)};
    }
    // Makes 0 or 1 in d; the answer: whether that is the wrong way round.
    bool fp_compare(const Inst* c, u32 d) {
        const Inst *x = c->ops[0], *y = c->ops[1];
        if (c->op == Op::FGt || c->op == Op::FGe) std::swap(x, y);
        u32 dbl = dbl_of(x->ty), a = F(x, FS0), b = F(y, FS1);
        bool eq = c->op == Op::FEq || c->op == Op::FNe, less = c->op == Op::FLt || c->op == Op::FGt;
        a_.ins(eq ? feq(dbl, d, a, b) : less ? flt(dbl, d, a, b) : fle(dbl, d, a, b));
        return c->op == Op::FNe;
    }
    // A register that is zero when the condition is false, or, with `inverted`, when it is true.
    struct Truth {
        u32 r;
        bool inverted, bit;
    };
    Truth truth(const Inst* c, u32 d) {
        if (is_fcompare(c->op)) return {d, fp_compare(c, d), true};
        const Inst *x = c->ops[0], *y = c->ops[1];
        Op op = c->op;
        i64 k = y->op == Op::Const ? imm_of(y) : 0;
        if (op == Op::Eq || op == Op::Ne) {
            u32 a = R(x, S0);
            if (y->op == Op::Const && k == 0) return {a, op == Op::Eq, false};
            if (y->op == Op::Const && fits12(k) && k != -2048) a_.ins(addi(d, a, i32(-k)));
            else a_.ins(alu(Alu::Xor, false, d, a, R(y, S1)));
            return {d, op == Op::Eq, false};
        }
        bool uns = op >= Op::Ult, up = op == Op::Sle || op == Op::Sgt || op == Op::Ule || op == Op::Ugt;
        bool no = op == Op::Sge || op == Op::Uge || op == Op::Sgt || op == Op::Ugt;
        if (y->op == Op::Const && k < 2047 && fits12(k + up) && !(uns && up && k == -1)) {
            u32 a = R(x, S0);
            if (k == 0 && op == Op::Sgt) return a_.ins(alu(Alu::Slt, false, d, ZERO, a)), Truth{d, false, true};
            a_.ins(uns ? sltiu(d, a, i32(k + up)) : slti(d, a, i32(k + up)));
            return {d, no, true};
        }
        if (up) std::swap(x, y);
        u32 a = R(x, S0);
        a_.ins(alu(uns ? Alu::Sltu : Alu::Slt, false, d, a, R(y, S1)));
        return {d, op == Op::Sge || op == Op::Uge || op == Op::Sle || op == Op::Ule, true};
    }
    void compare_value(const Inst* i) {
        u32 d = D(i, S0);
        Truth t = truth(i, d);
        if (t.bit) {
            if (t.inverted) a_.ins(xori(d, t.r, 1));
        } else {
            a_.ins(t.inverted ? sltiu(d, t.r, 1) : alu(Alu::Sltu, false, d, ZERO, t.r));
        }
        done(i, d);
    }
    void cond_branch(Inst* i) {
        Block* blk = i->block;
        Block *t = blk->succs[0], *f = blk->succs[1];
        if (!early_.empty()) // before the test, whose result may be in the register that parallel() uses for a swap
            for (Block* back : {t, f})
                if (Vec<PMove> moves = early_[back->id]; !moves.empty()) parallel(moves);
        Test c = test(i->ops[0]);
        if (next_block(blk) == fwd_[t->id]) return branch_to(f, branch(invert(c.cc), c.a, c.b), Fix::Branch);
        if (next_block(blk) != fwd_[f->id] && opt_ && block_freq(t) < block_freq(f)) std::swap(t, f), c.cc = invert(c.cc); // one instruction the way that is taken more
        branch_to(t, branch(c.cc, c.a, c.b), Fix::Branch);
        jump(blk, f);
    }
    void jump_table(Inst* t) {
        Block* b = t->block;
        const Inst* v = t->ops[0];
        JumpTargets jt = jump_targets(f_, t);
        i64 min = wide(v->ty) ? i64(jt.min) : i64(i32(jt.min));
        const u64 most = maybe_set(v);
        if (opt_ && min > 0 && min < 16 && most < 256) jt.targets.insert(jt.targets.begin(), usize(min), b->succs[0]), min = 0;
        u32 idx = R(v, S0);
        if (min) {
            if (fits12(-min)) a_.ins(wide(v->ty) ? addi(S0, idx, i32(-min)) : addiw(S0, idx, i32(-min)));
            else a_.li(S1, min), a_.ins(alu(Alu::Sub, !wide(v->ty), S0, idx, S1));
            idx = S0;
        }
        // Where the dispatch of an interpreter has gone to all of its cases, they share a table with a place for every byte.
        const auto same = [&](const Block* o) { return o->terminator()->op == Op::Switch && o->terminator()->imm == t->imm; };
        if (opt_ && !min && jt.targets.size() < 256 && most < 256 && std::ranges::count_if(f_.blocks, same) >= 4) {
            jt.targets.resize(256, b->succs[0]);
        } else if (opt_ && !min && most < 4 * jt.targets.size()) { // a place for every value it can have, so nothing to check
            jt.targets.resize(max(usize(most) + 1, jt.targets.size()), b->succs[0]);
        } else if (!f_.switches[t->imm].in_range && !(opt_ && never_reached(b->succs[0]))) {
            a_.li(S1, i64(jt.targets.size()));
            branch_to(b->succs[0], branch(Cc::Geu, idx, S1), Fix::Branch);
        }
        for (Block*& x : jt.targets) x = fwd_[x->id];
        auto table = std::ranges::find(tables_, jt.targets, &Table::to);
        if (table == tables_.end()) tables_.push_back({std::move(jt.targets), {}}), table = tables_.end() - 1;
        table->uses.push_back(a_.pos());
        a_.ins(auipc(S1, 0)); // aim_at_table()
        a_.ins(alu(Alu::Sh2add, false, S1, idx, S1));
        a_.ins(RV64::load(2, false, S1, S1, 0));
        a_.ins(jalr(ZERO, S1, 0));
    }

    struct Addr {
        u32 base;
        i64 off = 0;
        i32 global = -1;
    };
    bool paged(const Inst* g) const {
        return g->op == Op::GlobalAddr && g->imm >= 0 && (tls_global(g) ? near_tls() : true)
            && (skip_[g->id] == Fold::Remat || skip_[g->id] == Fold::Page);
    }
    Addr page(const Inst* g, i64 k) {
        if (tls_global(g)) return {TP, k, i32(g->imm)};
        out_.data.push_back({u32(a_.pos()), i32(g->imm), k, false, RelocKind::RvHi20});
        a_.ins(lui(S1, 0));
        return {S1, k, i32(g->imm)};
    }
    Addr address(const Inst* reader) {
        const Inst* a = reader->ops[0];
        if (skip_[a->id] == Fold::Remat && a->op == Op::Alloca) return {SP, alloca_off_[a->id]};
        if (paged(a)) return page(a, 0);
        if (skip_[a->id] != Fold::Address) return {R(a, S1), 0, page_only_[a->id] ? i32(a->imm) : -1};
        const Inst* base = a->ops[0];
        i64 k = a->ops[1]->imm;
        if (paged(base)) return page(base, k);
        if (base->op == Op::Alloca && skip_[base->id] == Fold::Remat) return {SP, alloca_off_[base->id] + k};
        return {R(base, S1), k};
    }
    void access(const Access& w, const Addr& m) {
        if (m.global < 0) return mem_access(w, m.base, m.off);
        out_.data.push_back({u32(a_.pos()), m.global, m.off, false, m.base == TP ? RelocKind::RvTpLo12 : RelocKind::RvLo12});
        a_.ins(word_of(w, m.base, 0));
    }
    void load(const Inst* i) {
        Ty mem = i->mem == Ty::None ? i->ty : i->mem;
        u32 size = log2_size(mem);
        Addr m = address(i);
        if (is_fp(i->ty)) {
            u32 d = D(i, FS0);
            access({true, true, true, size, d}, m);
            if (is_fp(mem) && i->ty != mem) a_.ins(mem == Ty::F32 ? fcvt_d_s(d, d) : fcvt_s_d(d, d));
            return done(i, d);
        }
        u32 d = D(i, S0);
        access({true, i->mem_signed || (size == 2 && !wide(i->ty)), false, size, d}, m);
        done(i, d);
    }
    void store(const Inst* i) {
        const Inst* v = i->ops[1];
        Ty mem = i->mem == Ty::None ? v->ty : i->mem;
        u32 size = log2_size(mem);
        if (is_fp(mem) && v->op == Op::FConst) {
            i64 bits = i64(fp_bits(v->fimm, mem == Ty::F32));
            if (mem == Ty::F32) bits = i32(bits);
            if (loc_of(v) < 0 && Asm::li_length(bits) <= 2) {
                if (bits) a_.li(S0, bits);
                return access({false, false, false, size, bits ? S0 : ZERO}, address(i));
            }
        }
        if (is_fp(v->ty)) {
            u32 r = F(v, FS0);
            if (is_fp(mem) && v->ty != mem) a_.ins(mem == Ty::F32 ? fcvt_s_d(FS0, r) : fcvt_d_s(FS0, r)), r = FS0;
            return access({false, false, true, size, r}, address(i));
        }
        u32 r = R(v, S0);
        access({false, false, false, size, r}, address(i));
    }
    void mem_copy(const Inst* i) {
        i64 n = i->imm, w = min<i64>(i->align(), 8), at = 0;
        u32 dst = R(i->ops[0], S1), src = R(i->ops[1], S2);
        auto word = [&](i64 bytes) {
            u32 size = u32(std::countr_zero(u64(bytes)));
            a_.ins(RV64::load(size, true, S0, src, i32(at)));
            a_.ins(RV64::store(size, S0, dst, i32(at)));
        };
        if (n / w > 16) {
            copy(S1, dst), copy(S2, src);
            dst = S1, src = S2;
            i64 whole = n / w * w;
            if (fits12(whole)) a_.ins(addi(S3, src, i32(whole)));
            else a_.li(S3, whole), a_.ins(alu(Alu::Add, false, S3, S3, src));
            usize loop = a_.pos();
            word(w);
            a_.ins(addi(S2, S2, i32(w)));
            a_.ins(addi(S1, S1, i32(w)));
            a_.ins(branch(Cc::Ne, S2, S3) | b_off(i64(loop) - i64(a_.pos())));
            n -= whole;
        }
        for (; w; w /= 2)
            for (; at + w <= n; at += w) word(w);
    }

    void call(Inst* i) {
        if (!i->callee) fatal("internal: rv64: call without a callee in {}", codegen_fn);
        save_before_call(i);
        Vec<PMove> moves;
        u32 n[3] = {};
        for (Inst* o : i->ops) {
            i32 r = next_arg(is_fp(o->ty), n);
            if (r >= 0) moves.push_back({r, loc_of(o), o});
            else if (is_fp(o->ty)) mem_access({false, false, true, 3, F(o, FS0)}, SP, 8 * (-1 - r));
            else mem_access({false, false, false, 3, R(o, S0)}, SP, 8 * (-1 - r));
        }
        parallel(moves);
        auto go = [&](u32 link) {
            if (!i->callee->fnptr_table.empty()) return call_through_table(i, link);
            out_.calls.push_back({u32(a_.pos()), i->callee});
            a_.ins(jal(link));
        };
        if (tail_call(i)) {
            tail_ret_ = next_inst(i);
            epilogue(false);
            return go(ZERO);
        }
        go(RA);
        Inst* hi = next_inst(i);
        if (!hi || hi->op != Op::CallHi || hi->ops[0] != i || !live(hi)) hi = nullptr;
        Vec<PMove> results;
        if (i->ty != Ty::None && live(i)) results.push_back({loc_[i->id], result_reg(i, nullptr), i});
        if (hi) results.push_back({loc_[hi->id], result_reg(i, hi), hi});
        parallel(results);
        restore_after_call(i);
    }

    // A function pointer is a number, here in the register of an argument. The first place of the table is for what is no function.
    void call_through_table(const Inst* i, u32 link) {
        u32 n[3] = {};
        i32 id = 0;
        for (i32 k = 0; k <= i->callee->dispatch_arg; ++k) id = next_arg(is_fp(i->ops[k]->ty), n);
        const i64 size = i64(i->callee->fnptr_table.size());
        if (fits12(size)) a_.ins(sltiu(S0, u32(id), i32(size)));
        else a_.li(S0, size), a_.ins(alu(Alu::Sltu, false, S0, u32(id), S0));
        a_.ins(alu(Alu::CzeroEqz, false, S0, u32(id), S0));
        out_.table_calls.push_back({u32(a_.pos()), i->callee});
        pinned_.push_back({u32(a_.pos() / 4), u32(a_.pos() / 4 + 4)});
        a_.ins(auipc(S1, 0)); // aim_at_table()
        a_.ins(alu(Alu::Sh2add, false, S1, S0, S1));
        a_.ins(RV64::load(2, false, S1, S1, 0));
        a_.ins(jalr(link, S1, 0));
    }

    static constexpr i64 asm_acquire = 1 << 8, asm_release = 1 << 9, asm_full = 1 << 10, asm_stripped = 1 << 12;
    // Which accesses before the fence come before which after it: 1 writes, 2 reads.
    void fence_of(u32 before, u32 after) { a_.ins(0xF | before << 24 | after << 20); }
    // One instruction of parse_system.h, written there for inputs in a0 and a1: it gets the registers of the operands.
    void asm_word(Inst* i, u32 word, u32 align) {
        auto input = [&](u32 at, u32 scratch) {
            u32 n = word >> at & 31;
            if (n >= A0 && n - A0 < i->ops.size()) word ^= (n ^ R(i->ops[n - A0], scratch)) << at;
        };
        input(15, S1);
        if ((word & 0x77) == 0x33) input(20, S2);
        u32 d = live(i) ? D(i, S0) : S0;
        if (word >> 7 & 31) word ^= (A0 ^ d) << 7;
        if (align) as_written(align);
        a_.ins(word);
        if (live(i)) done(i, d);
    }
    void in_place(Inst* i) {
        AsmOp k = asm_kind(i);
        i64 arg = asm_arg(i);
        switch (k) {
            case AsmOp::Pause: return a_.ins(pause());
            case AsmOp::Isb: return a_.ins(fence_i());
            case AsmOp::Nop: return a_.ins(nop());
            case AsmOp::Mfence: return fence_of(arg ? 2 : 3, 3);
            case AsmOp::Barrier: return;
            case AsmOp::Blob: {
                const u32 d = live(i) ? D(i, S0) : S0;
                if (!i->ops.empty())
                    if (const u32 v = R(i->ops[0], S0); v != d) a_.ins(mv(d, v));
                asm_block(arg, d);
                if (live(i)) done(i, d);
                return;
            }
            case AsmOp::A64Word: return asm_word(i, u32(arg), u32(arg >> 32));
            default: break;
        }
        u32 size = u32(std::countr_zero(u64(arg & 15)));
        bool plain = arg & asm_plain_access, acquire = arg & asm_acquire, release = arg & asm_release;
        const Inst* val = i->ops.back();
        if (k == AsmOp::AtomicLoad) {
            if (!plain && release) fence_of(3, 3);
            bool fp = live(i) && is_fp(i->ty);
            u32 d = live(i) ? D(i, fp ? FS0 : S0) : S0;
            access({true, size == 2 && !wide(i->ty), fp, size, d}, address(i));
            if (!plain && acquire) fence_of(2, 3);
            if (live(i)) done(i, d);
            return;
        }
        if (k == AsmOp::AtomicStore) {
            bool fp = is_fp(val->ty);
            u32 v = fp ? F(val, FS0) : R(val, S0);
            if (!plain && release) fence_of(3, 1);
            access({false, false, fp, size, v}, address(i));
            if (!plain && acquire) fence_of(3, 3);
            return;
        }
        const bool cas = k == AsmOp::AtomicCas;
        u32 e = cas ? R(i->ops[0], S3) : ZERO, p = R(i->ops[cas], S1), v = R(val, S2);
        u32 d = live(i) && !is_fp(i->ty) ? D(i, S0) : S0;
        if (cas) {
            // Whoever finds the expected value has it already: the old value is needed only where the two differ.
            if (size == 2 && !fits_word(i->ops[0])) a_.ins(sext_w(S3, e)), e = S3;
            usize loop = a_.pos();
            a_.ins(amo(Amo::Lr, size, S0, 0, p, acquire, acquire && release));
            a_.ins(branch(Cc::Ne, S0, e) | b_off(16));
            a_.ins(amo(Amo::Sc, size, S0, v, p, false, release));
            a_.ins(branch(Cc::Ne, S0, ZERO) | b_off(i64(loop) - i64(a_.pos())));
            a_.ins(mv(S0, e));
            copy(d, S0);
        } else {
            Amo op = k == AsmOp::AtomicXchg ? Amo::Swap : k == AsmOp::AtomicXadd ? Amo::Add : k == AsmOp::AtomicAnd ? Amo::And
                   : k == AsmOp::AtomicOr ? Amo::Or : Amo::Xor;
            a_.ins(amo(op, size, live(i) ? d : ZERO, v, p, acquire, release));
        }
        if (!live(i)) return;
        if (is_fp(i->ty)) return move(loc_[i->id], i32(d), i);
        if (size == 2 && wide(i->ty)) a_.ins(zext_w(d, d));
        done(i, d);
    }
    // An atomic change of a byte or a half: a loop on the word around it. The address is in a0 and the value in a1, but
    // with `Cas` they follow the expected value in a0.
    void word_loop(AsmOp k, u32 size, i64 arg) {
        bool cas = k == AsmOp::AtomicCas, acquire = arg & asm_acquire, release = arg & asm_release;
        const u32 p = A0 + cas, v = p + 1, shift = 13, word = 14, mask = 15, moved = 16, old = 17, t = S0, e = S1;
        a_.ins(slli(false, shift, p, 3));
        a_.ins(andi(word, p, -4));
        a_.li(mask, size ? 0xFFFF : 0xFF);
        a_.ins(alu(Alu::Sll, true, mask, mask, shift));
        a_.ins(alu(Alu::Sll, true, moved, v, shift));
        if (k == AsmOp::AtomicAnd) a_.ins(alu(Alu::Orn, false, moved, moved, mask));
        else a_.ins(alu(Alu::And, false, moved, moved, mask));
        if (cas) a_.ins(alu(Alu::Sll, true, e, A0, shift)), a_.ins(alu(Alu::And, false, e, e, mask));
        usize loop = a_.pos(), miss = 0;
        a_.ins(amo(Amo::Lr, 2, old, 0, word, acquire, acquire && release));
        if (cas) {
            a_.ins(alu(Alu::And, false, t, old, mask));
            miss = a_.pos();
            a_.ins(0);
        }
        if (k == AsmOp::AtomicOr) a_.ins(alu(Alu::Or, false, t, old, moved));
        else if (k == AsmOp::AtomicXor) a_.ins(alu(Alu::Xor, false, t, old, moved));
        else if (k == AsmOp::AtomicAnd) a_.ins(alu(Alu::And, false, t, old, moved));
        else {
            if (k == AsmOp::AtomicXadd) a_.ins(alu(Alu::Add, true, t, old, moved));
            else if (k == AsmOp::AtomicNand) a_.ins(alu(Alu::And, false, t, old, moved)), a_.ins(xori(t, t, -1));
            else a_.ins(mv(t, moved));
            // The bits under the mask from t, the others from the old word.
            a_.ins(alu(Alu::Xor, false, t, t, old));
            a_.ins(alu(Alu::And, false, t, t, mask));
            a_.ins(alu(Alu::Xor, false, t, t, old));
        }
        a_.ins(amo(Amo::Sc, 2, t, t, word, false, release));
        a_.ins(branch(Cc::Ne, t, ZERO) | b_off(i64(loop) - i64(a_.pos())));
        if (cas) a_.set(miss, branch(Cc::Ne, t, e) | b_off(i64(a_.pos()) - i64(miss)));
        a_.ins(alu(Alu::Srl, true, A0, old, shift));
        a_.ins(size ? zext_h(A0, A0) : zext_b(A0, A0));
    }

    // The words of a block, with the register r in the place of a0.
    void asm_block(i64 arg, u32 r) {
        const String& s = mod_.strings[arg & ~asm_blob_in_place];
        u32 align = 0;
        for (usize j = 0; j < s.size(); j += 4) {
            u32 w;
            std::memcpy(&w, s.data() + j, 4);
            if ((w & 3) != 3) {
                align = w >> 8;
                continue;
            }
            const u32 op = w & 0x7F;
            auto rename = [&](u32 at) {
                if ((w >> at & 31) == A0) w ^= (A0 ^ r) << at;
            };
            const bool stores = op == 0x23 || op == 0x63, far = op == 0x37 || op == 0x17 || op == 0x6F, number = op == 0x73 && (w & 0x4000);
            if (r != A0 && op != 0x0F) {
                if (!stores) rename(7);
                if (!far && !number) rename(15);
                if (stores || op == 0x33 || op == 0x3B) rename(20);
            }
            as_written(exchange(align, 0u));
            a_.ins(w);
        }
    }
    // The next instruction comes from inline assembly: it is not made shorter, and its place is a multiple of `align`.
    void as_written(u32 align) {
        while (!optimized_ && align && a_.pos() % align) a_.ins(nop()); // else shorten() does it
        out_.as_written.push_back({u32(a_.pos()), align});
    }
    void asm_op(Inst* i) {
        AsmOp k = asm_kind(i);
        i64 arg = asm_arg(i);
        Vec<PMove> moves;
        for (usize j = 0; j < i->ops.size() && j < 8; ++j) {
            i32 r = i32(k != AsmOp::Syscall ? A0 + j : j ? A0 + j - 1 : A7);
            moves.push_back({r, loc_of(i->ops[j]), i->ops[j]});
        }
        parallel(moves);
        u32 size = arg & 15 ? u32(std::countr_zero(u64(arg & 15))) : 3;
        if (k >= AsmOp::AtomicXchg && k <= AsmOp::AtomicXor) return word_loop(k, size, arg), asm_result(i);
        switch (k) {
            case AsmOp::Syscall: a_.ins(ecall()); break;
            case AsmOp::Trap: a_.ins(ebreak()); break;
            case AsmOp::Blob: asm_block(arg, A0); break;
            case AsmOp::ClearCache: a_.ins(fence_i()); break;
            case AsmOp::FrameAddr: add_off(A0, SP, i64(lower_ + upper_)); break;
            case AsmOp::ReturnAddr: mem_access({true, true, false, 3, A0}, SP, i64(lower_)); break;
            case AsmOp::ThreadPtr: a_.ins(mv(A0, TP)); break;
            case AsmOp::AtomicNand: {
                a_.ins(mv(A0, 11)), a_.ins(mv(11, 12));
                if (size < 2) {
                    word_loop(k, size, asm_acquire | asm_release);
                    break;
                }
                usize loop = a_.pos();
                a_.ins(amo(Amo::Lr, size, 12, 0, A0, true, true));
                a_.ins(alu(Alu::And, false, S0, 12, 11));
                a_.ins(xori(S0, S0, -1));
                a_.ins(amo(Amo::Sc, size, S0, S0, A0, false, true));
                a_.ins(branch(Cc::Ne, S0, ZERO) | b_off(i64(loop) - i64(a_.pos())));
                a_.ins(mv(A0, 12));
                break;
            }
            case AsmOp::Fenv: {
                if ((arg & 7) > 3) fatal("rv64: unsupported fenv operation {} in {}", arg & 7, codegen_fn);
                const u32 csr = arg & 2 ? 2 : 1; // frm, fflags
                if (arg & 1) {
                    a_.ins(RV64::load(2, true, S0, 11, 0));
                    a_.ins(csrrw(ZERO, csr, S0));
                } else {
                    a_.ins(csrrs(S0, csr, ZERO));
                    a_.ins(RV64::store(2, S0, 11, 0));
                }
                a_.li(A0, 0);
                break;
            }
            default: fatal("rv64: unsupported asm operation {} in {}", int(k), codegen_fn);
        }
        asm_result(i);
    }
    void asm_result(Inst* i) {
        if (i->ty == Ty::None || !live(i)) return;
        if (i->ty == Ty::I32) a_.ins(sext_w(A0, A0));
        move(loc_[i->id], i32(A0), i);
    }
    void select(const Inst* i) {
        const Inst *c = i->ops[0], *x = i->ops[1], *y = i->ops[2];
        if (is_fp(i->ty)) {
            Test t = test(c);
            u32 d = D(i, FS0), rx = F(x, FS1), ry = F(y, FS2);
            if (d == ry) std::swap(rx, ry), t.cc = invert(t.cc);
            if (d != rx) a_.ins(fmv(d, rx));
            a_.ins(branch(t.cc, t.a, t.b) | b_off(8));
            a_.ins(fmv(d, ry));
            return done(i, d);
        }
        u32 d = D(i, S0);
        bool fused = skip_[c->id] == Fold::Fused;
        if (fused && is_int_compare(c->op) && c->op != Op::Eq && c->op != Op::Ne && wide(c->ops[0]->ty) == wide(i->ty)
            && ((c->ops[0] == x && same_value(c->ops[1], y)) || (c->ops[0] == y && same_value(c->ops[1], x)))) {
            bool less = c->op == Op::Slt || c->op == Op::Sle || c->op == Op::Ult || c->op == Op::Ule, least = less == (c->ops[0] == x);
            Alu op = c->op >= Op::Ult ? (least ? Alu::Minu : Alu::Maxu) : least ? Alu::Min : Alu::Max;
            u32 a = R(x, S0);
            a_.ins(alu(op, false, d, a, R(y, S1)));
            return done(i, d);
        }
        Truth t = fused ? truth(c, S0) : Truth{R(c, S0), false, false};
        // The value where the condition says so, and zero otherwise.
        auto when = [&](bool on, u32 to, u32 r) { a_.ins(alu(on != t.inverted ? Alu::CzeroEqz : Alu::CzeroNez, false, to, r, t.r)); };
        if (y->is_const(0) || x->is_const(0)) {
            bool on = y->is_const(0);
            when(on, d, R(on ? x : y, S1));
            return done(i, d);
        }
        // One of the two is zero, so that `add` joins them: it has a 16-bit form for all registers.
        const u32 rx = R(x, S1), ry = R(y, S2);
        const bool x_first = d != ry && d != t.r;
        const u32 dx = x_first ? d : S1, dy = x_first || d == t.r ? S2 : d;
        when(true, dx, rx);
        when(false, dy, ry);
        a_.ins(alu(Alu::Add, false, d, dx == d ? dx : dy, dx == d ? dy : dx));
        done(i, d);
    }

    void int_binary(const Inst* i) {
        const Inst *x = i->ops[0], *y = i->ops[1];
        Op op = i->op;
        bool w = !wide(i->ty);
        if (op == Op::And && skip_[x->id] == Fold::Operand && (x->op == Op::Shr || x->op == Op::Sar)) { // one bit
            const Inst *v = x->ops[0], *n = x->ops[1];
            const u32 d = D(i, S0), a = R(v, S0);
            a_.ins(n->op == Op::Const ? bexti(d, a, u32(n->imm) & (w ? 31 : 63)) : alu(Alu::Bext, false, d, a, R(n, S1)));
            return done(i, d);
        }
        if (sums_global(i)) {
            const u32 d = D(i, S0);
            return out_.addr(d, i32(x->imm), y->imm, false), done(i, d);
        }
        if (is_commutative(op) && ((x->op == Op::Const && y->op != Op::Const) || skip_[x->id] == Fold::Operand)) std::swap(x, y);
        u32 d = D(i, S0);
        if (skip_[y->id] == Fold::Operand) {
            const Inst* z = y->ops[0];
            if (op == Op::Add && y->op == Op::Shl) {
                static constexpr Alu shift_add[] = {Alu::Sh1add, Alu::Sh2add, Alu::Sh3add};
                bool uw = skip_[z->id] == Fold::Operand;
                u32 n = u32(y->ops[1]->imm), b = R(x, S1), word = alu(shift_add[n - 1], false, d, R(uw ? z->ops[0] : z, S0), b);
                a_.ins(uw ? (word | 8) : word);
            } else if (op == Op::Add) {
                u32 b = R(x, S1);
                a_.ins(add_uw(d, R(z, S0), b));
            } else {
                u32 a = R(x, S0);
                a_.ins(alu(op == Op::And ? Alu::Andn : op == Op::Or ? Alu::Orn : Alu::Xnor, false, d, a, R(z, S1)));
            }
            return done(i, d);
        }
        if (op == Op::Shl && skip_[x->id] == Fold::Operand) {
            a_.ins(slli_uw(d, R(x->ops[0], S0), u32(y->imm) & 63));
            return done(i, d);
        }
        if (y->op == Op::Const && with_constant(op, w, d, x, y)) return done(i, d);
        u32 a = R(x, S0), b = R(y, S1);
        switch (op) {
            case Op::Add: a_.ins(alu(Alu::Add, w, d, a, b)); break;
            case Op::Sub: a_.ins(alu(Alu::Sub, w, d, a, b)); break;
            case Op::Mul: a_.ins(alu(Alu::Mul, w, d, a, b)); break;
            case Op::SDiv: a_.ins(alu(Alu::Div, w, d, a, b)); break;
            case Op::UDiv: a_.ins(alu(Alu::Divu, w, d, a, b)); break;
            case Op::SRem: a_.ins(alu(Alu::Rem, w, d, a, b)); break;
            case Op::URem: a_.ins(alu(Alu::Remu, w, d, a, b)); break;
            case Op::And: a_.ins(alu(Alu::And, false, d, a, b)); break;
            case Op::Or: a_.ins(alu(Alu::Or, false, d, a, b)); break;
            case Op::Xor: a_.ins(alu(Alu::Xor, false, d, a, b)); break;
            case Op::Shl: a_.ins(alu(Alu::Sll, w, d, a, b)); break;
            case Op::Shr: a_.ins(alu(Alu::Srl, w, d, a, b)); break;
            case Op::Sar: a_.ins(alu(Alu::Sra, w, d, a, b)); break;
            case Op::Rotl: a_.ins(alu(Alu::Rol, w, d, a, b)); break;
            case Op::MulHS:
                a_.ins(alu(w ? Alu::Mul : Alu::Mulh, false, d, a, b));
                if (w) a_.ins(srai(false, d, d, 32));
                break;
            case Op::MulHU:
                if (w) a_.ins(slli(false, S0, a, 32)), a_.ins(slli(false, S1, b, 32)), a = S0, b = S1;
                a_.ins(alu(Alu::Mulhu, false, d, a, b));
                if (w) a_.ins(srai(false, d, d, 32));
                break;
            default: fatal("internal: rv64: int_binary");
        }
        done(i, d);
    }
    bool with_constant(Op op, bool w, u32 d, const Inst* x, const Inst* y) {
        i64 k = imm_of(y);
        u32 n = u32(k) & (w ? 31 : 63);
        switch (op) {
            case Op::Sub:
                if (k == -2048 || !fits12(k)) return false;
                k = -k;
                [[fallthrough]];
            case Op::Add:
                if (!fits12(k)) return false;
                a_.ins(w ? addiw(d, R(x, S0), i32(k)) : addi(d, R(x, S0), i32(k)));
                return true;
            case Op::Mul: {
                if (w || !one_shift_add(k)) return false;
                u32 a = R(x, S0);
                a_.ins(alu(k == 3 ? Alu::Sh1add : k == 5 ? Alu::Sh2add : Alu::Sh3add, false, d, a, a));
                return true;
            }
            case Op::And: {
                const bool ones = low_ones(k) && loc_of(y) < 0 && Asm::li_length(k) > 1;
                if (!fits12(k) && !zero_extends(k) && !std::has_single_bit(~u64(k)) && !ones) return false;
                u32 a = R(x, S0);
                if (fits12(k)) a_.ins(andi(d, a, i32(k)));
                else if (k == 0xFFFF) a_.ins(zext_h(d, a));
                else if (k == 0xFFFFFFFF) a_.ins(zext_w(d, a));
                else if (std::has_single_bit(~u64(k))) a_.ins(bclri(d, a, u32(std::countr_zero(~u64(k)))));
                else {
                    u32 off = u32(std::countl_zero(u64(k)));
                    a_.ins(slli(false, d, a, off));
                    a_.ins(srli(false, d, d, off));
                }
                return true;
            }
            case Op::Or:
            case Op::Xor: {
                bool one = std::has_single_bit(u64(k));
                if (!fits12(k) && !one) return false;
                u32 a = R(x, S0), bit = u32(std::countr_zero(u64(k)));
                if (fits12(k)) a_.ins(op == Op::Or ? ori(d, a, i32(k)) : xori(d, a, i32(k)));
                else a_.ins(op == Op::Or ? bseti(d, a, bit) : binvi(d, a, bit));
                return true;
            }
            case Op::Shl: a_.ins(slli(w, d, R(x, S0), n)); return true;
            case Op::Shr: a_.ins(srli(w, d, R(x, S0), n)); return true;
            case Op::Sar: a_.ins(srai(w, d, R(x, S0), n)); return true;
            case Op::Rotl: a_.ins(rori(w, d, R(x, S0), (w ? 32 - n : 64 - n) & (w ? 31 : 63))); return true;
            default: return false;
        }
    }

    // To a whole number in the given direction. From 2^52 on there is nothing to round, and a cast to 64 bits could not hold it.
    void round(const Inst* i) {
        static constexpr u32 modes[] = {0, 2, 3, 1};
        bool dynamic = i->imm & 4 && !(i->imm & 16), quiet = dynamic && i->imm & 8;
        u32 rm = i->imm & 16 ? 4 : dynamic ? 7 : modes[i->imm & 3], dbl = dbl_of(i->ty), x = F(i->ops[0], FS0), d = D(i, FS0);
        a_.li(S0, dbl ? 0x43300000 : 0x4B000000);
        if (dbl) a_.ins(slli(false, S0, S0, 32));
        a_.ins(fmv_from_int(dbl, FS1, S0));
        a_.ins(fsgnjx(dbl, FS2, x, x));
        a_.ins(flt(dbl, S0, FS2, FS1));
        if (d != x) a_.ins(fmv(d, x));
        a_.ins(branch(Cc::Eq, S0, ZERO) | b_off(quiet ? 24 : 16));
        if (quiet) a_.ins(csrrs(S1, 1, ZERO));
        a_.ins(fcvt_to_int(dbl, 2, S0, d, rm));
        a_.ins(fcvt_from_int(dbl, 2, FS1, S0));
        a_.ins(fsgnj(dbl, d, FS1, d));
        if (quiet) a_.ins(csrrw(ZERO, 1, S1));
        done(i, d);
    }
    void unary(const Inst* i) {
        const Inst* x = i->ops.empty() ? nullptr : i->ops[0];
        bool w = !wide(i->ty);
        auto ints = [&](auto make) {
            u32 r = R(x, S0), d = D(i, S0);
            make(d, r);
            done(i, d);
        };
        auto floats = [&](auto make) {
            u32 r = F(x, FS0), d = D(i, FS0);
            make(d, r);
            done(i, d);
        };
        u32 dbl = dbl_of(i->ty);
        switch (i->op) {
            case Op::GOp: {
                u32 a = R(x, S0), b = R(i->ops[1], S1), d = D(i, S0);
                a_.ins(clmul(GOpKind(i->imm) == GOpKind::ClmulH, d, a, b));
                return done(i, d);
            }
            case Op::Bswap:
                return ints([&](u32 d, u32 r) {
                    a_.ins(rev8(d, r));
                    if (w) a_.ins(srai(false, d, d, 32));
                });
            case Op::Clz: return ints([&](u32 d, u32 r) { a_.ins(clz(w, d, r)); });
            case Op::Ctz: return ints([&](u32 d, u32 r) { a_.ins(ctz(w, d, r)); });
            case Op::Popcnt: return ints([&](u32 d, u32 r) { a_.ins(cpop(!wide(x->ty), d, r)); });
            case Op::Neg: return ints([&](u32 d, u32 r) { a_.ins(alu(Alu::Sub, w, d, ZERO, r)); });
            case Op::Not: return ints([&](u32 d, u32 r) { a_.ins(xori(d, r, -1)); });
            case Op::SExt: return ints([&](u32 d, u32 r) { copy(d, r); });
            case Op::Trunc: return ints([&](u32 d, u32 r) { a_.ins(sext_w(d, r)); });
            case Op::ZExt: return ints([&](u32 d, u32 r) { maybe_set(skip_[x->id] == Fold::Low ? x->ops[0] : x) >> 31 ? a_.ins(zext_w(d, r)) : copy(d, r); });
            case Op::SExt8: return ints([&](u32 d, u32 r) { a_.ins(sext_b(d, r)); });
            case Op::SExt16: return ints([&](u32 d, u32 r) { a_.ins(sext_h(d, r)); });
            case Op::ZExt8: return ints([&](u32 d, u32 r) { a_.ins(zext_b(d, r)); });
            case Op::ZExt16: return ints([&](u32 d, u32 r) { a_.ins(zext_h(d, r)); });
            case Op::FAdd:
            case Op::FSub:
            case Op::FMul:
            case Op::FDiv: {
                u32 a = F(x, FS0), b = F(i->ops[1], FS1), d = D(i, FS0);
                Fp op = i->op == Op::FAdd ? Fp::Add : i->op == Op::FSub ? Fp::Sub : i->op == Op::FMul ? Fp::Mul : Fp::Div;
                a_.ins(fbin(op, dbl, d, a, b));
                return done(i, d);
            }
            case Op::FFma: {
                const Inst* v[3] = {i->ops[0], i->ops[1], i->ops[2]};
                bool minus[3] = {};
                for (int k = 0; k < 3; ++k)
                    if (skip_[v[k]->id] == Fold::Operand) v[k] = v[k]->ops[0], minus[k] = true;
                u32 a = F(v[0], FS0), b = F(v[1], FS1), c = F(v[2], FS2), d = D(i, FS0);
                a_.ins(fma(dbl, d, a, b, c, minus[0] != minus[1], minus[2]));
                return done(i, d);
            }
            case Op::FNeg: return floats([&](u32 d, u32 r) { a_.ins(fsgnjn(dbl, d, r, r)); });
            case Op::FAbs: return floats([&](u32 d, u32 r) { a_.ins(fsgnjx(dbl, d, r, r)); });
            case Op::FSqrt: return floats([&](u32 d, u32 r) { a_.ins(fsqrt(dbl, d, r)); });
            case Op::FRound: return round(i);
            case Op::FCopySign: {
                u32 a = F(x, FS0), b = F(i->ops[1], FS1), d = D(i, FS0);
                a_.ins(fsgnj(dbl, d, a, b));
                return done(i, d);
            }
            case Op::SIToF:
            case Op::UIToF: {
                u32 r = R(x, S0), d = D(i, FS0);
                a_.ins(fcvt_from_int(dbl, 2 * wide(x->ty) + (i->op == Op::UIToF), d, r));
                return done(i, d);
            }
            case Op::FToSI: {
                u32 r = F(x, FS0), d = D(i, S0);
                a_.ins(fcvt_to_int(dbl_of(x->ty), w ? 0 : i->imm == fp_to_u64 || i->imm == fp_to_u64_saturated ? 3 : 2, d, r));
                return done(i, d);
            }
            case Op::FExt: return floats([&](u32 d, u32 r) { a_.ins(x->ty == Ty::F32 ? fcvt_d_s(d, r) : fmv(d, r)); });
            case Op::FTrunc: return floats([&](u32 d, u32 r) { a_.ins(x->ty == Ty::F64 ? fcvt_s_d(d, r) : fmv(d, r)); });
            case Op::FRound32: return floats([&](u32 d, u32 r) { a_.ins(fcvt_s_d(d, r)), a_.ins(fcvt_d_s(d, d)); });
            case Op::Bitcast:
            case Op::Copy:
                if (is_fp(i->ty)) {
                    u32 d = D(i, FS0);
                    if (!is_fp(x->ty)) a_.ins(fmv_from_int(dbl, d, R(x, S0)));
                    else if (u32 r = F(x, FS0); d != r) a_.ins(fmv(d, r));
                    return done(i, d);
                } else {
                    u32 d = D(i, S0);
                    if (is_fp(x->ty)) a_.ins(fmv_to_int(dbl_of(x->ty), d, F(x, FS0)));
                    else copy(d, R(x, S0));
                    return done(i, d);
                }
            default: fatal("internal: rv64: cannot generate code for '{}' (in {})", op_name(i->op), codegen_fn);
        }
    }

    void inst(Inst* i) {
        if (is_compare(i->op)) {
            if (live(i)) compare_value(i);
            return;
        }
        switch (i->op) {
            case Op::Arg:
            case Op::Phi:
            case Op::CallHi: return;
            case Op::Alloca:
            case Op::Const:
            case Op::FConst:
            case Op::GlobalAddr:
            case Op::StrAddr: {
                if (skip_[i->id] != Fold::None || !live(i)) return;
                u32 d = D(i, is_fp(i->ty) ? FS0 : S0);
                i->op == Op::FConst ? fp_const(i, d) : remat(i, d);
                return done(i, d);
            }
            case Op::Add:  case Op::Sub:  case Op::Mul:   case Op::SDiv:
            case Op::UDiv: case Op::SRem: case Op::URem:  case Op::And:
            case Op::Or:   case Op::Xor:  case Op::Shl:   case Op::Shr:
            case Op::Sar:  case Op::Rotl: case Op::MulHS: case Op::MulHU:
                if (live(i)) int_binary(i);
                return;
            case Op::Load:
                if (live(i)) load(i);
                return;
            case Op::Store: return store(i);
            case Op::Call: return call(i);
            case Op::Syscall:
                if (in_place_asm(i)) return in_place(i);
                save_before_call(i);
                asm_op(i);
                return restore_after_call(i);
            case Op::MemCopy: return mem_copy(i);
            case Op::Select:
                if (live(i)) select(i);
                return;
            case Op::Br:
                if (!pre_loads_.empty()) load_promoted(pre_loads_[i->block->id]);
                edge_moves(i->block, i->block->succs[0], true);
                if (wrap_ && framed_ && restore_at_[i->block->id]) epilogue(false);
                return jump(i->block, i->block->succs[0]);
            case Op::CondBr: return cond_branch(i);
            case Op::Switch: return jump_table(i);
            case Op::Ret: {
                if (i == tail_ret_) return;
                Vec<PMove> moves;
                for (usize k = 0; k < i->ops.size(); ++k)
                    moves.push_back({result_reg(i->ops[0], k ? i->ops[1] : nullptr), loc_of(i->ops[k]), i->ops[k]});
                parallel(moves);
                return epilogue();
            }
            case Op::Unreachable: return a_.ins(ebreak());
            case Op::VMem:
                if (is_prefetch(i)) return;
                break;
            default:
                if (live(i)) unary(i);
                return;
        }
        fatal("internal: rv64: cannot generate code for '{}' (in {})", op_name(i->op), codegen_fn);
    }

    void entry_moves() {
        Vec<Inst*> args(f_.params.size(), nullptr);
        for (Inst* i : f_.blocks[0]->insts)
            if (i->op == Op::Arg && !i->dead && usize(i->imm) < args.size() && live(i)) args[i->imm] = i;
        Vec<PMove> moves;
        Vec<Pair<Inst*, i32>> stack;
        u32 n[3] = {};
        for (usize k = 0; k < f_.params.size(); ++k) {
            i32 r = next_arg(is_fp(f_.params[k]), n);
            if (!args[k]) continue;
            if (r >= 0) moves.push_back({loc_[args[k]->id], r, args[k]});
            else stack.push_back({args[k], -1 - r});
        }
        parallel(moves);
        for (auto [arg, k] : stack) {
            bool fp = is_fp(arg->ty);
            u32 r = D(arg, fp ? FS0 : S0);
            mem_access({true, true, fp, 3, r}, SP, i64(lower_ + upper_) + 8 * k);
            done(arg, r);
        }
    }

    template <class F>
    void for_each_child(const Block* b, F&& fn) {
        if (!any_split_) return;
        for (i32 sl : block_regions_[b->id])
            for (auto& [v, c] : region_children_[sl]) fn(usize(v), loc_[c]);
    }
    void load_promoted(const Vec<Pair<i32, i8>>& loads) {
        for (auto& [v, r] : loads) move(r, home_loc_[v], inst_of_[v]);
    }
    void store_def_slot(const Inst* i) {
        if (i32 s = def_slot_[i->id], l = loc_[i->id]; s != no_loc && l >= 0) move(s, l, i);
    }
    void segments_before(const Inst* i) {
        for (const SegEvent& e : seg_at_[i->id]) {
            if (e.kind == SegEvent::End) continue;
            usize v = usize(e.v);
            slot_of_[v] = loc_[v];
            if (e.kind == SegEvent::Load || i->op == Op::CallHi) move(e.reg, slot_of_[v], inst_of_[v]);
            loc_[v] = e.reg;
        }
    }
    void segments_after(const Inst* i) {
        for (const SegEvent& e : seg_at_[i->id])
            if (usize v = usize(e.v); e.kind == SegEvent::Def) {
                if (i->op != Op::CallHi) move(home_loc_[v], e.reg, inst_of_[v]);
            } else if (e.kind == SegEvent::End) loc_[v] = slot_of_[v];
    }


    void emit() {
        if (!wrap_) prologue();
        entry_moves();
        find_forwarders();
        block_pos_.assign(f_.blocks.size(), 0);
        order_blocks();
        find_early_moves();
        for (Block* b : order_) {
            block_pos_[b->id] = a_.pos();
            if (wrap_) {
                framed_ = framed_blocks_[b->id];
                if (wrap_roots_[b->id]) prologue();
                if (!framed_ && restore_at_[b->id]) framed_ = true, epilogue(false), framed_ = false;
            }
            for_each_child(b, [&](usize v, i32 l) {
                loc_[v] = l;
                if (remat_[v]) skip_[v] = l < 0 ? Fold::Remat : Fold::None;
            });
            if (moves_at_entry(b)) edge_moves(b->preds[0], b, false);
            if (!block_segs_.empty())
                for (auto& [v, r] : block_segs_[b->id]) loop_slot_[v] = loc_[v], loc_[v] = r;
            if (!entry_loads_.empty()) load_promoted(entry_loads_[b->id]);
            if (any_def_slot_)
                for (const Inst* i : b->insts)
                    if (i->op == Op::Arg || i->op == Op::Phi) store_def_slot(i);
            for (at_ = 0; at_ < b->insts.size(); ++at_) {
                Inst* i = b->insts[at_];
                if (i->dead) continue;
                bool segs = !seg_at_.empty() && !seg_at_[i->id].empty();
                if (segs) segments_before(i);
                const usize first = a_.pos();
                inst(i);
                if (i->op == Op::Syscall && opt_) pinned_.push_back({u32(first / 4), u32(a_.pos() / 4)}); // volatile, atomic, asm
                if (any_def_slot_ && i->op != Op::Arg && i->op != Op::Phi) store_def_slot(i);
                if (segs) segments_after(i);
            }
            if (!block_segs_.empty())
                for (auto& [v, r] : block_segs_[b->id]) loc_[v] = loop_slot_[v];
            for_each_child(b, [&](usize v, i32) {
                loc_[v] = split_home_[v];
                if (remat_[v]) skip_[v] = remat_[v] == RematValue ? Fold::Remat : Fold::None;
            });
        }
        if (opt_) schedule();
        for (Table& t : tables_) {
            t.at = a_.pos();
            for (Block* x : t.to) branch_to(x, 0, Fix::Word);
        }
        reach();
        for (const Table& t : tables_)
            for (usize use : t.uses) {
                out_.table_uses.push_back({u32(use), u32(t.at)});
                aim_at_table(reinterpret_cast<char*>(a_.code.data()) + use, i64(t.at) - i64(use), 8);
            }
        for (const Fix& x : fixes_) {
            i64 off = i64(block_pos_[x.block]) - i64(x.at);
            if (x.kind == Fix::Word) out_.code_words.push_back({u32(x.at), u32(block_pos_[x.block])});
            else if (x.kind == Fix::Branch) a_.set(x.at, a_.at(x.at) | b_off(off));
            else if (x.kind == Fix::Jump) a_.set(x.at, a_.at(x.at) | j_off(off));
            else a_.set(x.at, auipc(S0, u32(off + 0x800) >> 12)), a_.set(x.at + 4, jalr(ZERO, S0, i32(off)));
        }
    }
    Vec<Pair<u32, u32>> pinned_;
    void schedule() {
        const usize n = a_.code.size();
        Vec<u8> stop(n + 1, 0);
        for (usize at : block_pos_) stop[at / 4] = 1;
        for (usize k = 0; k < n; ++k) { // jumps within what one instruction became
            const u32 w = a_.code[k], op = w & 0x7F;
            if (op == 0x63 && branch_offset(w)) stop[usize(i64(k) + branch_offset(w) / 4)] = 1;
            if (op == 0x6F && jump_offset(w)) stop[usize(i64(k) + jump_offset(w) / 4)] = 1;
        }
        for (auto [first, end] : pinned_) std::fill(stop.begin() + first, stop.begin() + end, 2);
        Scheduler s(a_.code, stop);
        s.run();
        Vec<u32> now(n + 1, 0);
        for (usize k = 0; k < n; ++k) now[s.from[k]] = u32(k);
        for (DataFix& d : out_.data) d.at = now[d.at / 4] * 4;
    }
    // A branch reaches 4 KB: one with farther to go becomes the opposite branch over a jump. A jump reaches 1 MB: beyond that it is two
    // instructions that go through a register.
    void reach() {
        Vec<u32> far; // those to change, in order
        auto too_far = [&](const Fix& x) {
            const i64 off = i64(block_pos_[x.block]) - i64(x.at);
            return x.kind == Fix::Branch ? !branch_reaches(off) : x.kind == Fix::Jump && !jump_reaches(off);
        };
        for (;;) {
            far.clear();
            for (Fix& x : fixes_)
                if (too_far(x)) far.push_back(u32(x.at));
            if (far.empty()) return;
            sort(far);
            auto moved = [&](usize at) { return at + 4 * usize(std::ranges::lower_bound(far, at) - far.begin()); };
            Vec<u32> code;
            code.reserve(a_.code.size() + far.size());
            for (usize k = 0, next = 0; k < a_.code.size(); ++k) {
                code.push_back(a_.code[k]);
                if (next == far.size() || far[next] != 4 * k) continue;
                const bool jump = (code.back() & 0x7F) == 0x6F;
                if (jump && k)
                    if (u32& over = code[code.size() - 2]; (over & 0x7F) == 0x63 && branch_offset(over) == 8) over = (over & 0x01FFF07F) | b_off(12);
                code.back() = jump ? auipc(S0, 0) : (code.back() ^ 1u << 12) | b_off(8);
                code.push_back(jump ? jalr(ZERO, S0, 0) : jal(ZERO));
                ++next;
            }
            a_.code = std::move(code);
            for (Fix& x : fixes_) {
                const bool changed = x.kind < Fix::Far && std::ranges::binary_search(far, x.at);
                x.at = moved(x.at);
                if (!changed) continue;
                if (x.kind == Fix::Branch) x.at += 4, x.kind = Fix::Jump;
                else x.kind = Fix::Far, out_.has_far_jumps = true;
            }
            for (usize& p : block_pos_) p = moved(p);
            for (Table& t : tables_) {
                t.at = moved(t.at);
                for (usize& use : t.uses) use = moved(use);
            }
            for (auto& [at, align] : out_.as_written) at = u32(moved(at));
            for (DataFix& x : out_.data) x.at = u32(moved(x.at));
            for (CallFix& x : out_.calls) x.at = u32(moved(x.at));
            for (CallFix& x : out_.table_calls) x.at = u32(moved(x.at));
        }
    }
};

void emit_call(FuncCode& out, Function* g) {
    if (!g) return out.a.ins(ebreak());
    out.calls.push_back({u32(out.a.pos()), g});
    out.a.ins(jal(RA));
}

// Labels for the functions written by hand.
struct Hand {
    Asm& a;
    usize ahead(Cc cc, u32 x, u32 y) {
        a.ins(branch(cc, x, y));
        return a.pos() - 4;
    }
    void bind(usize at) { a.set(at, a.at(at) | b_off(i64(a.pos()) - i64(at))); }
    void back(usize to, Cc cc, u32 x, u32 y) { a.ins(branch(cc, x, y) | b_off(i64(to) - i64(a.pos()))); }
};

// A copy of a2 bytes from a1 to a0 with aligned accesses only, upwards, or downwards from the ends. The cursors are a3 and
// a1, and the copy is done when a3 reaches a4.
void emit_block_copy(Asm& a, bool down) {
    Hand h{a};
    const u32 to = 13, from = 11, end = 14, last = 15, x = 16, y = 17, bits = 28, rest = 29, held = 30, z = 31;
    const i32 sign = down ? -1 : 1;
    // `to` has not reached `limit`. Signed, because nothing may be copied from null to null: its limit is -31.
    auto again = [&](usize loop, u32 limit) { down ? h.back(loop, Cc::Lt, limit, to) : h.back(loop, Cc::Lt, to, limit); };
    auto over = [&](u32 limit) { return down ? h.ahead(Cc::Ge, limit, to) : h.ahead(Cc::Ge, to, limit); };
    auto at = [&](i32 k, i32 size) { return down ? -size * (k + 1) : size * k; };
    auto step = [&](i32 n) { a.ins(addi(from, from, sign * n)), a.ins(addi(to, to, sign * n)); };
    auto byte = [&] {
        a.ins(load(0, false, x, from, at(0, 1)));
        step(1);
        a.ins(store(0, x, to, down ? 0 : -1));
    };
    a.ins(mv(to, A0));
    a.ins(alu(Alu::Add, false, end, A0, 12));
    if (down) a.ins(alu(Alu::Add, false, from, from, 12)), a.ins(mv(to, end)), a.ins(mv(end, A0));
    a.ins(alu(Alu::Or, false, x, to, from));
    a.ins(andi(x, x, 7));
    usize aligned = h.ahead(Cc::Eq, x, ZERO);
    a.ins(sltiu(x, 12, 16));
    usize few = h.ahead(Cc::Ne, x, ZERO);
    a.ins(andi(x, to, 7));
    usize whole = h.ahead(Cc::Eq, x, ZERO), loop = a.pos();
    byte();
    a.ins(andi(x, to, 7));
    h.back(loop, Cc::Ne, x, ZERO);
    h.bind(whole);
    a.ins(andi(bits, from, 7));
    usize same = h.ahead(Cc::Eq, bits, ZERO);

    // Each word is put together from the two around it.
    a.ins(alu(Alu::Sub, false, from, from, bits));
    a.ins(slli(false, bits, bits, 3));
    a.ins(alu(Alu::Sub, false, rest, ZERO, bits));
    a.ins(addi(last, end, -7 * sign));
    a.ins(load(3, true, held, from, 0));
    loop = a.pos();
    a.ins(load(3, true, y, from, 8 * sign));
    step(8);
    a.ins(alu(Alu::Srl, false, x, down ? y : held, bits));
    a.ins(alu(Alu::Sll, false, z, down ? held : y, rest));
    a.ins(alu(Alu::Or, false, x, x, z));
    a.ins(mv(held, y));
    a.ins(store(3, x, to, down ? 0 : -8));
    again(loop, last);
    a.ins(srli(false, bits, bits, 3));
    a.ins(alu(Alu::Add, false, from, from, bits));
    usize ragged = h.ahead(Cc::Eq, ZERO, ZERO);

    h.bind(aligned), h.bind(same);
    a.ins(addi(last, end, -31 * sign));
    usize short_ = over(last);
    loop = a.pos();
    const u32 r[4] = {x, y, bits, rest};
    for (i32 k = 0; k < 4; ++k) a.ins(load(3, true, r[k], from, at(k, 8)));
    for (i32 k = 0; k < 4; ++k) a.ins(store(3, r[k], to, at(k, 8)));
    step(32);
    again(loop, last);
    h.bind(short_);
    a.ins(addi(last, end, -7 * sign));
    usize tail = over(last);
    loop = a.pos();
    a.ins(load(3, true, x, from, at(0, 8)));
    step(8);
    a.ins(store(3, x, to, down ? 0 : -8));
    again(loop, last);
    h.bind(few), h.bind(ragged), h.bind(tail);
    usize none = over(end);
    loop = a.pos();
    byte();
    again(loop, end);
    h.bind(none);
    a.ins(ret());
}

void emit_memset(Asm& a) {
    Hand h{a};
    const u32 to = 13, end = 14, last = 15, x = 16;
    auto fill = [&](u32 limit, i32 bytes, u32 size) {
        usize none = h.ahead(Cc::Geu, to, limit), loop = a.pos();
        for (i32 k = 0; k < bytes; k += 1 << size) a.ins(store(size, 11, to, k));
        a.ins(addi(to, to, bytes));
        h.back(loop, Cc::Ltu, to, limit);
        h.bind(none);
    };
    a.ins(mv(to, A0));
    a.ins(alu(Alu::Add, false, end, A0, 12));
    a.ins(sltiu(x, 12, 16));
    usize few = h.ahead(Cc::Ne, x, ZERO);
    a.ins(zext_b(11, 11));
    for (u32 n : {8, 16, 32}) a.ins(slli(false, x, 11, n)), a.ins(alu(Alu::Or, false, 11, 11, x));
    a.ins(addi(last, A0, 7));
    a.ins(andi(last, last, -8));
    fill(last, 1, 0);
    a.ins(addi(last, end, -31));
    fill(last, 32, 3);
    a.ins(addi(last, end, -7));
    fill(last, 8, 3);
    h.bind(few);
    fill(end, 1, 0);
    a.ins(ret());
}

// A jmp_buf: s0 to s11, ra, sp, fs0 to fs11, then whether the signal mask was saved, and the mask.
void jump_buffer(Asm& a, bool save) {
    i32 at = 0;
    auto each = [&](u32 r, bool fp) {
        if (fp) a.ins(save ? fstore(3, r, A0, at) : fload(3, r, A0, at));
        else a.ins(save ? store(3, r, A0, at) : load(3, true, r, A0, at));
        at += 8;
    };
    for (bool fp : {false, true}) {
        for (u32 k = 0; k < 12; ++k) each(k < 2 ? 8 + k : 16 + k, fp);
        if (!fp) each(RA, false), each(SP, false);
    }
}

bool emit_handwritten(Function* f, const Module& m, FuncCode& out) {
    if (!f->is_runtime || f->user_body) return false;
    Asm& a = out.a;
    Hand h{a};
    const String& n = f->name;
    if (n == "setjmp" || n == "sigsetjmp") {
        const bool masks = n == "sigsetjmp" && !target_os_bare;
        a.ins(store(3, masks ? 11 : ZERO, A0, 26 * 8));
        if (masks) {
            usize no = h.ahead(Cc::Eq, 11, ZERO);
            a.ins(mv(S1, A0));
            a.ins(addi(12, A0, 27 * 8));
            a.ins(mv(A0, ZERO));
            a.ins(mv(11, ZERO));
            a.ins(addi(13, ZERO, 8));
            a.ins(addi(A7, ZERO, 135));
            a.ins(ecall());
            a.ins(mv(A0, S1));
            h.bind(no);
        }
        jump_buffer(a, true);
        a.ins(mv(A0, ZERO));
        a.ins(ret());
        return true;
    }
    if (n == "longjmp") {
        jump_buffer(a, false);
        a.ins(sltiu(A0, 11, 1));
        a.ins(alu(Alu::Add, true, A0, A0, 11));
        a.ins(ret());
        return true;
    }
    if (n == "__ftl_sig_tramp" && !target_os_bare) { // The address of the handler (0) or of the code that ends it (1).
        a.ins(mv(S0, A0));
        a.ins(auipc(A0, 0));
        a.ins(branch(Cc::Eq, S0, ZERO) | b_off(8));
        a.ins(addi(A0, A0, 24));
        a.ins(addi(A0, A0, 20));
        a.ins(ret());
        a.ins(addi(SP, SP, -16));
        a.ins(store(3, RA, SP, 0));
        emit_call(out, find_function(m, "__ftl_sig_dispatch"));
        a.ins(load(3, true, RA, SP, 0));
        a.ins(addi(SP, SP, 16));
        a.ins(ret());
        a.ins(addi(A7, ZERO, 139));
        a.ins(ecall());
        a.ins(ebreak());
        return true;
    }
    if (f->params.size() == 3 && (n == "memcpy" || n == "memset" || n == "memmove")) {
        if (n == "memset") return emit_memset(a), true;
        usize down = 0;
        if (n == "memmove") a.ins(alu(Alu::Sub, false, S0, A0, 11)), down = h.ahead(Cc::Ltu, S0, 12);
        emit_block_copy(a, false);
        if (down) h.bind(down), emit_block_copy(a, true);
        return true;
    }
    if (n == "__ftl_vdso_call") {
        a.ins(jalr(ZERO, 12, 0));
        return true;
    }
    if (n == "__ftl_fnptr_raw") {
        a.ins(lui(S0, 0x10000));
        usize no = h.ahead(Cc::Ltu, A0, S0);
        a.ins(mv(S1, A0));
        for (u32 k = 0; k < 5; ++k) a.ins(mv(A0 + k, A0 + k + 1));
        a.ins(jalr(ZERO, S1, 0));
        h.bind(no);
        a.ins(mv(A0, ZERO));
        a.ins(fmv_from_int(1, A0, ZERO));
        a.ins(ret());
        return true;
    }
    if (n == "__ftl_clone" || n == "__ftl_spawn_clone") {
        a.ins(mv(S0, 15));
        a.ins(mv(S1, 13));
        a.ins(mv(13, 14));
        a.ins(mv(14, S1));
        a.ins(addi(A7, ZERO, 220));
        a.ins(ecall());
        usize child = h.ahead(Cc::Eq, A0, ZERO);
        a.ins(ret());
        h.bind(child);
        a.ins(mv(A0, S0));
        emit_call(out, find_function(m, n == "__ftl_clone" ? "__ftl_thread_main" : "__ftl_spawn_child"));
        a.ins(ebreak());
        return true;
    }
    return false;
}

// Writes the function's code again with 16-bit instructions wherever there is one. The branches in it are finished; what the
// linker fills in and the jump tables stay whole.
void shorten(FuncCode& fc) {
    if (fc.has_far_jumps) return; // over a megabyte, and those pairs would have to be decoded too
    const Vec<u32> code = std::move(fc.a.code);
    const usize n = code.size();
    Vec<u32> at(n + 1, 0);
    Vec<u16> half(n, 0);
    Vec<u8> whole(n, 0), aligned(n, 0), stays(n, 0);
    for (auto [p, align] : fc.as_written) stays[p / 4] = 1, aligned[p / 4] = u8(align);
    for (const DataFix& d : fc.data) whole[d.at / 4] = 1;
    for (const CallFix& c : fc.calls) whole[c.at / 4] = 1;
    for (usize k = 0; k < fc.code_words.size(); ++k) {
        const usize w = fc.code_words[k].first / 4;
        whole[w] = 1;
        if (!k || fc.code_words[k - 1].first / 4 + 1 != w) aligned[w] = 4;
    }
    for (usize j = 0; j < 3; ++j) {
        for (const auto& use : fc.table_uses) whole[use.first / 4 + j] = 1;
        for (const CallFix& c : fc.table_calls) whole[c.at / 4 + j] = 1;
    }
    auto is_jump = [&](usize i) { return (code[i] & 0x7F) == 0x6F; };
    auto goes = [&](usize i) { return !whole[i] && ((code[i] & 0x7F) == 0x63 || is_jump(i)); };
    auto target = [&](usize i) { return usize(i64(i) + (is_jump(i) ? jump_offset(code[i]) : branch_offset(code[i])) / 4); };
    for (usize i = 0; i < n; ++i)
        if (stays[i]) continue;
        else if (goes(i)) half[i] = is_jump(i) ? !(code[i] >> 7 & 31) : has_short_branch(code[i]);
        else if (!whole[i]) half[i] = u16(short_form(code[i]));
    // The processor reads eight bytes at a time, from a multiple of eight. A short loop starts at one if it then needs one read less.
    Vec<u32> loop_end(n, 0);
    for (usize i = 0, inner = 0; i < n; ++i)
        if (goes(i) && target(i) <= i) {
            const usize t = target(i);
            if (t >= inner && i - t < 10 && !stays[t]) loop_end[t] = u32(i); // nothing comes into inline assembly
            inner = max(inner, t + 1);
        }
    auto start = [&](usize i, u32 p) {
        if (aligned[i]) p = (p + aligned[i] - 1) & ~(aligned[i] - 1u);
        if (!loop_end[i]) return p;
        u32 bytes = 0;
        for (usize k = i; k <= loop_end[i]; ++k) bytes += half[k] ? 2 : 4;
        return (p % 8 + bytes + 7) / 8 > (bytes + 7) / 8 ? (p + 7) & ~7u : p;
    };
    for (bool again = true; again;) {
        u32 p = 0;
        for (usize i = 0; i < n; ++i) {
            p = start(i, p);
            at[i] = p;
            p += half[i] ? 2 : 4;
        }
        at[n] = p, again = false;
        for (usize i = 0; i < n; ++i) {
            if (!half[i] || !goes(i)) continue;
            const i32 off = i32(at[target(i)] - at[i]), most = is_jump(i) ? 2048 : 256;
            if (off < -most || off >= most) half[i] = 0, again = true;
        }
    }
    Vec<u16> out(at[n] / 2, u16(short_form(nop())));
    if (out.size() % 2) out.push_back(u16(short_form(nop())));
    for (usize i = 0; i < n; ++i) {
        if (i) // the space before a loop is run through: as few instructions as possible
            for (u32 p = at[i - 1] + (half[i - 1] ? 2 : 4); p + 4 <= at[i]; p += 4) out[p / 2] = u16(nop()), out[p / 2 + 1] = u16(nop() >> 16);
        u32 w = half[i] ? half[i] : code[i];
        if (goes(i)) {
            const i32 off = i32(at[target(i)] - at[i]);
            if (half[i]) w = is_jump(i) ? short_jump(off) : short_branch(w = code[i], off);
            else w = is_jump(i) ? (w & 0xFFF) | j_off(off) : (w & 0x01FFF07F) | b_off(off);
        }
        out[at[i] / 2] = u16(w);
        if (!half[i]) out[at[i] / 2 + 1] = u16(w >> 16);
    }
    fc.a.code.resize(out.size() / 2);
    if (n) std::memcpy(fc.a.code.data(), out.data(), out.size() * 2);
    for (DataFix& d : fc.data) d.at = at[d.at / 4];
    for (CallFix& c : fc.calls) c.at = at[c.at / 4];
    for (CallFix& c : fc.table_calls) c.at = at[c.at / 4];
    for (auto& [from, to] : fc.code_words) from = at[from / 4], to = at[to / 4];
    for (auto& [use, table] : fc.table_uses) {
        use = at[use / 4], table = at[table / 4];
        aim_at_table(reinterpret_cast<char*>(fc.a.code.data()) + use, i64(table) - i64(use), 8);
    }
}

void generate(Function* f, const Module& m, const CodegenOptions& opts, FuncCode& out) {
    codegen_fn = f->name.c_str();
    if ((out.handwritten = emit_handwritten(f, m, out))) { // the first one counts its own instructions
        if (opts.optimize && f->name != "__ftl_sig_tramp") shorten(out);
        return;
    }
    if (!f->fnptr_table.empty()) {
        out.functions.assign(f->fnptr_table.begin(), f->fnptr_table.end());
        return out.a.code.resize(out.functions.size());
    }
    if (f->naked_asm)
        for (const Inst* i : insts_of(*f))
            if (is_asm(i, AsmOp::NakedBlob)) {
                const auto& bytes = m.strings[asm_arg(i)];
                if (bytes.size() % 4) fatal("rv64: the assembly in {} is not whole instructions", codegen_fn);
                out.a.code.resize(bytes.size() / 4);
                if (!bytes.empty()) std::memcpy(out.a.code.data(), bytes.data(), bytes.size());
                return;
            }
    FuncGen(*f, m, out, opts.optimize).run();
    if (opts.optimize) shorten(out);
}

u64 target_key(const Module&, const Function&) { return tls_bound <= 2048; }
void note_profile(FuncCode&, bool, bool) {}
void hash_code(FuncCode&) {}

String encode_code(const FuncCode& fc, CodeRefs& refs, const Vec<Vec<u8>>& consts) {
    String out;
    // Never reused: which functions such code calls depends on the module, not on the body its key has.
    if (fc.handwritten || !fc.code_words.empty() || !fc.table_calls.empty() || !fc.functions.empty()) return out;
    code_put(out, fc.a.code.size());
    out.append(reinterpret_cast<const char*>(fc.a.code.data()), fc.a.pos());
    code_put(out, fc.data.size());
    for (const DataFix& d : fc.data) {
        const bool own = d.index < 0 && !d.is_string;
        i32 k = own ? -1 - d.index : (d.is_string ? refs.strings : refs.globals).find(d.index);
        if (k < 0) return {};
        code_put(out, u64(d.at) | u64(u8(d.kind)) << 32 | u64(d.is_string) << 40 | u64(own) << 41);
        code_put(out, u64(k));
        code_put(out, u64(d.addend));
    }
    code_put(out, fc.calls.size());
    for (const CallFix& c : fc.calls) {
        i32 k = refs.callees.find(c.target);
        if (k < 0) return {};
        code_put(out, u64(c.at) | u64(k) << 32);
    }
    put_consts(out, consts);
    return out;
}

bool decode_code(StringView in, const CodeRefs& refs, FuncCode& fc, Vec<Vec<u8>>& consts) {
    u64 n = 0;
    if (!code_get(in, n) || n > in.size() / 4) return false;
    fc.a.code.resize(n);
    if (n) std::memcpy(fc.a.code.data(), in.data(), n * 4);
    in.remove_prefix(n * 4);
    if (!code_get(in, n) || n > in.size() / 24) return false;
    fc.data.reserve(n);
    for (u64 k = 0; k < n; ++k) {
        u64 bits, index, addend;
        if (!code_get(in, bits) || !code_get(in, index) || !code_get(in, addend)) return false;
        const bool is_string = bits >> 40 & 1, own = bits >> 41 & 1;
        const Vec<i32>& list = (is_string ? refs.strings : refs.globals).list;
        if (index >= (own ? u64{INT32_MAX} : list.size()) || (!own && list[index] < 0)) return false;
        if (u64(u32(bits)) + 4 > fc.a.pos() || u8(bits >> 32) > u8(RelocKind::RvTpLo12)) return false;
        fc.data.push_back({u32(bits), own ? -1 - i32(index) : list[index], i64(addend), is_string, RelocKind(u8(bits >> 32))});
    }
    if (!code_get(in, n) || n > in.size() / 8) return false;
    fc.calls.reserve(n);
    for (u64 k = 0; k < n; ++k) {
        u64 c;
        if (!code_get(in, c) || c >> 32 >= refs.callees.size() || u64(u32(c)) + 4 > fc.a.pos()) return false;
        fc.calls.push_back({u32(c), refs.callees.list[c >> 32]});
    }
    return get_consts(in, consts)
        && std::ranges::all_of(fc.data, [&](const DataFix& d) { return d.index >= 0 || d.is_string || usize(-1 - d.index) < consts.size(); });
}

}

struct ExecutableState {
    FuncCode entry;
    i32 tcb = -1;
    MemoContext memo;
};

Executable::Executable(const CodegenOptions& opts) : opts_(opts), s_(new ExecutableState) {}
Executable::~Executable() { delete s_; }

// Without an operating system: the code at the start of RAM, where the boot ROM jumps to, and behind it the code for traps.
static void bare_start(FuncCode& out, IR::Module& m, i32 tcb) {
    constexpr u32 mstatus = 0x300, mie = 0x304, mtvec = 0x305, mepc = 0x341, fcsr = 3, mret = 0x30200073;
    Asm& a = out.a;
    IR::Function* init = find_function(m, target_start_hook.data());
    auto call = [&](IR::Function* f) {
        out.calls.push_back({u32(a.pos()), f});
        a.ins(auipc(RA, 0));
        a.ins(jalr(RA, RA, 0));
    };
    a.li(SP, i64(bare_ram + bare_ram_size));
    a.ins(csrrw(ZERO, mie, ZERO));
    a.ins(lui(S0, 2)); // mstatus.FS: the float registers can be used
    a.ins(csrrs(ZERO, mstatus, S0));
    a.ins(csrrw(ZERO, fcsr, ZERO));
    const usize vector = a.pos();
    a.ins(auipc(S0, 0));
    a.ins(addi(S0, S0, 0));
    a.ins(csrrw(ZERO, mtvec, S0));
    out.addr(TP, tcb, 0, false);
    a.ins(mv(A0, ZERO));
    call(init);
    a.ins(mv(A0 + 1, A0));
    a.ins(addi(A0, ZERO, 1));
    a.ins(addi(A0 + 2, A0 + 1, 16));
    if (m.main) call(m.main);
    call(find_function(m, "__ftl_exit"));
    a.ins(ebreak());

    // The frame that Slopcore's SDK has: x1 to x31 at 8 * k, the float registers that a call may change from 256 on, fcsr at 416.
    constexpr i32 frame = 432;
    a.set(vector + 4, addi(S0, S0, i32(a.pos() - vector)));
    a.ins(addi(SP, SP, -frame));
    auto registers = [&](bool save) {
        for (u32 r = 1; r < 32; ++r)
            if (r != SP) a.ins(save ? store(3, r, SP, i32(8 * r)) : load(3, true, r, SP, i32(8 * r)));
    };
    auto floats = [&](bool save) {
        i32 at = 256;
        for (u32 r = 0; r < 32; ++r)
            if (r < 8 || (r >= 10 && r < 18) || r >= 28) a.ins(save ? fstore(3, r, SP, at) : fload(3, r, SP, at)), at += 8;
    };
    registers(true);
    a.ins(addi(S0, SP, frame));
    a.ins(store(3, S0, SP, 8 * SP));
    floats(true);
    a.ins(csrrs(S0, fcsr, ZERO));
    a.ins(store(3, S0, SP, 416));
    a.ins(mv(A0, SP));
    call(init);
    a.ins(csrrw(ZERO, mepc, A0));
    floats(false);
    a.ins(load(3, true, S0, SP, 416));
    a.ins(csrrw(ZERO, fcsr, S0));
    registers(false);
    a.ins(addi(SP, SP, frame));
    a.ins(mret);
}

void Executable::begin(IR::Module& m) {
    m_ = &m;
    FuncCode& entry = s_->entry;
    Asm& a = entry.a;
    Function* exit_fn = find_function(m, "__ftl_exit");
    s_->tcb = add_tcb_global(m);
    if (memo_on) s_->memo.find(m);
    tls_bound = 64;
    for (const IR::Global& g : m.globals)
        if (g.tls) tls_bound += u64{g.size} + g.align;
    if constexpr (target_os_bare) return bare_start(entry, m, s_->tcb);
    entry.addr(TP, s_->tcb, 0, false);
    a.ins(load(3, true, A0, SP, 0));
    a.ins(addi(11, SP, 8));
    a.ins(alu(Alu::Sh3add, false, 12, A0, 11));
    a.ins(addi(12, 12, 8));
    for (usize g = 0; g < m.globals.size(); ++g)
        if (m.globals[g].name == "environ" || m.globals[g].name == "__ftl_envp") {
            entry.addr(S0, i32(g), 0, false);
            a.ins(store(3, 12, S0, 0));
        }
    for (Function* f : {m.main, exit_fn}) {
        if (!f) continue;
        entry.calls.push_back({u32(a.pos()), f});
        a.ins(auipc(RA, 0));
        a.ins(jalr(RA, RA, 0));
    }
    a.ins(ebreak());
}

Executable::CodeFacts Executable::code_facts(const IR::Function& f) {
    return {u32(static_cast<const FuncCode*>(f.code)->a.pos()), 0, 0};
}

// Where each function lies, in instructions, and behind it a long jump to each callee that is `reach` bytes or more away.
struct Layout {
    Vec<usize> start;
    Vec<Vec<IR::Function*>> far;
    usize size = 0;
};
static Layout lay_out(const IR::Module& m, usize entry, i64 reach) {
    Layout l;
    usize n = m.funcs.size();
    l.start.resize(n), l.far.resize(n);
    auto place = [&] {
        l.size = entry;
        for (usize k = 0; k < n; ++k) {
            usize al = max<u32>(16, m.funcs[k]->align) / 4;
            l.start[k] = (l.size + al - 1) / al * al;
            m.funcs[k]->text_pos = i64(4 * l.start[k]);
            usize words = static_cast<const FuncCode*>(m.funcs[k]->code)->a.code.size();
            if (words) l.size = l.start[k] + words + 2 * l.far[k].size();
        }
    };
    place();
    if (i64(4 * l.size) < reach) return l;
    for (usize k = 0; k < n; ++k)
        for (const CallFix& c : static_cast<const FuncCode*>(m.funcs[k]->code)->calls)
            if (std::abs(c.target->text_pos - m.funcs[k]->text_pos - c.at) >= reach && !contains(l.far[k], c.target))
                l.far[k].push_back(c.target);
    place();
    return l;
}

void Executable::write(const char* path) {
    IR::Module& m = *m_;
    LinkImage link;
    link.tcb = s_->tcb;
    link.debug = opts_.debug, link.input = opts_.input, link.cxx = opts_.cxx;
    link.symbols = opts_.symbols;
    Vec<u32> text = std::move(s_->entry.a.code);
    auto add = [&](usize base, const Vec<DataFix>& data, const IR::Function* f) {
        for (const DataFix& d : data) {
            i32 index = d.index < 0 && !d.is_string ? f->local_const_globals[-1 - d.index] : d.index;
            link.relocs.push_back({u32(base + d.at), d.kind, d.is_string, index, d.addend});
        }
    };
    auto call = [&](usize at, IR::Function* to, RelocKind kind) { link.relocs.push_back({u32(at), kind, false, -1, 0, to}); };
    add(0, s_->entry.data, nullptr);
    for (const CallFix& c : s_->entry.calls) call(c.at, c.target, RelocKind::RvCall);
    // What only jumps on to a function gives its place in a table to that one.
    for (IR::Function* f : m.funcs)
        for (IR::Function*& to : static_cast<FuncCode*>(f->code)->functions)
            if (const auto& c = *static_cast<const FuncCode*>(to->code); c.a.code.size() == 1 && c.calls.size() == 1) to = c.calls[0].target;
    // The long jumps push the functions apart, so a program near the limit may need a shorter reach.
    Layout l;
    i64 reach = (i64{1} << 20) - 4096;
    for (bool fits = false; !fits; reach -= reach / 8) {
        l = lay_out(m, text.size(), reach);
        fits = true;
        for (usize k = 0; k < m.funcs.size() && fits; ++k)
            for (const CallFix& c : static_cast<const FuncCode*>(m.funcs[k]->code)->calls)
                if (!jump_reaches(c.target->text_pos - m.funcs[k]->text_pos - c.at) && !contains(l.far[k], c.target)) fits = false;
    }
    text.reserve(l.size);
    for (usize k = 0; k < m.funcs.size(); ++k) {
        IR::Function* f = m.funcs[k];
        Unique<FuncCode> owned(static_cast<FuncCode*>(f->code));
        f->code = nullptr;
        FuncCode& fc = *owned;
        if (func_code_cache) func_code_cache->fresh.push_back(std::move(fc.cached));
        if (fc.a.code.empty()) continue;
        link.code_align = max(link.code_align, max<u32>(16, f->align));
        text.resize(l.start[k], nop());
        usize base = text.size() * 4, jumps = base + fc.a.pos();
        text.insert(text.end(), fc.a.code.begin(), fc.a.code.end());
        add(base, fc.data, f);
        for (const CallFix& c : fc.calls) {
            auto far = std::ranges::find(l.far[k], c.target);
            if (far == l.far[k].end()) call(base + c.at, c.target, RelocKind::RvJal);
            else {
                u8* at = reinterpret_cast<u8*>(text.data()) + base + c.at;
                u32 w;
                std::memcpy(&w, at, 4);
                w |= j_off(i64(jumps + 8 * usize(far - l.far[k].begin())) - i64(base + c.at));
                std::memcpy(at, &w, 4);
            }
        }
        for (IR::Function* to : l.far[k]) {
            call(text.size() * 4, to, RelocKind::RvCall);
            text.push_back(auipc(S1, 0));
            text.push_back(jalr(ZERO, S1, 0));
        }
        for (const CallFix& c : fc.table_calls)
            aim_at_table(reinterpret_cast<char*>(text.data()) + base + c.at, c.target->text_pos - i64(base + c.at), 8);
        for (usize n = 0; n < fc.functions.size(); ++n) link.relocs.push_back({u32(base + 4 * n), RelocKind::FuncAbs32, false, -1, 0, fc.functions[n]});
        for (auto [at, to] : fc.code_words)
            link.relocs.push_back({u32(base + at), RelocKind::Abs32Code, false, -1, i64(base + to)});
    }
    link.code = reinterpret_cast<u8*>(text.data()), link.code_size = text.size() * 4;
    write_executable(path, link, m);
}

}
