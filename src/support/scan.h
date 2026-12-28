// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

#pragma once
#if defined(__x86_64__) && !defined(FTL_LEX_SWAR)
#include <emmintrin.h>
#elif defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#endif

#include "support/containers.h"

namespace Ftl {

namespace ScanDetail {
#if defined(__aarch64__) && defined(__ARM_NEON)
#define FTL_SCAN_NEON 1
// Four bits for each byte.
inline u64 nibbles(uint8x16_t m) {
    return vget_lane_u64(vreinterpret_u64_u8(vshrn_n_u16(vreinterpretq_u16_u8(m), 4)), 0);
}
// Without this Clang turns the way out of a search loop into a conditional select on p. Then each step waits for the
// comparison of the one before, about 14 cycles, where a branch would be predicted.
[[gnu::always_inline]] inline void keep_branch(const char*& p) { __asm__("" : "+r"(p)); }
#endif
#if !defined(__x86_64__) || defined(FTL_LEX_SWAR)
constexpr u64 ones = 0x0101010101010101, tops = 0x8080808080808080;
inline u64 equal_bytes(const char* p, char c) {
    u64 w;
    std::memcpy(&w, p, 8);
    w ^= ones * u8(c);
    return ~(((w & ~tops) + ~tops) | w) & tops;
}
#endif
template <int N>
inline const char* scan(const char* p, const char* e, char a, char b, char c) {
#if defined(__x86_64__) && !defined(FTL_LEX_SWAR)
    if (e - p >= 16) {
        const __m128i va = _mm_set1_epi8(a), vb = _mm_set1_epi8(b), vc = _mm_set1_epi8(c);
        do {
            __m128i w = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p));
            __m128i m = _mm_cmpeq_epi8(w, va);
            if constexpr (N > 1) m = _mm_or_si128(m, _mm_cmpeq_epi8(w, vb));
            if constexpr (N > 2) m = _mm_or_si128(m, _mm_cmpeq_epi8(w, vc));
            u32 z = u32(_mm_movemask_epi8(m));
            if (z) return p + __builtin_ctz(z);
            p += 16;
        } while (e - p >= 16);
    }
#elif defined(__aarch64__) && defined(__ARM_NEON)
    if (e - p >= 16) {
        const uint8x16_t va = vdupq_n_u8(u8(a)), vb = vdupq_n_u8(u8(b)), vc = vdupq_n_u8(u8(c));
        do {
            uint8x16_t w = vld1q_u8(reinterpret_cast<const u8*>(p));
            uint8x16_t m = vceqq_u8(w, va);
            if constexpr (N > 1) m = vorrq_u8(m, vceqq_u8(w, vb));
            if constexpr (N > 2) m = vorrq_u8(m, vceqq_u8(w, vc));
            if (u64 z = nibbles(m)) return p + std::countr_zero(z) / 4;
            p += 16;
            keep_branch(p);
        } while (e - p >= 16);
    }
#else
    auto hit = [&](u64 w, char x) {
        w ^= ones * u8(x);
        return (w - ones) & ~w & tops;
    };
    for (u64 w; e - p >= 8; p += 8) {
        std::memcpy(&w, p, 8);
        u64 z = hit(w, a) | (N > 1 ? hit(w, b) : 0) | (N > 2 ? hit(w, c) : 0);
        if (z) return p + std::countr_zero(z) / 8;
    }
#endif
    for (; p < e; ++p) {
        char x = *p;
        bool in = x == a || (N > 1 && x == b) || (N > 2 && x == c);
        if (in) return p;
    }
    return e;
}
}

inline const char* find_byte(const char* p, const char* e, char a) { return ScanDetail::scan<1>(p, e, a, a, a); }
inline const char* find_byte(const char* p, const char* e, char a, char b) {
    return ScanDetail::scan<2>(p, e, a, b, b);
}
inline const char* find_byte(const char* p, const char* e, char a, char b, char c) {
    return ScanDetail::scan<3>(p, e, a, b, c);
}
inline usize count_byte(const char* p, const char* e, char c) {
#if defined(__x86_64__) && !defined(FTL_LEX_SWAR)
    usize n = 0;
    const __m128i vc = _mm_set1_epi8(c), zero = _mm_setzero_si128();
    auto hits = [&](const char* q) { return _mm_cmpeq_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(q)), vc); };
    while (e - p >= 32) {
        const char* stop = p + min<usize>(usize(e - p) / 32, 255) * 32;
        __m128i lo = zero, hi = zero;
        for (; p < stop; p += 32) lo = _mm_sub_epi8(lo, hits(p)), hi = _mm_sub_epi8(hi, hits(p + 16));
        __m128i sums = _mm_add_epi64(_mm_sad_epu8(lo, zero), _mm_sad_epu8(hi, zero));
        n += usize(_mm_cvtsi128_si32(sums)) + usize(_mm_extract_epi16(sums, 4));
    }
    return n + usize(std::count(p, e, c));
#elif defined(__aarch64__) && defined(__ARM_NEON)
    usize n = 0;
    const uint8x16_t vc = vdupq_n_u8(u8(c));
    auto hits = [&](const char* q) { return vceqq_u8(vld1q_u8(reinterpret_cast<const u8*>(q)), vc); };
    while (e - p >= 64) {
        const char* stop = p + min<usize>(usize(e - p) / 64, 127) * 64;
        uint8x16_t lo = vdupq_n_u8(0), hi = lo;
        // Each step adds at most 2 to a byte.
        for (; p < stop; p += 64)
            lo = vsubq_u8(lo, vaddq_u8(hits(p), hits(p + 16))), hi = vsubq_u8(hi, vaddq_u8(hits(p + 32), hits(p + 48)));
        n += usize(vaddlvq_u8(lo)) + usize(vaddlvq_u8(hi));
    }
    return n + usize(std::count(p, e, c));
#else
    constexpr u64 pairs = 0x00ff00ff00ff00ff;
    usize n = 0;
    while (e - p >= 8) {
        u64 sums = 0;
        for (const char* stop = p + min<usize>(usize(e - p) / 8, 255) * 8; p < stop; p += 8)
            sums += ScanDetail::equal_bytes(p, c) >> 7;
        n += usize(((sums & pairs) + (sums >> 8 & pairs)) * 0x0001000100010001 >> 48);
    }
    return n + usize(std::count(p, e, c));
#endif
}

inline usize count_lines(StringView s) { return count_byte(s.data(), s.data() + s.size(), '\n'); }

#ifdef FTL_SCAN_NEON
namespace ScanDetail {
// The first place in [p, e) that `hit` marks, given 16 bytes and the 16 bytes one further on; both must be there to
// read, so the last 16 or fewer places are left to the caller, who goes on at p.
template <class Hit>
inline const char* find_where(const char*& p, const char* e, Hit&& hit) {
    auto at = [&](const char* q) {
        return hit(vld1q_u8(reinterpret_cast<const u8*>(q)), vld1q_u8(reinterpret_cast<const u8*>(q + 1)));
    };
    for (; e - p > 32; p += 32, keep_branch(p)) {
        uint8x16_t m = at(p), n = at(p + 16);
        if (!vget_lane_u64(vreinterpret_u64_u32(vqmovn_u64(vreinterpretq_u64_u8(vorrq_u8(m, n)))), 0)) continue;
        if (u64 z = nibbles(m)) return p + std::countr_zero(z) / 4;
        return p + 16 + std::countr_zero(nibbles(n)) / 4;
    }
    return nullptr;
}
}
#endif

// The first place from p on where a is followed by b, both before e.
inline const char* find_pair(const char* p, const char* e, char a, char b) {
#ifdef FTL_SCAN_NEON
    const uint8x16_t va = vdupq_n_u8(u8(a)), vb = vdupq_n_u8(u8(b));
    if (const char* q = ScanDetail::find_where(p, e, [&](uint8x16_t w, uint8x16_t n) {
            return vandq_u8(vceqq_u8(w, va), vceqq_u8(n, vb));
        }))
        return q;
#endif
    for (; (p = find_byte(p, e, a)) + 1 < e; ++p)
        if (p[1] == b) return p;
    return e;
}
// The first c from p on that starts a word; the text starts at b.
inline const char* find_word_start(const char* p, const char* e, const char* b, char c) {
    auto part = [](char x) { return (x >= 'a' && x <= 'z') || (x >= 'A' && x <= 'Z') || (x >= '0' && x <= '9') || x == '_'; };
#ifdef FTL_SCAN_NEON
    if (p < e && *p == c && (p == b || !part(p[-1]))) return p;
    const uint8x16_t vc = vdupq_n_u8(u8(c)), low = vdupq_n_u8(0x20), a = vdupq_n_u8('a'), zero = vdupq_n_u8('0'),
                     under = vdupq_n_u8('_'), letters = vdupq_n_u8(26), digits = vdupq_n_u8(10);
    if (const char* q = ScanDetail::find_where(p, e, [&](uint8x16_t w, uint8x16_t n) {
            uint8x16_t in = vorrq_u8(vcltq_u8(vsubq_u8(vorrq_u8(w, low), a), letters),
                                     vorrq_u8(vcltq_u8(vsubq_u8(w, zero), digits), vceqq_u8(w, under)));
            return vbicq_u8(vceqq_u8(n, vc), in);
        }))
        return q + 1;
#endif
    for (; (p = find_byte(p, e, c)) < e; ++p)
        if (p == b || !part(p[-1])) return p;
    return e;
}
// The first '#', '`' or '::' from p on. The second ':' may be at e or later, but before end.
inline const char* find_hash_tick_or_scope(const char* p, const char* e, const char* end) {
#ifdef FTL_SCAN_NEON
    const uint8x16_t hash = vdupq_n_u8('#'), tick = vdupq_n_u8('`'), colon = vdupq_n_u8(':');
    if (const char* q = ScanDetail::find_where(p, e, [&](uint8x16_t w, uint8x16_t n) {
            return vorrq_u8(vorrq_u8(vceqq_u8(w, hash), vceqq_u8(w, tick)),
                            vandq_u8(vceqq_u8(w, colon), vceqq_u8(n, colon)));
        }))
        return q;
#endif
    for (; (p = find_byte(p, e, '#', ':', '`')) < e; ++p)
        if (*p != ':' || (p + 1 < end && p[1] == ':')) return p;
    return e;
}
// The first '#', '%:', '//' or '/*' from p on.
inline const char* find_directive_or_comment(const char* p, const char* e) {
#ifdef FTL_SCAN_NEON
    const uint8x16_t hash = vdupq_n_u8('#'), percent = vdupq_n_u8('%'), colon = vdupq_n_u8(':'),
                     slash = vdupq_n_u8('/'), star = vdupq_n_u8('*');
    if (const char* q = ScanDetail::find_where(p, e, [&](uint8x16_t w, uint8x16_t n) {
            return vorrq_u8(vceqq_u8(w, hash),
                            vorrq_u8(vandq_u8(vceqq_u8(w, percent), vceqq_u8(n, colon)),
                                     vandq_u8(vceqq_u8(w, slash), vorrq_u8(vceqq_u8(n, slash), vceqq_u8(n, star)))));
        }))
        return q;
#endif
    for (; (p = find_byte(p, e, '#', '%', '/')) < e; ++p)
        if (*p == '#' || (p + 1 < e && (*p == '%' ? p[1] == ':' : p[1] == '/' || p[1] == '*'))) return p;
    return e;
}
// Whether one of the two quotes is between the start of p's line, or `from` if that is later, and p.
inline bool quote_before(const char* p, const char* from) {
#ifdef FTL_SCAN_NEON
    const uint8x16_t nl = vdupq_n_u8('\n'), one = vdupq_n_u8('\''), two = vdupq_n_u8('"');
    for (; p - from >= 16; p -= 16, ScanDetail::keep_branch(p)) {
        uint8x16_t w = vld1q_u8(reinterpret_cast<const u8*>(p - 16));
        uint8x16_t q = vorrq_u8(vceqq_u8(w, one), vceqq_u8(w, two));
        if (u64 z = ScanDetail::nibbles(vorrq_u8(q, vceqq_u8(w, nl))))
            return ScanDetail::nibbles(q) >> (60 - std::countl_zero(z) / 4 * 4) & 1;
    }
#endif
    for (; p > from && p[-1] != '\n'; --p)
        if (p[-1] == '"' || p[-1] == '\'') return true;
    return false;
}

// text.find(word, from)
inline usize find_text(StringView text, StringView word, usize from = 0) {
#ifdef FTL_SCAN_NEON
    if (word.size() < 2 || from > text.size() || text.size() - from < word.size()) return text.find(word, from);
    // Compares two characters of the word that are rare in source code, and looks closer where both fit.
    static constexpr auto common = [] {
        Array<u8, 256> r{};
        StringView by_use = " etnirsaol_ducpm,fh();:-g0=1b*\nv.\"xy/k2>w<{}&'3T#I4SAE[]5NRC6+8DLOPM!97FB|?UGVXHq%zjKJWYZ\\Q~^@`$";
        for (usize k = 0; k < by_use.size(); ++k) r[u8(by_use[k])] = u8(255 - k);
        return r;
    }();
    usize i = 0, j = 1;
    if (common[u8(word[j])] < common[u8(word[i])]) std::swap(i, j);
    for (usize k = 2; k < word.size(); ++k) {
        u8 c = common[u8(word[k])];
        if (c < common[u8(word[i])]) j = i, i = k;
        else if (c < common[u8(word[j])]) j = k;
    }
    const uint8x16_t vi = vdupq_n_u8(u8(word[i])), vj = vdupq_n_u8(u8(word[j]));
    const char *p = text.data() + from, *last = text.data() + text.size() - word.size();
    auto at = [&](const char* q) {
        return vandq_u8(vceqq_u8(vld1q_u8(reinterpret_cast<const u8*>(q + i)), vi),
                        vceqq_u8(vld1q_u8(reinterpret_cast<const u8*>(q + j)), vj));
    };
    for (; last - p >= 63; p += 64, ScanDetail::keep_branch(p)) {
        uint8x16_t m[4] = {at(p), at(p + 16), at(p + 32), at(p + 48)};
        uint8x16_t any = vorrq_u8(vorrq_u8(m[0], m[1]), vorrq_u8(m[2], m[3]));
        if (!vget_lane_u64(vreinterpret_u64_u32(vqmovn_u64(vreinterpretq_u64_u8(any))), 0)) [[likely]] continue;
        for (usize b = 0; b < 4; ++b)
            for (u64 z = ScanDetail::nibbles(m[b]) & 0x1111111111111111; z; z &= z - 1) {
                const char* q = p + b * 16 + std::countr_zero(z) / 4;
                if (std::memcmp(q, word.data(), word.size()) == 0) return usize(q - text.data());
            }
    }
    return text.find(word, usize(p - text.data()));
#else
    return text.find(word, from);
#endif
}
// The same for many short pieces of a text: from p to e, where the text goes on up to `end`, which may be read, too. The
// word has two or more characters. e if there is none.
inline const char* find_text_in(const char* p, const char* e, const char* end, StringView word) {
    const usize last = word.size() - 1;
#ifdef FTL_SCAN_NEON
    const uint8x16_t a = vdupq_n_u8(u8(word[0])), b = vdupq_n_u8(u8(word[last]));
    for (; p + last < e && usize(end - p) >= last + 16; p += 16) {
        const uint8x16_t both = vandq_u8(vceqq_u8(vld1q_u8(reinterpret_cast<const u8*>(p)), a),
                                         vceqq_u8(vld1q_u8(reinterpret_cast<const u8*>(p + last)), b));
        for (u64 z = ScanDetail::nibbles(both) & 0x1111111111111111; z; z &= z - 1) {
            const char* q = p + std::countr_zero(z) / 4;
            if (q + last >= e) return e;
            if (std::memcmp(q, word.data(), word.size()) == 0) return q;
        }
    }
#endif
    if (p + last >= e) return e;
    const usize at = StringView(p, usize(e - p)).find(word);
    return at == StringView::npos ? e : p + at;
}
inline bool has_text(StringView text, StringView word) { return find_text(text, word) != StringView::npos; }

}
