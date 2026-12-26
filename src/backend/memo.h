// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

#pragma once
#include "backend/backend.h"

// The function code memo: machine code of the runtime's functions recorded when the compiler is built (docs/build.md),
// and with --cache that of every function of the last compile. backend/memo.cpp has the keys and the lookup; each
// backend with a FuncCode has encode_code and decode_code.
namespace Ftl::Backend {

namespace {

template <class T>
struct Ordinals {
    Vec<T> list;
    UnorderedMap<T, i32> at;
    static constexpr usize few = 16;
    [[nodiscard]] i32 find(T x) const {
        if (list.size() <= few) {
            for (usize k = 0; k < list.size(); ++k)
                if (list[k] == x) return i32(k);
            return -1;
        }
        auto it = at.find(x);
        return it == at.end() ? -1 : it->second;
    }
    i32 ordinal(T x) {
        i32 k = find(x);
        if (k >= 0) return k;
        list.push_back(x);
        if (list.size() == few + 1)
            for (usize j = 0; j < list.size(); ++j) at.emplace(list[j], i32(j));
        else if (list.size() > few + 1) at.emplace(x, i32(list.size() - 1));
        return i32(list.size() - 1);
    }
    [[nodiscard]] usize size() const { return list.size(); }
};

struct CodeRefs {
    Ordinals<i32> globals, strings;
    Ordinals<IR::Function*> callees;
};

struct KeyWords {
    Vec<u64> w;
    KeyWords& add_u64(u64 v) {
        w.push_back(v);
        return *this;
    }
    KeyWords& field(StringView s) {
        w.push_back(s.size());
        usize at = w.size();
        w.resize(at + (s.size() + 7) / 8, 0);
        if (!s.empty()) std::memcpy(w.data() + at, s.data(), s.size());
        return *this;
    }
};

// What a function's code can refer to that its IR does not name yet: the runtime functions passes insert calls to, and
// on macOS the global that holds the key of the thread-local storage (-1: none).
struct MemoContext {
    Vec<const IR::Function*> calls;
    i32 tls_slot = -1;
    void find(const IR::Module& m) {
        calls.clear();
        for (const IR::Function* g : m.funcs)
            if (g->is_runtime
                && (g->name == "memset" || g->name == "memmove" || g->name == "__ftl_sincosf2" || g->name == "__ftl_sincos2"
                    || g->name == "__ftl_fd_write"))
                calls.push_back(g);
        tls_slot = -1;
        if constexpr (target_os_macos)
            for (usize g = 0; g < m.globals.size() && tls_slot < 0; ++g)
                if (m.globals[g].name == "__ftl_tls_slot") tls_slot = i32(g);
    }
};

void code_put(String& out, u64 v) { out.append(reinterpret_cast<const char*>(&v), 8); }
bool code_get(StringView& in, u64& v) {
    if (in.size() < 8) return false;
    std::memcpy(&v, in.data(), 8);
    in.remove_prefix(8);
    return true;
}

}

}
