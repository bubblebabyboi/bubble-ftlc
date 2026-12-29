// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

// The helper for one large C file pauses at the end of it, with all of the file parsed. When only the bodies of some functions
// have changed, these are read again there, and everything else is ready: src/driver/keep_headers.cpp.
//
// At the end of the file a body can find more than at its own place. So give_up() when a word in it is declared, defined or
// undefined again further down, and take the structs that the file completes further down back to declared ones until it is read.

#include "front/parser_impl.h"

namespace Ftl {

// A declaration outside of all functions, which begins at this token. What only a body declares is not known to the others: ~0.
void Parser::note_name(u32 name, usize at) {
    if ((fn_ && at != ~0u) || in_runtime() || resumed || tu_count_ + 1 < header_pause->units) return;
    if (name >= declared_at_.size()) declared_at_.resize(name + 4096);
    declared_at_[name] = u32(at);
}

// The definition of what this file declares the same way before says nothing new, if it is not a constant.
void Parser::note_declarator(u32 name, Type* ty, const DeclSpec& ds) {
    const bool known = name < declared_at_.size() && declared_at_[name];
    const bool plain = known && !ds.is_inline && !ds.is_typedef && !ds.align && (is(Tok::Semi) || is(Tok::Assign) || is(Tok::LBrace));
    if (const Entry* e = plain ? lookup(name) : nullptr) {
        const Func* f = e->kind == EntryKind::Func ? static_cast<Func*>(e->p) : nullptr;
        LexResult::AttrRec attrs = attrs_in(ds.from, pos_);
        attrs.at = 0, attrs.fn &= u16(~(FnAttr::NoInline | (f ? f->attrs : 0)));
        Type* before = f ? f->ty : e->kind == EntryKind::Var && !c_decl_const_ ? static_cast<Var*>(e->p)->ty : nullptr;
        if (before && !before->noproto && attrs == LexResult::AttrRec{} && same_type(before, ty)) return;
    }
    note_name(name, fn_ ? ~0u : ds.from);
}

void Parser::note_struct(Type* t) {
    if (!fn_ && !in_runtime()) completed_.push_back({t, u32(pos_)});
}

// The body of a function in a file that a helper has paused at the end of, or is about to.
void Parser::edited_body(Func* f, Vec<Var*>& params, const DeclSpec& ds) {
    HeaderPause& hp = *header_pause;
    const usize open = pos_, globals = prog_.globals.size();
    const int counter = static_counter_;
    const u32 strings = u32(lx_.strings.size());
    function_body(f, params);
    if (resumed || tu_count_ + 1 < hp.units || in_runtime()) return;
    // These leave something behind that another body cannot take back.
    if ((ds.is_inline && !ds.is_static) || (f->attrs & (FnAttr::Weak | FnAttr::Naked | FnAttr::GnuInline))
        || toks_[ds.from - 1].line == toks_[ds.from].line)
        return;
    for (usize k = open; k < pos_; ++k)
        if (toks_[k].kind == Tok::KwExtern) return;
    bodies_.push_back({f, u32(ds.from), u32(pos_), u32(globals), counter, {strings, u32(lx_.strings.size())}});
    hp.functions.push_back({toks_[ds.from].line, toks_[open].loc(), toks_[pos_ - 1].loc()});
}

// Reads the changed functions, whose tokens are here, up to `end`.
void Parser::read_edited(usize end) {
    HeaderPause& hp = *header_pause;
    struct Statics {
        usize at;
        Vec<Var*> old, now;
    };
    Vec<Statics> statics;
    auto take_statics = [&](const Func* f) {
        Vec<Var*> v;
        for (const FnStatic& s : fn_statics_)
            if (s.fn == f) v.push_back(s.var);
        return v;
    };
    // To and from what a struct was before the file completed it.
    struct Later {
        Type* t;
        u32 size = 0, align = 1;
        bool complete = false;
        ThinVec<Field> fields;
        void swap() {
            std::swap(t->size, size), std::swap(t->align, align), std::swap(t->sd->fields, fields);
            t->sd->complete = exchange(complete, bool(t->sd->complete));
            Types::sync_quals(t);
        }
    };
    for (const HeaderPause::Edit& e : hp.edits) {
        const Body& b = bodies_[e.function];
        Func* f = b.f;
        const usize from = pos_;
        Vec<Later> later;
        for (auto [t, at] : completed_)
            if (at > b.at) later.emplace_back(t).swap();
        Statics& s = statics.emplace_back(b.globals, take_statics(f));
        erase_if(fn_statics_, [&](const FnStatic& x) { return x.fn == f; });
        f->body = nullptr, f->lazy = nullptr, f->locals.clear();
        tu_defs_.erase(f), forget_labels(f);
        // Strings that the old body had too keep their places.
        for (usize k = from, old = b.at; toks_[k].kind != Tok::Eof && old < b.end; ++k) {
            if (toks_[k].kind != Tok::StrLit) continue;
            usize j = old;
            while (j < b.end && !(toks_[j].kind == Tok::StrLit && lx_.strings[toks_[j].str] == lx_.strings[toks_[k].str])) ++j;
            if (j < b.end) toks_[k].str = toks_[j].str, old = j + 1;
        }
        Override counter(static_counter_, b.counter);
        old_strings_ = b.strings;
        top_level();
        old_strings_ = {};
        if (!f->body) give_up();
        for (Later& l : later) l.swap();
        s.now = take_statics(f);
        for (usize k = from; k < pos_; ++k)
            if (toks_[k].kind == Tok::Ident && toks_[k].sym < declared_at_.size() && declared_at_[toks_[k].sym] > b.at
                && toks_[k - 1].kind != Tok::Dot && toks_[k - 1].kind != Tok::Arrow)
                give_up();
    }
    while (toks_[end - 1].kind == Tok::Eof) --end;
    if (pos_ != end) give_up();
    // Static variables take the places of those that the old body had. From the last function on: then the others keep theirs.
    auto& all = prog_.globals;
    for (; !statics.empty(); statics.pop_back()) {
        auto& [at, old, now] = statics.back();
        if (!now.empty()) std::erase_if(all, [&](const Var* g) { return std::ranges::contains(now, g); });
        for (usize k = 0; k < max(old.size(), now.size()); ++k) {
            if (k < old.size()) at = usize(std::ranges::find(all, old[k]) - all.begin());
            else all.insert(all.begin() + isize(at), nullptr);
            all[at++] = k < now.size() ? now[k] : nullptr;
        }
    }
}

}
