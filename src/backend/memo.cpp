// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

#include <fcntl.h>
#include <unistd.h>

#include "backend/memo.h"

namespace Ftl::Backend {

namespace {

void key_u64(KeyWords& h, u64 v) { h.add_u64(v); }
template <class List>
void key_bytes(KeyWords& h, const List& v) {
    h.field(StringView(reinterpret_cast<const char*>(v.data()), v.size() * sizeof(v[0])));
}

void key_pieces(KeyWords& h, const Function& f) {
    h.add_u64(f.ret_pieces.size());
    for (const Function::RetPiece& r : f.ret_pieces)
        key_u64(h, u64(r.offset) | u64(u8(r.mem)) << 8 | u64(r.sign) << 16);
    h.add_u64(f.arg_pieces.size());
    for (const Function::ArgPiece& a : f.arg_pieces)
        key_u64(h, u64(a.param) | u64(a.align) << 8 | u64(a.p.offset) << 16 | u64(u8(a.p.mem)) << 24
                       | u64(a.p.sign) << 32);
}

u64 key_flags(const Function& f) {
    return u64(f.writes_other) | u64(f.raises_isa) << 1 | u64(f.avx512_target) << 2 | u64(f.is_runtime) << 3 | u64(f.grows) << 4
         | u64(f.declared_inline) << 5 | u64(f.in_class) << 6 | u64(f.always_inline) << 7 | u64(f.never_entered) << 8
         | u64(f.reg_ret) << 9 | u64(f.has_call_hi) << 10 | u64(f.weak_inline) << 11
         | u64(u8(f.allocator)) << 16 | u64(f.attrs) << 24 | u64(u8(f.dispatch_arg)) << 40
         | u64(f.ret_align) << 48 | u64(u8(f.ret_ty)) << 56;
}

void key_signature(KeyWords& h, const Function& f) {
    h.field(f.name);
    key_bytes(h, f.no_capture);
    key_u64(h, f.written_params);
    key_u64(h, key_flags(f) | u64(f.reachable) << 12);
    key_bytes(h, f.restrict_params);
    key_bytes(h, f.params);
    key_pieces(h, f);
    key_u64(h, u64(f.byval_plan));
    h.add_u64(f.local_consts.size());
    for (const Vec<u8>& c : f.local_consts) key_bytes(h, c);
}

void key_string(KeyWords& h, const Module& m, i64 s) {
    if (s < 0 || u64(s) >= m.strings.size()) return key_u64(h, ~u64{0});
    h.field(m.strings[s]);
}

void key_global(KeyWords& h, const Module& m, i64 g, bool bytes, const CodeRefs* refs = nullptr) {
    if (g < 0 || u64(g) >= m.globals.size()) return key_u64(h, ~u64{0});
    const Global& x = m.globals[g];
    usize dot = refs ? x.name.find_last_not_of("0123456789") : 0;
    h.field(dot + 1 < x.name.size() && dot && dot != StringView::npos && x.name[dot] == '.' ? StringView(x.name).substr(0, dot) : StringView(x.name));
    if (bytes) key_bytes(h, x.data);
    key_u64(h, u64(x.size) | u64(x.align) << 32);
    key_u64(h, u64(x.zero) | u64(x.tls) << 1);
    if (bytes) {
        key_u64(h, x.relocs.size());
        for (const Global::Reloc& r : x.relocs) {
            key_u64(h, r.offset);
            if (!refs || (r.string_index < 0) == (r.global_index < 0))
                key_u64(h, u64(r.string_index)), key_u64(h, u64(r.global_index));
            else if (r.string_index >= 0)
                key_string(h, m, r.string_index), key_u64(h, u64(refs->strings.find(r.string_index)) << 2 | 1);
            else
                key_global(h, m, r.global_index, false, refs), key_u64(h, u64(refs->globals.find(r.global_index)) << 2 | 2);
            key_u64(h, u64(r.addend));
        }
    }
}

template <bool exact>
Hash128 code_key_t(const Function& f, const Module& m, const CodegenOptions& o, StringView salt, CodeRefs& refs,
                   bool portable) {
    static thread_local KeyWords h;
    h.w.clear();
    h.field("ftlc function code 5").field(salt);
    key_u64(h, o.isa & (Avx | Bmi | Bmi2 | Lzcnt)), key_u64(h, target_key(m, f));
    key_u64(h, u64(o.optimize) | u64(o.stack_protector) << 5 | u64(o.frame_pointer) << 9 | u64(o.pie) << 10);
    key_u64(h, u64(m.avx2) | u64(m.zmm) << 1 | u64(m.popcnt) << 2 | u64(m.fma) << 3 | u64(m.avx512) << 4
                   | u64(m.null_checks) << 5 | u64(m.optimize_size) << 6);
    if (f.raises_isa) key_u64(h, f.target_isa);
    key_signature(h, f);
    if constexpr (exact)
        key_u64(h, m.isa), key_u64(h, u64(f.user_body));
    if constexpr (exact)
        if (f.is_runtime && !f.user_body && f.params.size() == 3 && f.name == "memmove")
            key_u64(h, any_of(m.funcs, [](const Function* g) {
                        return g->is_runtime && !g->user_body && g->name == "memcpy" && g->params.size() == 3;
                    }));
    key_u64(h, u64(f.next_id));
    h.add_u64(f.blocks.size());
    for (const Block* b : f.blocks) {
        key_u64(h, u64(b->id) | u64(b->cold) << 32 | u64(b->in_handler) << 33);
        if constexpr (exact)
            key_u64(h, u64(b->dispatch) | u64(b->hint_cold) << 1 | u64(b->vector_loop) << 2), key_u64(h, b->count);
        key_u64(h, u64(b->rpo) | u64(u32(b->loop_depth)) << 32);
        key_u64(h, b->idom ? u64(b->idom->id) : ~u64{0});
        h.add_u64(b->preds.size());
        for (const Block* p : b->preds) key_u64(h, u64(p->id));
        h.add_u64(b->succs.size());
        for (const Block* p : b->succs) key_u64(h, u64(p->id));
        h.add_u64(b->insts.size());
        for (const Inst* i : b->insts) {
            key_u64(h, u64(u8(i->op)) | u64(u8(i->ty)) << 8 | u64(u8(i->mem)) << 16
                           | u64(i->mem_signed) << 24 | u64(i->dead) << 25 | u64(i->nsw) << 26 | u64(i->fresh) << 27
                           | u64(i->lifetime) << 28 | u64(i->boolean) << 29 | u64(i->tbaa) << 32
                           | u64(i->align_log) << 40 | std::min<u64>(i->ops.size(), 0xffff) << 48);
            if (i->ops.size() >= 0xffff) key_u64(h, i->ops.size());
            if constexpr (exact)
                key_u64(h, u64(i->inbounds) | u64(i->unpredictable) << 1 | u64(i->extent) << 2 | u64(i->int_addr) << 3);
            key_u64(h, u64(u32(i->id)) | u64(i->block ? i->block->id : -1) << 32);
            if (i->op == Op::Call) {
                if (!i->callee) key_u64(h, ~u64{0});
                else {
                    usize n = refs.callees.size();
                    auto k = usize(refs.callees.ordinal(i->callee));
                    key_u64(h, u64(k) | u64(i->callee == &f) << 40);
                    if (refs.callees.size() > n) {
                        const Function& c = *i->callee;
                        h.field(c.name);
                        key_u64(h, u64(c.attrs) | u64(c.reg_ret) << 16 | u64(c.is_runtime) << 17
                                       | u64(c.fnptr_table.size()) << 18
                                       | u64(c.fnptr_unchecked) << 63);
                        if constexpr (exact) key_u64(h, u64(u8(c.dispatch_arg)));
                    }
                }
            } else if (!portable
                       || !(i->op == Op::GlobalAddr || i->op == Op::StrAddr || (i->op == Op::VConst && i->imm >= 0))) {
                key_u64(h, u64(i->imm));
            }
            if ((i->op == Op::GlobalAddr || i->op == Op::VConst) && i->imm >= 0) {
                usize n = refs.globals.size();
                key_u64(h, u64(refs.globals.ordinal(i32(i->imm))));
                if (refs.globals.size() > n || i->op == Op::VConst) key_global(h, m, i->imm, i->op == Op::VConst, portable ? &refs : nullptr);
            } else if (i->op == Op::StrAddr) {
                usize n = refs.strings.size();
                key_u64(h, u64(refs.strings.ordinal(i32(i->imm))));
                if (refs.strings.size() > n) key_string(h, m, i->imm);
            } else if (is_asm(i, AsmOp::Blob) || is_asm(i, AsmOp::NakedBlob)) {
                key_string(h, m, asm_arg(i) & ~asm_blob_dual);
            }
            auto op_id = [](const Inst* x) { return x ? u64(u32(x->id)) : u64{0xffffffff}; };
            usize n = i->ops.size(), k = 0;
            for (; k + 1 < n; k += 2) key_u64(h, op_id(i->ops[k]) | op_id(i->ops[k + 1]) << 32);
            if (k < n) key_u64(h, op_id(i->ops[k]));
        }
    }
    h.add_u64(f.switches.size());
    for (const SwitchTable& t : f.switches)
        key_u64(h, u64(t.begin) | u64(t.end) << 32), key_u64(h, u64(t.weights) | u64(t.in_range) << 32);
    h.add_u64(f.switch_cases.size());
    for (const SwitchCase& c : f.switch_cases) key_u64(h, c.lo), key_u64(h, c.hi), key_u64(h, c.succ);
    key_bytes(h, f.switch_weights);
    return Hasher().add(StringView(reinterpret_cast<const char*>(h.w.data()), h.w.size() * 8)).finish();
}
Hash128 code_key(const Function& f, const Module& m, const CodegenOptions& o, StringView salt, CodeRefs& refs,
                 bool portable = false, bool exact = true) {
    return exact ? code_key_t<true>(f, m, o, salt, refs, portable) : code_key_t<false>(f, m, o, salt, refs, portable);
}

}

namespace {
struct RtMemoEntry {
    u64 lo, hi;
    u32 at, size;
};
#ifdef FTLC_RTMEMO_IMAGE
#define FTLC_RTMEMO_INC "rtmemo.inc"
#include FTLC_RTMEMO_INC
#else
constexpr char rtmemo_digest[] = "";
constexpr RtMemoEntry rtmemo_entries[1] = {};
constexpr usize rtmemo_count = 0;
constexpr char rtmemo_bytes[] = "";
constexpr u64 rtmemo_names[1] = {};
constexpr usize rtmemo_name_count = 0;
#endif
#include "ftlc_src_digest.h"
}

FuncMemo* func_memo = nullptr;
Pair<StringView, StringView> runtime_memo_image() {
    return {{reinterpret_cast<const char*>(rtmemo_entries), sizeof rtmemo_entries}, {rtmemo_bytes, sizeof rtmemo_bytes}};
}

void FuncMemo::init() {
    record.clear(), image = verify = false;
    disk.clear();
    if (const char* d = std::getenv("FTLC_OPTMEMO"); d && *d) disk = String(d) + "/" + String(FTLC_SRC_DIGEST).substr(0, 16) + "/";
    if (const char* r = std::getenv("FTLC_RTMEMO_RECORD"); r && *r) {
        record = r;
        write_file_atomically(record + "/digest", FTLC_SRC_DIGEST, true);
    }
    const char* v = std::getenv("FTLC_RTMEMO_VERIFY");
    verify = v && *v && std::strcmp(v, "0") != 0;
    image = rtmemo_count && std::strcmp(rtmemo_digest, FTLC_SRC_DIGEST) == 0;
}

static u64 memo_name(const Function& f, int level) { return Hasher().add(f.name).add_u64(u64(level)).finish().lo; }

constexpr i32 no_global = INT32_MIN;
struct MemoPending {
    u64 name;
    Hash128 key, key_mem;
    CodeRefs refs;
    StringView stored;
    Hash128 stored_key;
    String owned;
    String pack_key;
    bool from_pack = false, exact = false, all_named = false, tls_slot = false;
    Vec<Function*> mem;
    // Runtime functions that passes may call: an exact key has their names, in this order.
    Vec<Function*> calls;
};

static CodeRefs memo_refs_mem(const MemoPending& p) {
    CodeRefs r = p.refs;
    for (Function* g : p.mem) r.callees.ordinal(g);
    return r;
}

static String read_memo_file(const String& path) {
    String out;
    int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return out;
    char buf[65536];
    for (isize n; (n = ::read(fd, buf, sizeof buf)) > 0;) out.append(buf, usize(n));
    ::close(fd);
    return out;
}

static void key_callee_facts(KeyWords& h, const Function& c) {
    h.field(c.name);
    key_u64(h, c.target_isa);
    key_bytes(h, c.no_capture);
    key_u64(h, c.written_params);
    key_u64(h, key_flags(c) | u64(c.exc_entry_clear) << 12 | u64(c.keeps_exc_flag) << 13 | u64(c.exc_always) << 14
                   | u64(c.loops) << 15);
    key_u64(h, u64(c.ret_bool) | u64(c.vec_alloc) << 1 | u64(c.calls_vec_alloc) << 2 | u64(c.user_body) << 3
                   | u64(c.undefined) << 4 | u64(c.tmpl_inst) << 5 | u64(c.naked_asm) << 6 | u64(c.fnptr_thunk) << 7
                   | u64(c.fnptr_unchecked) << 8 | u64(c.may_div) << 9 | u64(c.stack_vectors) << 10
                   | u64(c.calls_setjmp) << 11 | u64(c.fnptr_many) << 12 | u64(c.dispatch_targets) << 16 | u64(c.sret_size) << 32);
    key_bytes(h, c.restrict_params);
    key_bytes(h, c.deref_params);
    key_bytes(h, c.params);
    key_pieces(h, c);
    h.add_u64(c.fnptr_table.size());
    for (const Function* t : c.fnptr_table) h.field(t ? StringView(t->name) : StringView());
}

static void key_reached_globals(KeyWords& h, const Module& m, const CodeRefs& refs) {
    const Vec<i32>& named = refs.globals.list;
    Vec<i32> reached = named;
    UnorderedMap<i32, usize> seen;
    for (i32 g : named) seen.try_emplace(g, seen.size());
    for (usize k = 0; k < reached.size(); ++k) {
        auto g = usize(reached[k]);
        const Global& x = m.globals[g];
        if (k >= named.size())
            key_global(h, m, reached[k], true, &refs), key_u64(h, u64(x.readonly) | u64(x.lazy_guard) << 1);
        if (!x.readonly && (g >= m.written_globals.size() || m.written_globals[g])) continue;
        for (const Global::Reloc& r : x.relocs)
            if (r.global_index >= 0) {
                auto [it, fresh] = seen.try_emplace(r.global_index, seen.size());
                key_u64(h, it->second);
                if (fresh) reached.push_back(r.global_index);
            }
    }
}

// The code can name more than the IR did: a string or a global out of a constant table, or a function that a pass calls. An
// exact key has all of them, so they are at the same place for the same key.
static void name_all(MemoPending& p, const Module& m) {
    p.all_named = true;
    Vec<i32> reached = p.refs.globals.list;
    // The key does not say whether the program has that slot: without one, nothing is at its place.
    if (!p.tls_slot) p.refs.globals.append(no_global);
    const usize named = reached.size();
    UnorderedSet<i32> seen(reached.begin(), reached.end());
    for (usize k = 0; k < reached.size(); ++k) {
        const auto g = usize(reached[k]);
        const Global& x = m.globals[g];
        if (!x.readonly && (g >= m.written_globals.size() || m.written_globals[g])) continue;
        for (const Global::Reloc& r : x.relocs)
            if (r.global_index >= 0) {
                if (seen.insert(r.global_index).second) reached.push_back(r.global_index);
            } else if (r.string_index >= 0) p.refs.strings.append(r.string_index);
    }
    for (usize k = named; k < reached.size(); ++k) p.refs.globals.append(reached[k]);
    for (Function* g : p.calls) p.refs.callees.append(g);
}

static String encode_code(const Function& f, const Module& m, MemoPending& p, const FuncCode& code) {
    String out = encode_code(code, p.refs, f.local_consts);
    if (out.empty() && p.exact && !p.all_named) name_all(p, m), out = encode_code(code, p.refs, f.local_consts);
    return out;
}
static bool decode_code(StringView in, const Module& m, MemoPending& p, FuncCode& code, Vec<Vec<u8>>& consts) {
    if (in.empty()) return false;
    if (decode_code(in, p.refs, code, consts)) return true;
    if (!p.exact || p.all_named) return false;
    name_all(p, m), code = FuncCode();
    return decode_code(in, p.refs, code, consts);
}

// A function from the memo: its hash, and the host functions it calls marked as called, as the optimizer would.
static void reused(FuncCode& code) {
    hash_code(code);
    for (const CallFix& c : code.calls)
        if (c.target->undefined)
            std::atomic_ref<bool>(c.target->undefined_called).store(true, std::memory_order_relaxed);
}

bool Executable::memo(IR::Function& f, int level) {
    FuncMemo* fm = func_memo;
    FuncCodeCache* cc = func_code_cache;
    if (level <= 0) cc = nullptr;
    bool disk = fm && !fm->disk.empty(), all = disk || cc;
    if (!fm || !(fm->image || !fm->record.empty() || all) || opts_.debug || opts_.symbols || (!f.c_runtime && !all) || f.profiled
        || !f.local_consts.empty() || f.naked_asm || (m_->asm_fixes && m_->asm_fixes->contains(&f)))
        return false;
    u64 name = memo_name(f, level);
    if (!all && fm->record.empty() && !std::binary_search(rtmemo_names, rtmemo_names + rtmemo_name_count, name)) return false;
    const Module& m = *m_;
    auto* p = new MemoPending;
    p->name = name;
    auto make_key = [&](bool exact) {
        p->refs = CodeRefs();
        p->exact = exact, p->calls.clear();
        Hash128 code = code_key(f, m, opts_, "", p->refs, true, exact);
        static thread_local KeyWords h;
        h.w.clear();
        h.field("ftlc function memo 1").add_u64(code.lo).add_u64(code.hi);
        key_u64(h, u64(level) | u64(sanitize.checks) << 8 | u64(sanitize.abort) << 40);
        key_u64(h, u64(sanitize.trap) | u64(signed_wrap) << 1 | u64(rounding_math) << 2 | u64(profiling) << 3
                       | u64(m.main == &f) << 5 | u64(f.reachable) << 6
                       | u64(sanitize.cxx20_shift) << 7 | u64(plain_char_signed) << 8 | u64(f.o0_vector) << 9);
        key_u64(h, u64(m.exc_flag >= 0));
        key_global(h, m, m.exc_flag, true, &p->refs);
        if (exact) {
            key_callee_facts(h, f);
            key_u64(h, u64(f.may_rem) | u64(f.constant_p) << 1 | u64(f.no_popcnt) << 2 | u64(f.float_selects) << 3
                           | u64(m.gnu_vectors) << 4 | u64(f.align) << 8);
            key_u64(h, f.low_isa);
        }
        bool trig = false, trig2 = false;
        for (Function* c : p->refs.callees.list) {
            if (c->undefined && !target_host_function(c->name)) return false;
            key_callee_facts(h, *c);
            trig |= c->is_runtime && (c->name == "sinf" || c->name == "cosf");
            trig2 |= c->is_runtime && (c->name == "sin" || c->name == "cos");
        }
        for (i32 g : p->refs.globals.list) {
            const Global& x = m.globals[g];
            auto at = [](const Vec<u8>& v, i32 k) {
                return usize(k) < v.size() ? u64(v[k]) : 2;
            };
            key_global(h, m, g, x.readonly || at(m.written_globals, g) != 1, &p->refs);
            key_u64(h, u64(x.readonly) | u64(x.lazy_guard) << 1 | at(m.written_globals, g) << 8
                           | at(m.address_taken_globals, g) << 16);
            for (const Global::Reloc& r : x.relocs)
                if (r.global_index >= 0)
                    key_global(h, m, r.global_index, false, &p->refs), key_u64(h, at(m.written_globals, r.global_index));
                else if (r.string_index >= 0) h.field(m.strings[r.string_index]);
        }
        if (exact) key_reached_globals(h, m, p->refs);
        usize at = 0;
        auto runtime_calls = [&](bool mem, Hasher with) {
            for (const Function* g : s_->memo.calls) {
                int t = g->name == "__ftl_sincosf2" ? trig : g->name == "__ftl_sincos2" ? trig2 : -1;
                if (exact ? !mem && t != 0 : level > 0 && (t >= 0 ? t && !mem : g->name != "__ftl_fd_write" && mem)) {
                    h.field(g->name).add_u64(u64(g->user_body) | u64(g->params.size()) << 1);
                    if (exact) p->calls.push_back(const_cast<Function*>(g));
                }
            }
            return with.add(StringView(reinterpret_cast<const char*>(h.w.data() + at), (h.w.size() - at) * 8)).finish();
        };
        p->key = runtime_calls(false, Hasher()), at = h.w.size();
        p->key_mem = !exact && level > 0 ? runtime_calls(true, Hasher().add_u64(p->key.lo).add_u64(p->key.hi)) : p->key;
        p->mem.clear();
        for (const Function* g : s_->memo.calls)
            if (!exact && level > 0 && (g->name == "memset" || g->name == "memmove")) p->mem.push_back(const_cast<Function*>(g));
        if (exact) p->stored_key = {};
        // The key has every thread-local global by name, so code that needs the slot finds it at the same ordinal.
        p->tls_slot = s_->memo.tls_slot >= 0;
        if (p->tls_slot) p->refs.globals.ordinal(s_->memo.tls_slot);
        return true;
    };
    if (!make_key(!f.c_runtime)) return delete p, false;
    Vec<Vec<u8>> consts;
    for (Hash128 k : {p->key, p->key_mem}) {
        const RtMemoEntry* end = rtmemo_entries + rtmemo_count;
        const RtMemoEntry* e = std::lower_bound(rtmemo_entries, end, k, [](const RtMemoEntry& x, Hash128 k) {
            return x.hi != k.hi ? x.hi < k.hi : x.lo < k.lo;
        });
        if (fm->image && e != end && e->lo == k.lo && e->hi == k.hi) {
            StringView bytes(rtmemo_bytes + e->at, e->size);
            auto* out = new FuncCode;
            const bool with_mem = k == p->key_mem && !p->mem.empty();
            if (!(with_mem ? decode_code(bytes, memo_refs_mem(*p), *out, consts) : decode_code(bytes, m, *p, *out, consts))) {
                delete out;
            } else if (!fm->verify) {
                ++fm->hits;
                reused(*out);
                f.code = out, f.local_consts = std::move(consts);
                delete p;
                return true;
            } else {
                delete out;
                p->stored = bytes, p->stored_key = k;
                break;
            }
        }
        if (level <= 0 || p->key_mem == p->key) break;
    }
    if (all && f.c_runtime && !make_key(true)) return delete p, false;
    if (disk) {
        p->owned = read_memo_file(fm->disk + p->key.hex());
        auto* out = p->owned.empty() ? nullptr : new FuncCode;
        if (out && !decode_code(p->owned, m, *p, *out, consts)) {
            delete out;
        } else if (out && !fm->verify) {
            ++fm->hits;
            reused(*out);
            f.code = out, f.local_consts = std::move(consts);
            delete p;
            return true;
        } else if (out) {
            delete out;
            p->stored = p->owned;
        }
    }
    if (cc && p->stored.empty()) {
        Hash128 k = Hasher().add(cc->salt).add_u64(p->key.lo).add_u64(p->key.hi).finish();
        p->pack_key.assign(16, '\0');
        std::memcpy(p->pack_key.data(), &k.lo, 8);
        std::memcpy(p->pack_key.data() + 8, &k.hi, 8);
        auto it = cc->old.find(p->pack_key);
        auto* out = it == cc->old.end() ? nullptr : new FuncCode;
        if (out && !decode_code(it->second, m, *p, *out, consts)) {
            delete out;
        } else if (out && !cc->verify) {
            ++cc->hits;
            reused(*out);
            out->cached = {std::move(p->pack_key), {}, it->second};
            f.code = out, f.local_consts = std::move(consts);
            delete p;
            return true;
        } else if (out) {
            ++cc->hits;
            delete out;
            p->stored = it->second, p->from_pack = true;
        }
    }
    if (!all && fm->record.empty() && p->stored.empty()) return delete p, false;
    f.memo = p;
    return false;
}

static void memo_done(const Function& f, const Module& m, MemoPending& p, const FuncCode& out) {
    FuncMemo* fm = func_memo;
    if (f.asm_impossible_at) return;
    if (p.stored.empty() && fm->disk.empty() && fm->record.empty()) return;
    CodeRefs mem;
    if (f.byte_loop && !p.mem.empty()) mem = memo_refs_mem(p);
    String now = f.byte_loop && !p.mem.empty() ? encode_code(out, mem, f.local_consts) : encode_code(f, m, p, out);
    Hash128 key = f.byte_loop ? p.key_mem : p.key;
    if (!p.stored.empty()) {
        if (now != p.stored || (p.stored_key != Hash128{} && key != p.stored_key))
            fatal("{} of '{}' differs from its code generated now",
                  p.from_pack ? "FTLC_CACHE_VERIFY: the cached code" : "FTLC_RTMEMO_VERIFY: the memo's code",
                  f.name);
        if (!p.from_pack) ++fm->hits;
        return;
    }
    if (!fm->disk.empty()) write_file_atomically(fm->disk + p.key.hex(), now, true);
    if (!fm->record.empty())
        write_file_atomically(fm->record + "/" + key.hex() + "." + hash128(now).hex(), now, true),
            write_file_atomically(fm->record + "/name-" + Hash128{p.name, 0}.hex().substr(16), key.hex(), true);
}

static void code_of(Function& f, const Module& m, const CodegenOptions& opts, FuncCode& out) {
    FuncCodeCache* c = func_code_cache;
    if (!c || opts.debug || (m.asm_fixes && m.asm_fixes->contains(&f)))
        return generate(&f, m, opts, out);
    CodeRefs refs;
    Hash128 h = code_key(f, m, opts, c->salt, refs);
    String key(16, '\0');
    std::memcpy(key.data(), &h.lo, 8);
    std::memcpy(key.data() + 8, &h.hi, 8);
    auto it = c->old.find(key);
    Vec<Vec<u8>> consts;
    if (it != c->old.end() && decode_code(it->second, refs, out, consts) && consts == f.local_consts) {
        ++c->hits;
        if (c->verify) {
            FuncCode fresh;
            generate(&f, m, opts, fresh);
            String now = encode_code(fresh, refs, f.local_consts), was = encode_code(out, refs, consts);
            if (now != was) {
                usize at = 0;
                while (at < now.size() && at < was.size() && now[at] == was[at]) ++at;
                fatal("FTLC_CACHE_VERIFY: the cached code of '%s' differs from its code generated now (%zu and %zu "
                      "bytes of code, relocations and calls; the first difference at %zu)",
                      f.name.c_str(), was.size(), now.size(), at);
            }
        }
        out.cached = {std::move(key), {}, it->second};
        return;
    }
    out = FuncCode();
    ++c->misses;
    generate(&f, m, opts, out);
    out.cached = {std::move(key), encode_code(out, refs, f.local_consts), {}};
}

void Executable::take(IR::Function& f) {
    auto* code = new FuncCode;
    FuncCode& out = *code;
    f.code = code;
    const bool ran = f.profiled && f.blocks[0]->count, never = f.profiled && !ran;
    auto* p = static_cast<MemoPending*>(f.memo);
    if (p && !p->pack_key.empty()) {
        ++func_code_cache->misses;
        generate(&f, *m_, opts_, out);
        out.cached = {std::move(p->pack_key), f.asm_impossible_at ? String() : encode_code(f, *m_, *p, out), {}};
    } else {
        code_of(f, *m_, opts_, out);
    }
    note_profile(out, ran, never);
    if (ran) ran_.store(true, std::memory_order_relaxed);
    if (p) memo_done(f, *m_, *p, out), delete p, f.memo = nullptr;
    if (!opts_.debug && !opts_.symbols) hash_code(out);
}

}
