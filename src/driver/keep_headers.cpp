// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

// --keep-headers: after a compile, a helper process compiles the same file up to its last #include and waits there. The
// next compile of the file with the same options sends it the rest of the file. The helper forks, and the new process
// goes on from there: src/front/header_pause.h.
//
// On a Mac the helper also watches the file, and starts to compile it when it is saved. The new process then waits before
// it writes anything, until a command asks for just this text. When a header changes, another helper takes its place.
//
// The helper is only a shortcut. If anything is not as it was, the compile is done in the ordinary way, and a new helper
// is started after it.

#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/file.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>
#if defined(__APPLE__) && !defined(__FTLC__)
#include <dispatch/dispatch.h>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <mach/mach_vm.h>
#include <pthread.h>
#include <sys/acl.h>
#include <sys/event.h>
#include <sys/sysctl.h>
#include <sys/mman.h>
#endif

namespace KeepHeaders {
using namespace Ftl;

constexpr int idle_seconds = 600, look_seconds = 15, max_helpers = 4;
// How long one refusal counts. Several in a row count for as long as a helper waits.
constexpr int refusal_seconds = 60;
// So many saved versions in a row that nobody asked for, and the helper waits for the next command.
constexpr int max_unasked = 8;
// After a change to a header, a command that comes at once is not slowed down by a new helper.
constexpr int quiet_ms = 50;
constexpr usize max_watched = 64;
// Without --keep-headers: a compile this short is not worth a helper, unless somebody is editing the file.
constexpr double least_ms = 10, least_edited_ms = 3;
constexpr usize max_memory = usize{512} << 20;
constexpr const char* helper_variable = "FTLC_HEADER_HELPER";
constexpr const char* ordinary_variable = "FTLC_HELD_COMPILE";
constexpr usize max_text = usize{64} << 20;
// A file up to this size is written at once.
constexpr usize one_piece = 4096;

String socket_path;
enum class Mode { Off, Auto, On };
Mode mode = Mode::Off;
bool trace = false, leave_one = false;
// Whether the file was written after the output that this compile replaces, as when somebody edits it. In a build of many
// files, most are not: a helper for each of them would take the processor from the build.
bool edited = false, one_of_many = false;
String output;
int unasked = 0;
// How long the helper before this one had been waiting for a command.
int idle_before = 0;
// A helper for a file that is new, which no command has asked for yet, waits only so long.
constexpr int new_file_seconds = 120;
int new_file = 0;
String cache_dir;
bool one_file = false;
const auto started = std::chrono::steady_clock::now();
// The file that changes from one compile to the next: the source, or for a program of several files the newest of them.
const char* input = nullptr;
bool link = false, from_sources = false, whole_program = false;
// In a helper for a link: the changing file without its source, and where the options of the first file are now.
String same_fields;
usize first_unit = 0;

struct Helper : HeaderPause {
    Track::Recorder own;
    String headers, text, late_includes;
    String edited;  // for a pause at the end: the changed functions
    // The rest of this text, or the functions in it that have changed. False when it does not go on from here.
    bool take(StringView now);
    int listener = -1;
    ino_t socket_id = 0;
};
Helper* helper = nullptr;

// Where a helper that cannot serve this command line says so. The file has a byte for each time in a row.
usize refusals = 0;
constexpr usize max_refusals = 3;
// What a process ends with that cannot compile this version of the file. When something else has changed it is not_now.
constexpr int cannot_serve = 97;
String mark_file(const char* kind) { return socket_path + (link ? "." + hash128(StringView(input)).hex().substr(0, 6) : String()) + kind; }
String refusal() { return mark_file(".no"); }
i64 age(const struct stat& st) { return i64(time(nullptr)) - i64(st.st_mtime); }
usize recent_refusals(struct stat* st) {
    if (lstat(refusal().c_str(), st) != 0) return 0;
    const usize times = std::max<usize>(usize(st->st_size), 1);
    return age(*st) < (times < max_refusals ? refusal_seconds : idle_seconds) ? times : 0;
}
void put_mark(const String& path, usize size) {
    const int f = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    const String text(size, '.');
    static_cast<void>(!write(f, text.data(), text.size()));
    close(f);
}
bool marked(const char* kind) {
    struct stat st;
    return lstat(mark_file(kind).c_str(), &st) == 0 && age(st) < idle_seconds;
}
// Whether a version of the file was one that cannot have what a helper read ahead.
bool nothing_ahead() { return marked(".plain"); }
void refuse(bool ahead) {
    if (ahead) put_mark(mark_file(".plain"), 1);
    else put_mark(refusal(), refusals + 1);
}
void start_helper(const Vec<String>* command = nullptr);
void make_room();
bool later(const timespec& a, const timespec& b) { return a.tv_sec != b.tv_sec ? a.tv_sec > b.tv_sec : a.tv_nsec > b.tv_nsec; }
}

namespace Ftl {
void give_up() {
    using namespace KeepHeaders;
    if (helper && !resumed) {
        // The next one pauses in front of the code, or reads nothing ahead.
        if (helper->at_end) put_mark(mark_file(".front"), 1);
        else refuse(helper->reading);
        if (marked(helper->at_end ? ".front" : ".plain") && (helper->at_end || helper->reading)) KeepHeaders::start_helper();
    }
    _exit(cannot_serve);
}
}

namespace KeepHeaders {
bool ident(char c) { return is_ident_char(c); }

// s.find(word, at) for a word of two or more characters: 16 places at once, by the first and the last of them.
usize find_word(StringView s, StringView word, usize at) {
#if defined(__ARM_NEON)
    const usize last = word.size() - 1;
    const uint8x16_t a = vdupq_n_u8(u8(word[0])), b = vdupq_n_u8(u8(word[last]));
    const u8* p = reinterpret_cast<const u8*>(s.data());
    for (; at + last + 16 <= s.size(); at += 16) {
        const uint8x16_t both = vandq_u8(vceqq_u8(vld1q_u8(p + at), a), vceqq_u8(vld1q_u8(p + at + last), b));
        // Four bits for each place.
        for (u64 m = vget_lane_u64(vreinterpret_u64_u8(vshrn_n_u16(vreinterpretq_u16_u8(both), 4)), 0); m;) {
            const usize k = usize(std::countr_zero(m)) / 4;
            if (std::memcmp(p + at + k, word.data(), word.size()) == 0) return at + k;
            m &= ~(u64{15} << (4 * k));
        }
    }
#endif
    return s.find(word, at);
}

// Whether the word at this place is the name of a directive, or could be.
bool names_directive(StringView s, usize at) {
    if (at && ident(s[at - 1])) return true;
    usize k = at;
    while (k && (s[k - 1] == ' ' || s[k - 1] == '\t')) --k;
    // %: and ??= are other spellings of #.
    const StringView before = s.substr(0, k);
    if (!k || s[k - 1] == '#' || s[k - 1] == '\\' || before.ends_with("%:") || before.ends_with("??=")) return true;
    if (s[k - 1] == '/') return k > 1 && s[k - 2] == '*';
    if (s[k - 1] != '\n' && s[k - 1] != '\r') return false;
    while (k && (s[k - 1] == '\n' || s[k - 1] == '\r')) --k;
    return k && s[k - 1] == '\\';
}

bool has_directive(StringView s, StringView name) {
    for (usize at = 0; (at = find_word(s, name, at)) != StringView::npos; at += name.size())
        if (names_directive(s, at)) return true;
    return false;
}

enum class Line : u8 { Other, Directive, Unclear };

// Whether the word at this place names the directive of its line: # comes first, and no line or comment goes on before it.
Line directive_line(StringView s, usize at) {
    auto blank = [](char c) { return c == ' ' || c == '\t'; };
    if (!names_directive(s, at)) return Line::Other;
    if (at && ident(s[at - 1])) return Line::Unclear;
    while (at && blank(s[at - 1])) --at;
    if (!at || s[at - 1] != '#') return Line::Unclear;
    for (--at; at && blank(s[at - 1]); --at) {}
    if (!at) return Line::Directive;
    if (s[at - 1] == '/') return Line::Unclear;
    if (s[at - 1] != '\n') return Line::Other;
    if (at > 1 && s[at - 2] == '\r') --at;
    return at > 1 && s[at - 2] == '\\' ? Line::Unclear : Line::Directive;
}

// The #includes in the rest of a file, in order. False when one of them is not a plain line with a name.
bool find_late_includes(StringView s, String& found) {
    constexpr StringView word = "include";
    for (usize at = 0; (at = find_word(s, word, at)) != StringView::npos; at += word.size()) {
        const Line l = directive_line(s, at);
        if (l == Line::Unclear) return false;
        if (l == Line::Other) continue;
        const usize q = s.find_first_not_of(" \t", at + word.size());
        if (q == StringView::npos) return false;
        if (s[q] != '"' && s[q] != '<') {
            // A macro names the file. The line has to stay as it is, and the preprocessor gives up when it gets there: such a
            // line is mostly in an #if that is not taken.
            const usize e = std::min(s.find('\n', q), s.size());
            const StringView name = s.substr(q, e - q);
            if (name.find('\\') != StringView::npos || name.find("/*") != StringView::npos) return false;
            found += '?', found += name, found += '\n';
            continue;
        }
        const usize e = s.find(s[q] == '<' ? '>' : '"', q + 1);
        if (e == StringView::npos || s.find('\n', q) < e) return false;
        found += s.substr(q, e + 1 - q), found += '\n';
    }
    return true;
}

// Whether the rest of a file has only pragmas that do nothing but to the tokens after them. `none`: not even that.
bool plain_pragmas(StringView s, bool none = false) {
    constexpr StringView word = "pragma";
    for (usize at = 0; (at = find_word(s, word, at)) != StringView::npos; at += word.size()) {
        // No directive ends with this word.
        const Line l = at && ident(s[at - 1]) ? Line::Other : directive_line(s, at);
        if (l == Line::Unclear) return false;
        if (l == Line::Other) continue;
        const StringView line = s.substr(at + word.size(), s.find('\n', at) - at - word.size());
        if (line.contains('\\')) return false;
        String text;
        for (char c : line)
            if (c != ' ' && c != '\t') text += c;
            else if (!text.empty() && text.back() != ' ') text += ' ';
        auto one_of = [&](InitList<StringView> known) { return any_of(known, [&](StringView w) { return text.starts_with(w); }); };
        if (!one_of({"warn ", "warning(", "warning (", "intrinsic(", "region", "endregion", "mark"})
            && (none || !one_of({"GCC diagnostic ", "clang diagnostic ", "GCC visibility ", "GCC unroll ", "pack(", "pack ("})))
            return false;
    }
    return true;
}

// Words that this file leaves to an ordinary compile.
bool unusual_words(StringView s) {
    return std::ranges::any_of(std::initializer_list<StringView>{"__import", "__load", "__collect", "co_await", "co_yield", "co_return",
                                                                 "contract_assert", "_Pragma", "__ftl_rest_", "__COUNTER__"},
                               [&](StringView w) { return find_word(s, w, 0) != StringView::npos; });
}

// The length of the part of a main file that ends with its last #include, or 0 when the rest has something that this file
// leaves to an ordinary compile. Without an #include before the first code, the part ends at the last line that is outside of
// every #if, as in sqlite3.c: then only the library is ready, but the file is compiled when it is saved like any other.
// The end of a declaration that often stands between #includes and defines nothing, or 0: typedef int number;
usize past_declaration(StringView s, usize at) {
    usize e = at;
    while (e < s.size() && ident(s[e])) ++e;
    const StringView word = s.substr(at, e - at);
    if (word != "typedef" && word != "using" && word != "extern" && word != "struct" && word != "class" && word != "union") return 0;
    e = s.find_first_of(";{}#\"'\\=", e);
    return e != StringView::npos && s[e] == ';' && !s.substr(at, e - at).contains("/*") && !s.substr(at, e - at).contains("//") ? e + 1 : 0;
}

usize header_part(StringView s, String* late = nullptr) {
    usize at = 0, end = 0, line = 0;
    int depth = 0;
    bool pending = false;
    const usize n = s.size();
    auto past_comment = [&](usize k) {
        usize e = s.find("*/", k + 2);
        return e == StringView::npos ? n : e + 2;
    };
    while (at < n) {
        char c = s[at];
        if (!depth && at && s[at - 1] == '\n') line = at;
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            ++at;
            continue;
        }
        if (c == '/' && at + 1 < n && s[at + 1] == '*') {
            at = past_comment(at);
            continue;
        }
        if (c == '/' && at + 1 < n && s[at + 1] == '/') {
            usize e = s.find('\n', at);
            if (e == StringView::npos || s[e - 1] == '\\') break;
            at = e + 1;
            continue;
        }
        if (const usize e = c == '#' ? 0 : past_declaration(s, at)) {
            at = e;
            continue;
        }
        if (c != '#') break;
        usize k = at + 1;
        while (k < n && (s[k] == ' ' || s[k] == '\t')) ++k;
        usize w = k;
        while (k < n && ident(s[k])) ++k;
        StringView word = s.substr(w, k - w);
        for (; k < n && s[k] != '\n'; ++k) {
            if (s[k] == '\\' && k + 1 < n && s[k + 1] == '\n') ++k;
            else if (s[k] == '/' && k + 1 < n && s[k + 1] == '*') k = past_comment(k) - 1;
        }
        if (k >= n) break;
        at = k + 1;
        if (word.starts_with("if")) ++depth;
        else if (word == "endif") --depth;
        else if (word.starts_with("include")) pending = true;
        if (depth < 0) return 0;
        if (pending && !depth) pending = false, end = at;
    }
    if (!end) end = line;
    // Nothing to edit but the #includes: a file that puts a whole program together.
    if (!end || at >= n) return 0;
    StringView rest = s.substr(end);
    String found;
    if (!find_late_includes(rest, found) || !plain_pragmas(rest) || has_directive(rest, "embed")) return 0;
    if (unusual_words(rest)) return 0;
    if (late) *late = std::move(found);
    return end;
}

// Everything in an object file but its source, and the names that the source defines and needs.
String other_fields(Unit u) {
    u.src.clear(), u.defs.clear(), u.undefs.clear();
    return serialize_unit(u);
}

// The source text of the changing file, from what is in it.
bool source_in(const String& bytes, String& text) {
    if (!link || from_sources) return text = bytes, true;
    Unit u;
    if (StringView o = Backend::object_unit_section(bytes); o.empty() || !deserialize_unit(o, u)) return false;
    if (helper && !same_fields.empty() && other_fields(u) != same_fields) return false;
    text = std::move(u.src);
    return true;
}

// Whether a text has `using namespace std` anywhere. A comment counts too: then the parser finds that there is none.
bool names_std_directive(StringView s) {
    constexpr StringView word = "namespace";
    auto past_blanks = [&](usize k) {
        while (k < s.size() && (s[k] == ' ' || s[k] == '\t' || s[k] == '\n' || s[k] == '\r')) ++k;
        return k;
    };
    for (usize at = 0; (at = find_word(s, word, at)) != StringView::npos; at += word.size()) {
        usize from = at;
        while (from && (s[from - 1] == ' ' || s[from - 1] == '\t' || s[from - 1] == '\n' || s[from - 1] == '\r')) --from;
        const usize name = past_blanks(at + word.size());
        if (s.substr(0, from).ends_with("using") && s.substr(name).starts_with("std") && (name + 3 >= s.size() || !ident(s[name + 3]))) return true;
    }
    return false;
}

// A large C file with hardly anything in front of its code: the helper parses all of it, and the next version may differ in the
// bodies of its functions. Not for an object file, which lists all that the source names.
constexpr usize large_file = usize{100} << 10;
bool can_pause_at_end(StringView s, usize headers) {
    return whole_program && s.size() - headers > large_file && headers * 20 < s.size() && s.ends_with('\n') && plain_pragmas(s, true)
        && !Ftl::sanitize.checks && find_word(s, "__builtin_COLUMN", 0) == StringView::npos && !marked(".front");
}

// A text without its comments and empty lines, and the directives in it. Closed: no comment or literal goes on after its end.
// Good: only whole groups of #if, #define, #undef and #error.
struct Plain {
    bool closed = false, good = false, defines = false;
    String text, directives;
    Plain(StringView s) {
        constexpr StringView blank = " \t\r\f\v";
        auto goes_on = [&](StringView t, usize newline) {
            const usize last = t.substr(0, newline).find_last_not_of(blank);
            return last != StringView::npos && t[last] == '\\';
        };
        for (usize k = 0, e; k < s.size(); k = e) {
            const char c = s[k];
            e = k + 1;
            if (c == '"' || c == '\'') {
                if (c == '\'' && k && std::isxdigit(u8(s[k - 1]))) return;  // 1'000
                while (e < s.size() && s[e] != c && s[e] != '\n') e += s[e] == '\\' ? 2 : 1;
                if (e >= s.size() || s[e++] != c) return;
            } else if (s.substr(k, 2) == "//") {
                do e = s.find('\n', e);
                while (e != StringView::npos && goes_on(s, e) && ++e);
                if (e == StringView::npos) return;
                continue;
            } else if (const bool comment = s.substr(k, 2) == "/*"; comment || blank.contains(c)) {
                if (comment && (e = s.find("*/", k + 2)) == StringView::npos) return;
                if (comment) e += 2;
                if (!text.empty() && text.back() != ' ' && text.back() != '\n') text += ' ';
                continue;
            } else if (c == '\n') {
                if (text.ends_with(' ')) text.pop_back();
                if (text.empty() || (text.back() == '\n' && !goes_on(text, text.size() - 1))) continue;
            }
            text += s.substr(k, e - k);
        }
        if (text.contains("%:") || s.contains("??=") || s.contains("??/")) return;
        closed = true;
        int depth = 0;
        for (usize at = 0, end; at < text.size(); at = end) {
            end = at;
            do end = min(text.find('\n', end), text.size() - 1) + 1;
            while (end < text.size() && goes_on(text, end - 1));
            if (text[at] != '#') continue;
            StringView word = StringView(text).substr(at + 1, end - at - 1);
            if (word.starts_with(' ')) word.remove_prefix(1);
            const bool own = word.starts_with("define") || word.starts_with("undef");
            if (word.starts_with("if")) ++depth;
            else if (word.starts_with("endif")) --depth;
            else if (!own && !word.starts_with("error") && !(word.starts_with("el") && depth)) return;
            if (depth < 0) return;
            defines |= own, directives += word;
        }
        good = !depth && !text.contains("__has_include");
    }
};

// The places of the functions in the text. Some get none and cannot change, as with a brace from a macro. But every line number
// in the program has to be in one that can.
void place_functions(Helper& h) {
    StringView s = h.headers;
    Vec<usize> lines{0};
    for (usize k = 0; (k = s.find('\n', k)) != StringView::npos;) lines.push_back(++k);
    const u32 first = h.line - u32(lines.size());
    auto at = [&](SrcLoc l) { return l.line > first && l.line - first < lines.size() ? lines[l.line - first - 1] + l.col - 1 : s.size(); };
    for (HeaderPause::Function& f : h.functions) {
        const usize from = at({f.line, 1}), open = at(f.open), close = at(f.close);
        if (from <= open && open < close && close < s.size() && s[open] == '{' && s[close] == '}'
            && (!s.substr(from, close - from).contains('#') || Plain(s.substr(from, close - from)).good))
            f.from = from, f.body = open + 1, f.to = close + 1;
    }
    for (u32 l : h.line_uses) {
        const usize use = at({l, 1});
        if (use == s.size()) continue;
        auto f = std::ranges::find_if(h.functions, [&](const HeaderPause::Function& x) { return x.from <= use && use < x.to; });
        if (f == h.functions.end()) give_up();
        f->has_line = true;
    }
}

// Where two texts differ first.
usize common(StringView a, StringView b) {
    const usize n = min(a.size(), b.size());
    usize k = 0;
    while (k + 4096 <= n && std::memcmp(a.data() + k, b.data() + k, 4096) == 0) k += 4096;
    while (k < n && a[k] == b[k]) ++k;
    return k;
}

// Finds the functions that have other bodies in this text, for a pause at the end of the file, and those with other line
// numbers. False if anything else is different but comments.
bool find_edits(Helper& h, StringView now) {
    const StringView was = h.headers;
    h.edits.clear(), h.edited.clear();
    const usize n = h.functions.size();
    // Both texts are the same before these, or their difference is known. The next function is k.
    usize a = 0, b = 0, k = 0;
    isize more = 0;  // lines
    auto text = [&](const HeaderPause::Function& f) { return was.substr(f.from, f.to - f.from); };
    auto add = [&](StringView body) {
        h.edits.push_back({h.edited.size(), h.edited.size() + body.size(), u32(isize(h.functions[k].line) + more), u32(k)});
        h.edited += body, h.edited += '\n';
    };
    // Where the new text goes on like the old one does from here.
    auto find = [&](usize from, usize to) {
        const StringView after = was.substr(from);
        if (now.size() >= to + after.size() && now.ends_with(after)) return now.size() - after.size();
        const usize at = now.find(after.substr(0, 200), to);
        return at == StringView::npos ? now.find(after.substr(0, 40), to) : at;
    };
    for (;;) {
        const usize same = common(was.substr(a), now.substr(b)), differ = a + same;
        usize from = a;
        for (; k < n && h.functions[k].to <= differ; ++k)
            if (h.functions[k].to) {
                from = h.functions[k].to;
                if (more && h.functions[k].has_line) add(text(h.functions[k]));
            }
        if (differ == was.size() && b + same == now.size()) return h.rest = h.edited, !unusual_words(h.edited);
        const bool inside = k < n && differ >= h.functions[k].body;
        const usize next = inside ? h.functions[k].to : k < n ? h.functions[k].from : was.size();
        if (inside) from = h.functions[k].from;
        const usize start = b + from - a, end = find(next, b + same);
        if (end == StringView::npos) return false;
        const StringView then = was.substr(from, next - from), body = now.substr(start, end - start);
        const Plain x(then), y(body);
        if (!x.closed || !y.closed) return false;
        if (inside) {
            if (!y.good || !body.ends_with('}') || ((x.defines || y.defines) && x.directives != y.directives)) return false;
            add(body), ++k;
        } else if (x.text != y.text || (end && now[end - 1] != '\n')) return false;
        a = next, b = end, more += std::ranges::count(body, '\n') - std::ranges::count(then, '\n');
    }
}

bool Helper::take(StringView now) {
    if (at_end) return find_edits(*this, now);
    rest = now.substr(headers.size());
    return true;
}

// What the helper compiles: see src/front/header_pause.h.
String paused_text(const String& s, bool cxx) {
    usize at = header_part(s, &helper->late_includes);
    if (!at) give_up();
    helper->at_end = !cxx && can_pause_at_end(s, at);
    if (helper->at_end) at = s.size();
    StringView rest = StringView(s).substr(at);
    helper->rest_uses_std = names_std_directive(rest);
    helper->headers = s.substr(0, at);
    helper->text = s;
    // Edits at the end of a file bring whole functions, some of thousands of lines.
    helper->token_room = helper->at_end ? 100000 : 16384 + rest.size() / 2;
    // A line of room for each string of a rest, and for the lines that it has more. A large file needs less for its size.
    const usize lines = usize(std::ranges::count(rest, '\n')), quotes = usize(std::ranges::count(rest, '"'));
    const usize room = helper->at_end ? 40000 : 4096 + min(4 * lines, usize{40000}) + min(rest.size() / 16, quotes + 100000);
    String out = helper->headers + "#if 1-1\n__ftl_rest_begin\n";
    out += rest;
    out += "\n__ftl_rest_pad\n";
    for (usize k = 0; k < room; ++k) out += "\"\"\n";
    return out + "__ftl_rest_end\n#endif\n";
}

// Puts the edited file of a link after all the others. Not in C++, where the order of the files means more: which definition
// of an inline function counts, what one file finds of the others, when static objects are made.
void pause_link(Vec<Unit>& units, const Options& opt) {
    usize k = 0;
    while (k < opt.inputs.size() && opt.inputs[k] != input) ++k;
    if (units.size() != opt.inputs.size() || k == units.size()) give_up();
    // The checks are on for the whole program when any of the objects asks for them, and the next version may not.
    if (!from_sources && Ftl::sanitize.checks) give_up();
    for (const Unit& u : units)
        if (u.cxx != units[0].cxx || u.member || u.link.debug || u.contracts) give_up();
    header_pause->units = units.size(), header_pause->unit = header_pause->place = k;
    if (!units[0].cxx && k + 1 < units.size()) {
        std::rotate(units.begin() + isize(k), units.begin() + isize(k) + 1, units.end());
        header_pause->unit = units.size() - 1, header_pause->moved = true;
        if (!k) first_unit = units.size() - 1;
    }
    Unit& paused = units[header_pause->unit];
    same_fields = other_fields(paused);
    paused.src = paused_text(paused.src, paused.cxx);
}

// The rest in the place of the old one. What comes after it stays on its lines.
String with_rest(StringView paused, StringView rest) {
    constexpr StringView begin = "\n__ftl_rest_begin\n", pad = "\n__ftl_rest_pad\n", line = "\"\"\n";
    usize a = paused.find(begin), b = paused.find(pad);
    if (a == StringView::npos || b == StringView::npos) give_up();
    a += begin.size();
    const isize more = std::ranges::count(rest, '\n') - std::ranges::count(paused.substr(a, max(a, b) - a), '\n');
    String out(paused.substr(0, a));
    out += rest;
    out += pad;
    b += pad.size();
    for (isize k = more; k < 0; ++k) out += line;
    for (isize k = 0; k < more; ++k, b += line.size())
        if (!paused.substr(b).starts_with(line)) give_up();
    out += paused.substr(b);
    return out;
}

// The text that messages quote. The headers may come after the rest, and stay on their lines. The helper makes the part before
// the rest once, for all versions: that is most of a large program.
struct Shown {
    String text;
    usize before = 0, after = 0, lines = 0;
    void prepare(StringView paused) {
        constexpr StringView last = "\n__ftl_rest_end\n#endif\n";
        const usize a = paused.find("#if 1-1\n__ftl_rest_begin\n"), b = paused.find(last, a);
        if (a == StringView::npos || b == StringView::npos) give_up();
        // At the end of a file, all of it is there again.
        before = a - (helper->at_end ? helper->headers.size() : 0), after = b + last.size();
        lines = usize(std::ranges::count(paused.substr(before, after - before), '\n'));
        text.reserve(paused.size());
        text = paused.substr(0, before);
    }
    void put(StringView paused, StringView rest) {
        if (helper->at_end) rest = helper->text;
        const usize used = usize(std::ranges::count(rest, '\n'));
        if (used >= lines) give_up();
        text.resize(before);
        text += rest;
        text.append(lines - used, '\n');
        text += paused.substr(after);
    }
};

bool write_all(int fd, const void* p, usize n) {
    for (const char* q = static_cast<const char*>(p); n;) {
        ssize_t k = ::write(fd, q, n);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) return false;
        q += k, n -= usize(k);
    }
    return true;
}
bool read_all(int fd, void* p, usize n) {
    for (char* q = static_cast<char*>(p); n;) {
        ssize_t k = ::read(fd, q, n);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) return false;
        q += k, n -= usize(k);
    }
    return true;
}

struct Request {
    u64 size, dir_device, dir_file;
    u32 mask, version;
    Hash128 whole;  // of the bytes of the changing file
    Hash128 file;   // of its name
};
constexpr u32 request_version = 7;
// In its place, from the helper to a new process: no command waits for this one.
constexpr u32 nobody_asked = 0;
struct Answer {
    // done: 2 when the compile began before the command, and 3 when the command has to compile the file itself, but the
    // helper stays: the file has an error, or the messages would come in another order.
    u32 done = 0, status = 0;
    u32 ordinary = 0;  // for the trace: the helper had an ordinary compile do it
    u64 said = 0;
};
// Instead of the outcome: the helper has not compiled this text yet, and the command has to send it.
constexpr u32 send_text = 4;

// The current directory: another one may have its name by now.
void name_directory(Request& q) {
    struct stat st{};
    if (stat(".", &st) == 0) q.dir_device = u64(st.st_dev), q.dir_file = u64(st.st_ino);
}

sockaddr_un address(const String& path) {
    sockaddr_un a{};
    a.sun_family = AF_UNIX;
    if (path.size() < sizeof a.sun_path) std::memcpy(a.sun_path, path.c_str(), path.size() + 1);
    return a;
}

// Every file the headers came from, and every name that was looked for, is as it was.
bool inputs_hold(const Track::Recorder& r, usize from = 0) {
    for (usize k = from; k < r.entries.size(); ++k) {
        const Track::Entry& e = r.entries[k];
        if (e.path == input) continue;
        usize at = e.kind == Track::Read ? e.value.find('@') : String::npos;
        if (at != String::npos && StringView(Track::stat_sig(e.path.c_str(), false)) == StringView(e.value).substr(at + 1))
            continue;
        if (StringView(BuildCache::observe(e)) != StringView(e.value).substr(0, at)) return false;
    }
    return true;
}

usize memory_used() {
    rusage r{};
    getrusage(RUSAGE_SELF, &r);
#if defined(__APPLE__)
    return usize(r.ru_maxrss);
#else
    return usize(r.ru_maxrss) * 1024;
#endif
}

off_t said() {
    struct stat st;
    std::fflush(nullptr);
    return fstat(2, &st) == 0 ? st.st_size : -1;
}
void forget_said() {
    if (said() > 0 && ftruncate(2, 0) != 0) _exit(cannot_serve);
    lseek(2, 0, SEEK_SET);
}

Vec<u64> rehearse(HeaderPause& hp) {
    Vec<u64> used;
    if (Track::recorder->uncacheable || said() != 0) give_up();
    int p[2];
    if (pipe(p) != 0) give_up();
    pid_t pid = fork();
    if (pid < 0) give_up();
    if (!pid) {
        forget_page_helpers();
        close(p[0]);
        hp.report_to = p[1];
        helper->take(helper->text);
        return used;
    }
    close(p[1]);
    for (u64 u; read_all(p[0], &u, sizeof u);) used.push_back(u);
    close(p[0]);
    int status = -1;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    if (WIFEXITED(status) && WEXITSTATUS(status) == cannot_serve) give_up();
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) used.clear();
    forget_said();
    return used;
}
void report(HeaderPause& hp, const Vec<u64>& used) {
    write_all(hp.report_to, used.data(), used.size() * sizeof(u64));
}

[[noreturn]] void leave() {
    struct stat st;
    if (lstat(socket_path.c_str(), &st) == 0 && st.st_ino == helper->socket_id) unlink(socket_path.c_str());
    _exit(0);
}

// The process that will do the next compile. It is made ahead of time, because a new process has to map all of its
// memory again, page by page: it does that while nobody waits for it.
struct Worker {
    pid_t pid = 0;
    int to = -1, from = -1;
    bool ordinary = false;  // an ordinary compile, whose errors count
};
int go_ahead = -1, tell_done = -1;
// What a new process says when all that is left is to write the output.
constexpr u8 ready_to_write = 255;
// Takes in what the last compile left in the cache.
void (*after_compile)(void*) = nullptr;
void* after_compile_arg = nullptr;

// macOS examines a program the first time it starts: it asks Apple's servers about it and looks for malware in it, which takes
// 100 to 250 ms. So when a program was compiled before a command asks for it, the new process writes it to a file next to the
// socket, and the helper starts it from there, but frozen: it ends without having run a single instruction, and macOS examines it
// as always. A command then only has to move the file to its place, where macOS still knows it.
bool check_ahead = false;
// (Not ".app": macOS takes a file with such a name for a bundle.)
String made_by(pid_t pid) { return socket_path + "." + std::to_string(pid) + ".made"; }

struct Go {
    u32 ok, mask;
    u32 begun;  // the compile began before the command
};
// What only this process has looked at, after the fork: the one that waits cannot check it.
Track::Recorder* own_inputs = nullptr;
usize shared_inputs = 0;
// In an ordinary compile that a helper has started: the version of the file that it is about.
String held_version;
bool read_that_version() {
    return held_version.empty() || any_of(own_inputs->entries, [](const Track::Entry& e) {
        return e.kind == Track::Read && e.path == input && e.value.starts_with(held_version);
    });
}

#if defined(__APPLE__) && !defined(__FTLC__)
// Whether the file can take the output's place and be what an ordinary compile writes there.
bool can_move(const String& made, mode_t mask) {
    const usize slash = output.rfind('/');
    const String dir = slash == String::npos ? "." : output.substr(0, slash + 1);
    struct stat there, st;
    if (stat(dir.c_str(), &there) != 0 || lstat(made.c_str(), &st) != 0 || there.st_dev != st.st_dev) return false;
    // A new file takes over the access list and the group of its directory.
    if (acl_t acl = acl_get_file(dir.c_str(), ACL_TYPE_EXTENDED)) return acl_free(acl), false;
    const mode_t mode = 0777 & ~mask;
    if (there.st_gid != st.st_gid && chown(made.c_str(), uid_t(-1), there.st_gid) != 0 && (mode >> 3 & 7) != (mode & 7)) return false;
    return (st.st_mode & 07777) == mode || chmod(made.c_str(), mode) == 0;
}
bool make_ahead(InitList<StringView> parts) {
    const String made = made_by(getpid());
    const int f = open(made.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0777);
    if (f < 0) return false;
    bool good = true;
    for (StringView p : parts) good = good && Ftl::write_all(f, p) == 0;
    return (close(f) == 0 && good) || (unlink(made.c_str()), false);
}
void examine(const String& made) {
    if (access(made.c_str(), X_OK) != 0) return;
    posix_spawn_file_actions_t f;
    posix_spawnattr_t at;
    posix_spawn_file_actions_init(&f), posix_spawnattr_init(&at);
    for (int n : {0, 1, 2}) posix_spawn_file_actions_addopen(&f, n, "/dev/null", O_RDWR, 0);
    posix_spawnattr_setflags(&at, short(POSIX_SPAWN_START_SUSPENDED | POSIX_SPAWN_SETSID | POSIX_SPAWN_CLOEXEC_DEFAULT));
    char* args[] = {const_cast<char*>(made.c_str()), nullptr};
    char* none[] = {nullptr};
    pid_t pid;
    if (posix_spawn(&pid, made.c_str(), &f, &at, args, none) == 0) {
        kill(pid, SIGKILL);
        while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {}
    }
    posix_spawnattr_destroy(&at), posix_spawn_file_actions_destroy(&f);
}
#else
bool can_move(const String&, mode_t) { return false; }
bool make_ahead(InitList<StringView>) { return false; }
void examine(const String&) {}
#endif

// A new process waits here until the one that started it knows that the outcome is good.
void leave_code();
String before_output(InitList<StringView> parts, bool executable) {
    if (go_ahead < 0) return {};
    if (pauses_at_end() && helper->edits.empty()) leave_code();
    String made = executable && check_ahead && make_ahead(parts) ? made_by(getpid()) : String();
    auto none = [&] {
        if (!made.empty()) unlink(made.c_str());
        made.clear();
    };
    write_all(tell_done, &ready_to_write, 1);
    Go go{};
    if (!read_all(go_ahead, &go, sizeof go) || !go.ok) none(), _exit(not_now);
    umask(mode_t(go.mask));
    auto out_of_date = [&] {
        if (go.begun && own_inputs->uncacheable) return true;
        return !read_that_version() || !inputs_hold(*own_inputs, shared_inputs);
    };
    if (own_inputs && out_of_date()) none(), _exit(not_now);
    go_ahead = -1;
    if (!made.empty() && !can_move(made, mode_t(go.mask))) none();
    return made;
}

// An error that comes from reading ahead is none in an ordinary compile.
void failed() {
    if (helper && !resumed && helper->reading) give_up();
}
// Without --cache: the machine code of the last compile's functions. The process that compiled them leaves it in memory
// that it shares with the helper, and the next one takes the code of every function that is still the same.
struct SharedCode {
    static constexpr usize room = usize{64} << 20;
    Atomic<u64> size;  // 0 while the bytes change
    char bytes[8];
};
SharedCode* shared_code = nullptr;
Backend::FuncCodeCache kept_code;
String kept_pack;

void keep_code() {
    void* p = mmap(nullptr, SharedCode::room, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) return;
    shared_code = static_cast<SharedCode*>(p);
    kept_code.salt = "kept headers";
    kept_code.verify = verifies_code();
    Backend::func_code_cache = &kept_code;
    after_compile = [](void*) {
        const usize n = shared_code->size.load(std::memory_order_acquire);
        if (!n) return;
        kept_code.old.clear();
        kept_pack.assign(shared_code->bytes, n);
        if (!BuildCache::decode_pack(kept_pack, kept_code.old)) kept_code.old.clear();
    };
}

void leave_code() {
    if (!shared_code || !kept_code.misses.load()) return;
    const String pack = BuildCache::encode_pack(kept_code.fresh);
    if (pack.size() > SharedCode::room - offsetof(SharedCode, bytes)) return;
    shared_code->size.store(0, std::memory_order_seq_cst);
    std::memcpy(shared_code->bytes, pack.data(), pack.size());
    shared_code->size.store(pack.size(), std::memory_order_release);
}

// The end of a process takes time: the answer need not wait for it.
void done(int status) {
    if (!status && shared_code) say_verified(kept_code);
    if (std::fflush(nullptr) != 0 || std::ferror(stderr)) status = not_now;
    if (u8 s = u8(status); tell_done >= 0) write_all(tell_done, &s, 1);
}

// The errors of a helper need not be those of an ordinary compile, or in the same order. So when a saved version has one, the
// helper also starts an ordinary compile, and that waits with its messages until a command asks for them.
void hold_errors() {
    before_output({}, false);
    done(1);
}
void become_ordinary() {
    own_inputs = Track::recorder = &(new Helper)->own;
    at_failed_end = hold_errors;
}
bool held(const char* v) {
    char color = 0, version[33] = "";
    if (std::sscanf(v, "%c:%d:%d:%32s", &color, &go_ahead, &tell_done, version) != 4) return false;
    diag_set_color(color == '1' ? ColorMode::Always : ColorMode::Never);
    held_version = version;
    unsetenv(ordinary_variable);
    signal(SIGPIPE, SIG_IGN);
    return true;
}
#if defined(__APPLE__) && !defined(__FTLC__)
// With an error, up to this one.
bool ended_with(pid_t pid, int last) {
    siginfo_t how{};
    return waitid(P_PID, id_t(pid), &how, WEXITED | WNOWAIT) == 0 && how.si_code == CLD_EXITED && how.si_status > 0
        && how.si_status <= last;
}
Worker start_ordinary(const Hash128& whole) {
    int p[2], back[2];
    if (pipe(p) != 0) return {};
    if (pipe(back) != 0) return close(p[0]), close(p[1]), Worker{};
    String mark = String(ordinary_variable) + (diag_color() ? "=1:" : "=0:") + std::to_string(p[0]) + ":" + std::to_string(back[1]) + ":" + whole.hex();
    Vec<char*> env, args(main_argv, main_argv + main_argc);
    for (char** e = environ; *e; ++e) env.push_back(*e);
    env.push_back(mark.data()), env.push_back(nullptr), args.push_back(nullptr);
    posix_spawn_file_actions_t f;
    posix_spawnattr_t at;
    posix_spawn_file_actions_init(&f), posix_spawnattr_init(&at);
    for (int n : {0, 1}) posix_spawn_file_actions_addopen(&f, n, "/dev/null", O_RDWR, 0);
    for (int n : {2, p[0], back[1]}) posix_spawn_file_actions_addinherit_np(&f, n);
    posix_spawnattr_setflags(&at, short(POSIX_SPAWN_CLOEXEC_DEFAULT));
    Worker w{0, p[1], back[0], true};
    const bool good = posix_spawn(&w.pid, self_exe(), &f, &at, args.data(), env.data()) == 0;
    posix_spawnattr_destroy(&at), posix_spawn_file_actions_destroy(&f);
    close(p[0]), close(back[1]);
    if (!good) close(w.to), close(w.from), w = {};
    return w;
}
#else
bool ended_with(pid_t, int) { return false; }
Worker start_ordinary(const Hash128&) { return {}; }
#endif

#if defined(__APPLE__) && !defined(__FTLC__)
void warm_memory() {
    static char present[4096];
    mach_vm_address_t at = 0;
    for (;;) {
        mach_vm_size_t size = 0;
        vm_region_extended_info_data_t info;
        mach_msg_type_number_t count = VM_REGION_EXTENDED_INFO_COUNT;
        mach_port_t object = MACH_PORT_NULL;
        if (mach_vm_region(mach_task_self(), &at, &size, VM_REGION_EXTENDED_INFO, reinterpret_cast<vm_region_info_t>(&info),
                           &count, &object) != KERN_SUCCESS)
            return;
        const usize page = usize(getpagesize());
        if ((info.protection & (VM_PROT_READ | VM_PROT_WRITE)) == (VM_PROT_READ | VM_PROT_WRITE)
            && info.pages_resident + info.pages_swapped_out > 0 && info.share_mode != SM_EMPTY)
            for (usize o = 0; o < size; o += page * sizeof present) {
                usize n = min<usize>(size - o, page * sizeof present);
                if (mincore(reinterpret_cast<void*>(at + o), n, present) != 0) break;
                for (usize k = 0; k * page < n; ++k)
                    if (present[k] & (MINCORE_INCORE | MINCORE_COPIED))
                        __atomic_fetch_add(reinterpret_cast<char*>(at + o + k * page), char(0), __ATOMIC_RELAXED);
            }
        at += size;
    }
}
#else
void warm_memory() {}
#endif

// An idle Mac slows its processor down within 0.2 s, and speeding up again takes longer than a small compile: a command then
// needs 12 ms that is done in 3 ms on a Mac that is awake. So for a while after a save or a command the helper keeps one core
// waiting for events, not asleep. That takes about 0.4 W. One helper does it for all, and on a busy Mac hardly any: there the
// processor is fast anyway.
struct StayAwake {
#if defined(__APPLE__) && !defined(__FTLC__) && defined(__aarch64__)
    static constexpr int seconds = 60, max_seconds = 600;
    Atomic<u64> until{0};
    Atomic<bool> compiling{false};
    dispatch_semaphore_t more = nullptr;
    u64 length = 0;
    int one = -1;

    static u64 ticks(u64 ns) {
        static const mach_timebase_info_data_t t = [] {
            mach_timebase_info_data_t r;
            mach_timebase_info(&r);
            return r;
        }();
        return ns * t.denom / t.numer;
    }
    // How long the fast cores together have been busy. They have the highest numbers. (host_statistics() would be simpler, but it
    // gives the same answer again for up to a second.)
    static u64 work() {
        static const usize fast = [] {
            int n = 0;
            usize size = sizeof n;
            return sysctlbyname("hw.perflevel0.logicalcpu", &n, &size, nullptr, 0) == 0 && n > 0 ? usize(n) : usize{64};
        }();
        static const host_t host = mach_host_self();
        natural_t n = 0;
        processor_info_array_t info = nullptr;
        mach_msg_type_number_t size = 0;
        if (host_processor_info(host, PROCESSOR_CPU_LOAD_INFO, &n, &info, &size) != KERN_SUCCESS) return 0;
        const auto* cpu = reinterpret_cast<const processor_cpu_load_info*>(info);
        u64 sum = 0;
        for (usize k = n > fast ? n - fast : 0; k < n; ++k)
            for (int s : {CPU_STATE_USER, CPU_STATE_SYSTEM, CPU_STATE_NICE}) sum += cpu[k].cpu_ticks[s];
        vm_deallocate(mach_task_self(), reinterpret_cast<vm_address_t>(info), size * sizeof(integer_t));
        return ticks(sum * 10'000'000);
    }
    static void* run(void* self) {
        StayAwake& a = *static_cast<StayAwake*>(self);
        pthread_setname_np("stay awake");
        const u64 look = ticks(20'000'000), least = ticks(50'000'000), most = ticks(1'600'000'000), soon = ticks(2'000'000);
        for (;;) {
            dispatch_semaphore_wait(a.more, DISPATCH_TIME_FOREVER);
            u64 now = mach_absolute_time();
            auto left = [&] { return now < a.until.load(std::memory_order_relaxed); };
            auto rest = [&](u64 n) { mach_wait_until(now + n), now = mach_absolute_time(); };
            while (left() && flock(a.one, LOCK_EX | LOCK_NB) != 0) rest(least);
            while (left()) {
                // A compile keeps the Mac awake itself, and needs this core.
                if (a.compiling.load(std::memory_order_relaxed)) {
                    rest(soon);
                    continue;
                }
                const u64 begun = now, before = work();
                for (; now - begun < look && !a.compiling.load(std::memory_order_relaxed); now = mach_absolute_time())
                    __asm__ volatile("wfe");
                // When other programs keep more than one of them busy, there is nothing to do.
                bool busy = work() - before > 2 * (now - begun);
                for (u64 n = least; busy && left(); n = min(2 * n, most)) {
                    const u64 from = now, had = work();
                    rest(n);
                    busy = work() - had > now - from;
                }
            }
            flock(a.one, LOCK_UN);
        }
    }
    void begin() {
        const char* v = std::getenv("FTLC_STAY_AWAKE");
        length = ticks(u64(v && *v ? std::clamp(std::atoi(v), 0, max_seconds) : seconds) * 1'000'000'000);
        if (!length) return;
        pthread_t t;
        pthread_attr_t at;
        // The same for every cache directory: two that stay awake would take each other for work.
        one = open((temp_root() + "/ftlc-awake").c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (one < 0 || !(more = dispatch_semaphore_create(0))) {
            length = 0;
            return;
        }
        pthread_attr_init(&at);
        pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
        if (pthread_create(&t, &at, run, this) != 0) length = 0;
        pthread_attr_destroy(&at);
    }
    void compiles(bool yes) { compiling.store(yes, std::memory_order_relaxed); }
    void again() {
        if (!length) return;
        const u64 now = mach_absolute_time();
        if (until.exchange(now + length, std::memory_order_relaxed) <= now) dispatch_semaphore_signal(more);
    }
#else
    void begin() {}
    void compiles(bool) {}
    void again() {}
#endif
};
StayAwake awake;

void stop(Worker& w) {
    if (!w.pid) return;
    kill(w.pid, SIGKILL);
    while (waitpid(w.pid, nullptr, 0) < 0 && errno == EINTR) {}
    if (check_ahead) unlink(made_by(w.pid).c_str());
    close(w.to), close(w.from), w = {};
}

// Says when the main file may have changed. Editors write into it, or put another file in its place.
struct Watch {
    int queue = -1;
    bool folder_changed = false;
#if defined(__APPLE__) && !defined(__FTLC__)
    int folder = -1;
    // The main file, and then the headers.
    Vec<const char*> names;
    Vec<int> files;

    void look(int fd) {
        struct kevent e;
        EV_SET(&e, fd, EVFILT_VNODE, EV_ADD | EV_CLEAR, NOTE_WRITE | NOTE_EXTEND | NOTE_DELETE | NOTE_RENAME, 0, nullptr);
        kevent(queue, &e, 1, nullptr, 0, nullptr);
    }
    void look_at(usize k) {
        if (files[k] >= 0) close(files[k]);
        if ((files[k] = open(names[k], O_EVTONLY | O_CLOEXEC)) >= 0) look(files[k]);
    }
    void begin(const Track::Recorder& r) {
        if (const char* v = std::getenv("FTLC_COMPILE_ON_SAVE"); v && std::strcmp(v, "0") == 0) return;
        const String path = input;
        const usize slash = path.rfind('/');
        const int dir = open(slash == String::npos ? "." : path.substr(0, slash + 1).c_str(), O_EVTONLY | O_CLOEXEC);
        if (dir < 0 || (queue = kqueue()) < 0) return;
        look(folder = dir);
        names.push_back(input);
        for (const Track::Entry& e : r.entries)
            if (e.kind == Track::Read && e.path != input && names.size() < max_watched) names.push_back(e.path.c_str());
        files.resize(names.size(), -1);
        for (usize k = 0; k < names.size(); ++k) look_at(k);
    }
    // Whether it was more than the main file or another file next to it.
    bool take() {
        struct kevent e[8];
        const timespec now{};
        bool header = false;
        for (int n = 8; n == 8;) {
            n = kevent(queue, nullptr, 0, e, 8, &now);
            for (int i = 0; i < n; ++i) folder_changed |= e[i].ident == uintptr_t(folder);
            for (int i = 0; i < n; ++i)
                for (usize k = 1; k < files.size(); ++k)
                    if (e[i].ident == uintptr_t(files[k])) {
                        look_at(k), header = true;
                        break;
                    }
        }
        look_at(0);
        return header;
    }
#else
    void begin(const Track::Recorder&) {}
    bool take() { return false; }
#endif
};

// A new source file next to the one that was compiled last will soon be compiled too, most likely with the same command. So the
// helper of the last command in a directory starts another one for the new file, which then has its program ready.
struct NewFiles {
    StringSet known;
    String folder, last_mark, own_name;
    static StringView name_of(StringView path) { return path.substr(path.rfind('/') + 1); }
    static StringView stem_of(StringView name) { return name.substr(0, name.rfind('.')); }

    // The source files that were not there before; at first those that came with the last command or since.
    Vec<String> look(bool first = false) {
        Vec<String> fresh;
        const StringView own = name_of(input);
        const usize dot = own.rfind('.');
        DIR* d = dot == StringView::npos ? nullptr : opendir(folder.empty() ? "." : folder.c_str());
        if (!d) return fresh;
        known.insert(String(own));
        while (dirent* e = readdir(d)) {
            const String name = e->d_name;
            if (name[0] == '.' || !name.ends_with(own.substr(dot)) || !known.insert(name).second) continue;
            if (!first || just_came(folder + name)) fresh.push_back(name);
        }
        closedir(d);
        return fresh;
    }
    void begin() {
        const StringView path = input;
        folder = String(path.substr(0, path.rfind('/') + 1));
        last_mark = socket_path.substr(0, socket_path.rfind('/')) + "/last-" + hash128(real_path(folder.empty() ? "." : folder.c_str())).hex().substr(0, 16);
        own_name = String(name_of(socket_path));
        if (!unasked) used();
        guess(look(true));
    }
    static bool just_came(const String& path) {
#if defined(__APPLE__) && !defined(__FTLC__)
        static const timespec before = [] {
            timespec now{};
            clock_gettime(CLOCK_REALTIME, &now);
            const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - started).count();
            const i64 at = i64(now.tv_sec) * 1'000'000'000 + now.tv_nsec - ns - 1'000'000'000;
            return timespec{time_t(at / 1'000'000'000), long(at % 1'000'000'000)};
        }();
        struct stat st;
        return stat(path.c_str(), &st) == 0 && later(st.st_birthtimespec, before);
#else
        return static_cast<void>(path), false;
#endif
    }
    // Whether no other source file came within half a second of this one, as they do from a checkout or an archive.
    static bool came_alone() {
#if defined(__APPLE__) && !defined(__FTLC__)
        const StringView path = input, own = name_of(path), kind = own.substr(own.rfind('.'));
        const String folder(path.substr(0, path.rfind('/') + 1));
        struct stat mine, other;
        DIR* d = opendir(folder.empty() ? "." : folder.c_str());
        if (!d || stat(input, &mine) != 0) return false;
        auto born = [](const struct stat& st) { return i64(st.st_birthtimespec.tv_sec) * 1000 + st.st_birthtimespec.tv_nsec / 1'000'000; };
        bool alone = true;
        while (dirent* e = readdir(d)) {
            const StringView name = e->d_name;
            if (name == own || !name.ends_with(kind) || stat((folder + String(name)).c_str(), &other) != 0) continue;
            alone &= std::abs(born(other) - born(mine)) > 500;
        }
        closedir(d);
        return alone;
#else
        return false;
#endif
    }
    void used() {
        if (String was; read_regular_file(last_mark, was) && was == own_name) return;
        const int f = open(last_mark.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
        static_cast<void>(!write(f, own_name.data(), own_name.size()));
        close(f);
    }
    // The command with the name of the new file in the place of the old one, also in the names of what is written.
    Vec<String> command(const String& name) {
        const String old_stem(stem_of(name_of(input))), stem(stem_of(name)), path = folder + name;
        const Vec<String> was(main_argv, main_argv + main_argc);
        // "dir/old.o" becomes "dir/new.o", and "dir/other" stays.
        auto rename = [&](String& w, usize from) {
            const usize at = max(from, w.rfind('/') + 1), end = at + old_stem.size();
            if (StringView(w).substr(at).starts_with(old_stem) && (end == w.size() || w[end] == '.')) w.replace(at, old_stem.size(), stem);
        };
        Vec<String> words = was;
        for (usize k = 1; k < words.size(); ++k) {
            if (was[k] == input) {
                words[k] = path;
                continue;
            }
            for (StringView option : {"-o", "-MF", "-MT", "-MQ"})
                if (was[k - 1] == option) rename(words[k], 0);
                else if (was[k].starts_with(option)) rename(words[k], option.size());
            // `ftlc run` has its own name for the program.
            if (was[k - 1] == "-o" && was[k].starts_with(cache_dir + "/run/")) {
                BuildCache::Config c;
                c.dir = cache_dir;
                words[k] = BuildCache::run_path(c, path, {was.begin() + 1, std::ranges::find(was, "--cache=on")}, {}) + ".build";
            }
        }
        return words;
    }
    void guess(const Vec<String>& fresh);
};

// False in the new process, when there is a rest to compile.
bool make_worker(Worker& w, const Worker& other) {
    Helper& h = *helper;
    int p[2], back[2];
    if (pipe(p) != 0 || pipe(back) != 0) leave();
    w.pid = fork();
    if (w.pid < 0) leave();
    if (w.pid) {
        close(p[0]), close(back[1]);
        w.to = p[1], w.from = back[0];
        return true;
    }
    forget_page_helpers();
    close(p[1]), close(back[0]), close(h.listener);
    if (other.pid) close(other.to), close(other.from);
    go_ahead = p[0], tell_done = back[1];
    own_inputs = Track::recorder, shared_inputs = own_inputs->entries.size();
    warm_memory();
    Request q{};
    if (!read_all(p[0], &q, sizeof q)) _exit(0);
    h.text.resize(q.size);
    if (!read_all(p[0], h.text.data(), q.size)) _exit(0);
    check_ahead &= q.version == nobody_asked;
    use_all_jobs();
    if (!h.take(h.text)) give_up();
    for (Track::Entry& e : Track::recorder->entries)
        if (e.kind == Track::Read && e.path == input) {
            String sig = Track::stat_sig(input, true);
            e.value = q.whole.hex() + (sig.empty() ? "" : "@" + sig);
        }
    return false;
}

void wait(HeaderPause&) {
    Helper& h = *helper;
    Track::Recorder& rec = *Track::recorder;
    // A message that comes from reading ahead is none in an ordinary compile. Errors are held back until the end.
    if (said() != 0 || diag_errors()) give_up();
    h.reading = false;
    if (h.at_end) place_functions(h);
    if (rec.uncacheable || memory_used() > max_memory) give_up();
    // Another part of the program reads the changing file too, as a header.
    // What comes before the code serves every change. So a pause at the end is only for a file that is most of the program.
    usize around = 0;
    struct stat st;
    for (const Track::Entry& e : rec.entries) {
        if (e.kind != Track::Read) continue;
        if (e.path != input) around += stat(e.path.c_str(), &st) == 0 ? usize(st.st_size) : 0;
        else if (e.again) give_up();
    }
    // Nor where a message depends on more than one function.
    const bool messages = Ftl::warn_on(Ftl::Warn::UnusedFunction) || Ftl::warn_on(Ftl::Warn::UnusedField);
    if (h.at_end && (messages || around * 2 > h.headers.size())) give_up();
    String made = socket_path + "." + std::to_string(getpid());
    sockaddr_un a = address(made);
    h.listener = socket(AF_UNIX, SOCK_STREAM, 0);
    if (h.listener < 0 || bind(h.listener, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) give_up();
    if (listen(h.listener, 8) != 0 || lstat(made.c_str(), &st) != 0 || rename(made.c_str(), socket_path.c_str()) != 0) {
        unlink(made.c_str());
        give_up();
    }
    h.socket_id = st.st_ino;
    // `next` waits for a text; `ahead` compiles `saved`, which nobody has asked for yet.
    Worker next, ahead;
    String saved;
    Hash128 saved_whole;
    usize saved_size = 0;
    bool saved_same = false, saved_done = false, changed = false;
    Vec<pid_t> gone;
    using Clock = std::chrono::steady_clock;
    auto last = Clock::now() - std::chrono::seconds(idle_before);
    const mode_t own_mask = umask(0);
    umask(own_mask);
    auto fits = [&](StringView text) {
        if (h.at_end) return h.take(text);
        String late;
        return text.starts_with(h.headers) && header_part(text, &late) == h.headers.size() && late == h.late_includes;
    };
    auto send = [&](const Worker& w, const String& text, const Hash128& whole, bool asked) {
        const Request q{text.size(), 0, 0, u32(own_mask), asked ? request_version : nobody_asked, whole, {}};
        return write_all(w.to, &q, sizeof q) && write_all(w.to, text.data(), text.size());
    };
    // Has a process write its output, if a command still waits for it: what the process ends with.
    constexpr int nobody_waits = -1;
    auto finish = [&](Worker& w, int c, const Go& go) {
        u8 end = 0;
        bool answered = false;
        awake.compiles(true);
        for (pollfd p[] = {{c, POLLIN, 0}, {w.from, POLLIN, 0}};;) {
            if (poll(p, 2, -1) < 0) {
                if (errno == EINTR) continue;
                leave();
            }
            // The command says no more, so it has ended.
            if (p[0].revents) {
                stop(w);
                return nobody_waits;
            }
            if (!(answered = read_all(w.from, &end, 1)) || end != ready_to_write) break;
            write_all(w.to, &go, sizeof go);
            answered = read_all(w.from, &end, 1);
            break;
        }
        int status = end;
        if (answered) gone.push_back(w.pid);
        else {
            int how = -1;
            while (waitpid(w.pid, &how, 0) < 0 && errno == EINTR) {}
            status = WIFEXITED(how) ? WEXITSTATUS(how) : not_now;
        }
        close(w.to), close(w.from), w = {};
        return status;
    };
    auto same_choice = [&](StringView text) { return h.take(text) && h.same_choice(h.choice_arg, h.rest); };
    auto forget_saved = [&] {
        stop(ahead);
        forget_said();
    };
    // Whether the file is as it was at `then`. A large one is written in pieces, and a compile of the first ones would use up the
    // process that is ready: the next one takes 40 ms for SQLite.
    auto settled = [&](const struct stat& then, Clock::time_point read, usize size) {
        constexpr auto between_pieces = std::chrono::microseconds(300);
        if (const auto since = Clock::now() - read; size > one_piece && since < between_pieces)
            usleep(useconds_t(std::chrono::duration_cast<std::chrono::microseconds>(between_pieces - since).count()));
        struct stat now;
        return stat(input, &now) == 0 && now.st_size == then.st_size && now.st_ino == then.st_ino && !later(now.st_mtim, then.st_mtim);
    };
    // False in a new process.
    auto compile_saved = [&](bool first) {
        String bytes, text;
        struct stat then;
        const auto read = Clock::now();
        if (stat(input, &then) != 0) return true;
        if (unasked >= max_unasked || !read_regular_file(input, bytes) || !source_in(bytes, text) || (!first && text == (ahead.pid ? saved : h.text)))
            return true;
        forget_saved();
        if (text.size() > max_text || (!first && text == h.text)) return true;
        const bool fit = fits(text);
        if (!fit && !h.at_end) return true;
        saved_whole = hash128(bytes), saved_size = bytes.size();
        // If not, there is word of another change.
        if (!settled(then, read, bytes.size())) return true;
        // Not only the bodies of functions are different.
        if (!fit) {
            ahead = start_ordinary(saved_whole), saved = std::move(text), saved_same = true, saved_done = false, ++unasked;
            return true;
        }
        if (!next.pid && !make_worker(next, ahead)) return false;
        awake.compiles(true);
        if (!send(next, text, saved_whole, false)) leave();
        ahead = next, next = {}, saved = std::move(text), ++unasked;
        awake.again();
        saved_same = same_choice(saved), saved_done = false;
        // The next copy is made when this one is done: making it takes time that a command may be waiting for.
        return true;
    };
    auto other_headers = [&] {
        String bytes, text;
        return !inputs_hold(rec)
            || (read_regular_file(input, bytes) && (!source_in(bytes, text) || (header_part(text) && !fits(text))));
    };
    if (!make_worker(next, ahead)) return;
    Watch watch;
    watch.begin(rec);
    awake.begin();
    awake.again();
    // A helper that follows another one has a text that nobody has compiled yet.
    // One that pauses at the end needs the machine code of what it has read.
    bool for_code = h.at_end && shared_code;
    if (watch.queue >= 0 && !compile_saved(unasked > 0 || for_code)) return;
    NewFiles others;
    const bool looks = one_file && watch.queue >= 0;
    if (looks) others.begin();
    for (;;) {
        const bool compiles = ahead.pid && !saved_done;
        awake.compiles(compiles);
        pollfd p[] = {{h.listener, POLLIN, 0}, {watch.queue, POLLIN, 0}, {compiles ? ahead.from : -1, POLLIN, 0}};
        int ready = poll(p, 3, changed ? quiet_ms : look_seconds * 1000);
        if (ready < 0 && errno != EINTR) leave();
        if (!ready && changed) {
            changed = false;
            if (!other_headers()) continue;
            stop(next);
            ++unasked;
            idle_before = int(std::chrono::duration_cast<std::chrono::seconds>(Clock::now() - last).count());
            start_helper();
            leave();
        }
        if (ready <= 0 || !p[0].revents) {
            // Another helper may have taken the place of this one.
            if (Clock::now() - last >= std::chrono::seconds(idle_seconds) || lstat(socket_path.c_str(), &st) != 0
                || st.st_ino != h.socket_id) {
                stop(ahead);
                leave();
            }
            if (ready > 0 && p[2].revents) {
                // Ready to write, or at its end after an error.
                saved_done = true;
                if (std::exchange(for_code, false) && saved == h.headers) after_compile(after_compile_arg), forget_saved();
                else if (check_ahead) examine(made_by(ahead.pid));
                if ((p[2].revents & POLLHUP) && ahead.pid && !ahead.ordinary && ended_with(ahead.pid, h.at_end ? cannot_serve : cannot_serve - 1)) {
                    forget_saved();
                    ahead = start_ordinary(saved_whole);
                    saved_same = true, saved_done = false;
                }
                if (!next.pid && !make_worker(next, ahead)) return;
                continue;
            }
            if (ready > 0 && p[1].revents) {
                const bool header = watch.take();
                changed = unasked < max_unasked && header && other_headers();
                if (changed) forget_saved();
                else if (!compile_saved(false)) return;
                if (std::exchange(watch.folder_changed, false) && looks) others.guess(others.look());
            }
            continue;
        }
        last = Clock::now(), unasked = 0, changed = false;
        awake.again();
        // make_room() goes by the time of the last use.
        utimensat(AT_FDCWD, socket_path.c_str(), nullptr, 0);
        if (looks) others.used();
        int c = accept(h.listener, nullptr, nullptr);
        if (c < 0) continue;
        fcntl(c, F_SETFD, FD_CLOEXEC);
        timeval limit{10, 0};
        setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
        Request q{}, here{};
        Answer answer;
        String words, bytes;
        name_directory(here);
        bool stay = false, outdated = false;
        if (read_all(c, &q, sizeof q) && q.version == request_version && q.size <= max_text && q.dir_device == here.dir_device
            && q.dir_file == here.dir_file && q.file == hash128(StringView(input))) {
            const bool known = ahead.pid && q.whole == saved_whole && q.size == saved_size;
            auto get_text = [&] {
                const Answer more{send_text};
                bytes.resize(q.size);
                return write_all(c, &more, sizeof more) && read_all(c, bytes.data(), q.size) && source_in(bytes, h.text) && fits(h.text);
            };
            if (known) h.text = saved;
            if ((known || get_text()) && inputs_hold(rec)) {
                int end = not_now;
                bool counts = false;
                // What was compiled when it was saved can be out of date where a new compile is not.
                for (bool begun = known || (ahead.pid && saved == h.text);; begun = false) {
                    if (!begun) forget_saved();
                    if (!begun && !next.pid && !make_worker(next, ahead)) {
                        close(c);
                        return;
                    }
                    Worker& w = begun ? ahead : next;
                    answer.ordinary = counts = w.ordinary;
                    if (!begun && !send(w, h.text, known ? saved_whole : hash128(bytes), true)) leave();
                    end = finish(w, c, {begun ? saved_same : same_choice(h.text), q.mask, begun});
                    if (end == 0 || !begun || end != not_now) {
                        if (end == 0) answer.done = begun ? 2 : 1;
                        break;
                    }
                }
                const off_t n = said();
                words.resize(usize(max<off_t>(n, 0)));
                if (n < 0 || pread(2, words.data(), words.size(), 0) != ssize_t(words.size())) answer.done = 0;
                // The messages of a link come in the order of the files. An error counts when the ordinary compile has it too.
                const bool failed = end > 0 && end < cannot_serve;
                if (failed && counts) answer.status = u32(end), answer.done = 2;
                else if (failed || (end == 0 && (link || h.at_end) && !counts && !words.empty())) answer.done = 3;
                if (answer.done == 3) words.clear();
                answer.said = words.size();
                forget_said();
                if (end == 0) unlink(refusal().c_str());
                if (end == cannot_serve && !h.at_end) refuse(h.rehearse);
                stay = end == nobody_waits;
                // What changed is part of the next one.
                outdated = h.at_end && counts && end == 0;
            }
        }
        if (write_all(c, &answer, sizeof answer) && answer.done) write_all(c, words.data(), words.size());
        close(c);
        if (outdated) start_helper();
        if (outdated || (!answer.done && !stay)) {
            stop(ahead);
            leave();
        }
        if (after_compile && !gone.empty()) {
            // The process still writes to the cache after it has answered.
            while (waitpid(gone.back(), nullptr, 0) < 0 && errno == EINTR) {}
            gone.pop_back();
            after_compile(after_compile_arg);
            // What was made before does not know what is in the cache now.
            if (next.pid) stop(next);
        }
        erase_if(gone, [](pid_t p) { return waitpid(p, nullptr, WNOHANG) != 0; });
        if (!next.pid && !make_worker(next, ahead)) return;
    }
}

// The input that was written last, or nullptr.
const char* newest(const Options& opt) {
    const char* last = nullptr;
    timespec at{};
    for (const char* in : opt.inputs) {
        struct stat st;
        if (stat(in, &st) != 0) return nullptr;
        const timespec t = st.st_mtim;
        if (last && (t.tv_sec != at.tv_sec ? t.tv_sec < at.tv_sec : t.tv_nsec < at.tv_nsec)) continue;
        last = in, at = t;
    }
    return last;
}

// Whether the options are ones a helper can serve.
bool serves(const Options& opt) {
#if defined(__APPLE__) || defined(__linux__)
    if (mode == Mode::Off) return false;
    // A library that is built in: naming it changes nothing, unless a directory given with -L has a file for it.
    for (const auto& [at, name] : opt.libs)
        if (name.starts_with(':') || !runtime_library(name) || any_of(opt.lib_dirs, [&](const String& dir) { return file_exists(dir + "/lib" + name + ".a"); }))
            return false;
    // A helper has another standard output.
    for (StringView out : {StringView(opt.output), StringView(opt.dep_file)})
        if (out == "-" || (out.starts_with("/dev/") && out != "/dev/null")) return false;
    // It can only be read once.
    for (StringView in : opt.inputs)
        if (in.starts_with("/dev/") || in.starts_with("/proc/")) return false;
    whole_program = !opt.compile_only && !opt.link.debug && opt.facts.empty() && opt.profile.empty();
    one_file = opt.inputs.size() == 1;
    if (one_file) return !is_object_path(opt.input) && input_lang(opt, opt.input) < Options::Lang::Asm;
    if (opt.compile_only || opt.assembly || opt.preprocess || opt.syntax_only || opt.deps || !link_want.empty()
        || !opt.exports.empty() || opt.inputs.empty())
        return false;
    // Several sources in one command are read like the object files made of them.
    from_sources = !is_object_path(opt.inputs[0]);
    const Options::Lang lang = from_sources ? input_lang(opt, opt.inputs[0], 0) : Options::Lang::Asm;
    for (usize k = 0; k < opt.inputs.size(); ++k)
        if (const char* in = opt.inputs[k]; from_sources ? is_object_path(in) || input_lang(opt, in, k) != lang || lang >= Options::Lang::Asm
                                                         : !StringView(in).ends_with(".o"))
            return false;
    return link = true;
#else
    return static_cast<void>(opt), false;
#endif
}

void choose_mode(const Options& opt) {
    auto set = [](const char* name) {
        const char* v = std::getenv(name);
        return v && *v && std::strcmp(v, "0") != 0;
    };
#if defined(__APPLE__)
    // Not where nobody edits and compiles again, nor where the same source has to give the same bytes every time.
    if (!set("FTLC_NOCACHE") && !set("FTLC_CACHE_VERIFY") && !set("CI") && !std::getenv("SOURCE_DATE_EPOCH")) mode = Mode::Auto;
#endif
    if (const char* k = std::getenv("FTLC_KEEP_HEADERS"); k && *k) {
        mode = set("FTLC_KEEP_HEADERS") && std::strcmp(k, "off") != 0 ? Mode::On : Mode::Off;
        trace = std::strcmp(k, "trace") == 0;
    }
    if (opt.keep_headers >= 0) mode = opt.keep_headers ? Mode::On : Mode::Off;
}

// Sets the place where a helper listens; false if there is none.
bool find_place(const Options& opt, const BuildCache::Config& cfg, const Hash128& key) {
    if (cfg.dir.empty()) return false;
    Hasher h;
    h.field("ftlc kept headers 3").field(key.hex());
    for (char** e = environ; *e; ++e)
        // __TIME__ is in the time zone of the command.
        if (StringView v = *e; (v.starts_with("FTLC_") && !v.starts_with(helper_variable)) || v.starts_with("TZ=")) h.field(v);
    String dir = cfg.dir + "/headers";
    // A socket cannot have a long name.
    socket_path = dir + "/" + h.finish().hex().substr(0, 16);
    input = link ? newest(opt) : opt.input;
    if (!input) return false;
    one_of_many = opt.compile_only;
    output = opt.output_set ? opt.output : opt.compile_only ? source_stem(input) + ".o" : String("a.out");
    cache_dir = cfg.dir;
    // `ftlc run` starts its programs from memory.
    const char* v = std::getenv("FTLC_CHECK_AHEAD");
    check_ahead = !(v && std::strcmp(v, "0") == 0) && !output.starts_with(cfg.dir + "/run/");
    if (socket_path.size() + 9 >= sizeof(sockaddr_un{}.sun_path)) return false;
    struct stat st;
    if (mkdir(dir.c_str(), 0700) != 0 && errno != EEXIST) return false;
    // Whoever can write here can answer for a helper.
    return lstat(dir.c_str(), &st) == 0 && S_ISDIR(st.st_mode) && st.st_uid == geteuid() && !(st.st_mode & 077);
}

// A new file may not have its text yet.
void wait_for_text() {
    String bytes, text;
    usleep(50000);
    if (!NewFiles::came_alone()) _exit(0);
    for (int k = 0; k < 1000; ++k, usleep(2000)) {
        struct stat a, b;
        if (stat(input, &a) != 0) _exit(0);
        if (!a.st_size) continue;
        usleep(3000);
        if (stat(input, &b) != 0 || b.st_size != a.st_size || later(b.st_mtim, a.st_mtim)) continue;
        if (!read_regular_file(input, bytes) || !source_in(bytes, text) || !header_part(text)) _exit(0);
        return;
    }
    _exit(0);
}

// In a helper: compile on one thread, so that the process can fork, and keep what the compile says apart.
void become_helper() {
    if (new_file) wait_for_text(), make_room();
    helper = new Helper;
    header_pause = helper;
    helper->wait = wait;
    helper->rehearse = nothing_ahead() ? nullptr : rehearse;
    helper->report = report;
    at_resumed_end = done;
    at_failed_end = failed;
    String name = temp_root() + "/ftlc-helper-XXXXXX";
    int fd = mkstemp(name.data());
    if (fd < 0) give_up();
    unlink(name.c_str());
    dup2(fd, 2), close(fd);
    signal(SIGPIPE, SIG_IGN);
    use_one_job();
    struct stat st;
    refusals = recent_refusals(&st);
    if (!Track::recorder) Track::recorder = &helper->own;
}

void leave_helper();

// Whether a helper has a program that macOS has examined. A copy from the build cache would be examined again.
bool program_waits() {
    const usize slash = socket_path.rfind('/');
    const String start = socket_path.substr(slash + 1) + ".";
    DIR* d = check_ahead ? opendir(socket_path.substr(0, slash).c_str()) : nullptr;
    bool found = false;
    while (dirent* e = d ? readdir(d) : nullptr) {
        const StringView name = e->d_name;
        found |= name.starts_with(start) && name.ends_with(".made");
    }
    if (d) closedir(d);
    return found;
}

// Have a waiting helper compile the file: the status of the compile, or -1 if there is none that can.
int compiled() {
    String text, source;
    if (!read_regular_file(input, text)) return -1;
    struct stat in, out;
    if (stat(input, &in) == 0 && stat(output.c_str(), &out) == 0) edited = later(in.st_mtim, out.st_mtim);
    at_failed_end = leave_helper;
    int s = socket(AF_UNIX, SOCK_STREAM, 0);
    auto old_pipe = signal(SIGPIPE, SIG_IGN);
    sockaddr_un a = address(socket_path);
    Answer answer;
    String words;
    if (s >= 0 && connect(s, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0) {
        mode_t mask = umask(0);
        umask(mask);
        Request q{text.size(), 0, 0, u32(mask), request_version, hash128(text), hash128(StringView(input))};
        name_directory(q);
        if (!write_all(s, &q, sizeof q) || !read_all(s, &answer, sizeof answer)
            || (answer.done == send_text && (!write_all(s, text.data(), text.size()) || !read_all(s, &answer, sizeof answer))))
            answer.done = 0;
        if (answer.done) {
            words.resize(answer.said);
            if (!read_all(s, words.data(), words.size())) answer.done = 0;
        }
    }
    if (s >= 0) close(s);
    signal(SIGPIPE, old_pipe);
    // This looks through the whole file, so only when it matters.
    leave_one = !answer.done && source_in(text, source) && header_part(source);
    static constexpr const char* outcome[] = {"none", "used", "used, compiled when it was saved", "not used, there are messages"};
    if (trace) std::fprintf(stderr, "ftlc: kept headers: %s%s\n", outcome[min(answer.done, 3u)], answer.ordinary ? ", in an ordinary compile" : "");
    if (!answer.done || answer.done > 2) return -1;
    std::fwrite(words.data(), 1, words.size(), stderr);
    return int(answer.status);
}

// Ends the helper that listens there.
void dismiss(const String& path) {
    int s = socket(AF_UNIX, SOCK_STREAM, 0);
    sockaddr_un a = address(path);
    Request nothing{};
    if (s >= 0 && fcntl(s, F_SETFL, O_NONBLOCK) == 0 && connect(s, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0)
        write_all(s, &nothing, sizeof nothing);
    if (s >= 0) close(s);
    unlink(path.c_str());
}

// Keep the number of helpers down.
void make_room() {
    String dir = socket_path.substr(0, socket_path.rfind('/'));
    DIR* d = opendir(dir.c_str());
    if (!d) return;
    Vec<Pair<i64, String>> places;
    const i64 now = i64(time(nullptr));
    while (dirent* e = readdir(d)) {
        String path = dir + "/" + e->d_name;
        struct stat st;
        if (e->d_name[0] == '.' || lstat(path.c_str(), &st) != 0) continue;
        if (S_ISSOCK(st.st_mode)) places.push_back({i64(st.st_mtime), path});
        else if (now - i64(st.st_mtime) > 86400) unlink(path.c_str());
    }
    closedir(d);
    if (places.size() < usize(max_helpers)) return;
    std::ranges::sort(places);
    for (usize k = 0; k + max_helpers <= places.size(); ++k) dismiss(places[k].second);
}

void NewFiles::guess(const Vec<String>& fresh) {
    String last;
    if (fresh.size() != 1 || !read_regular_file(last_mark, last) || last != own_name) return;
    const Vec<String> words = command(fresh[0]);
    start_helper(&words);
}

// Whether another file got its helper just before, as when a script compiles one program after the other, or when many
// files of a program have changed.
bool one_after_another() {
    const int f = open((socket_path.substr(0, socket_path.rfind('/')) + "/last").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (f < 0) return false;
    // Commands that end at the same time ask one after the other.
    flock(f, LOCK_EX);
    i64 then = 0;
    timespec now{};
    clock_gettime(CLOCK_REALTIME, &now);
    const i64 ms = i64(now.tv_sec) * 1000 + now.tv_nsec / 1000000;
    const bool just = pread(f, &then, sizeof then, 0) == ssize_t(sizeof then) && std::abs(ms - then) < 2000;
    if (!just) static_cast<void>(!pwrite(f, &ms, sizeof ms, 0));
    close(f);
    return just;
}

// After a compile, also one with errors: start a helper for the next one.
void leave_helper() {
    if (!leave_one || resumed || helper) return;
    leave_one = false;
    struct stat st;
    if (mode == Mode::Auto
        && ((one_of_many && !edited)
            || std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count()
                   < (edited ? least_edited_ms : least_ms)))
        return;
    // The next version of a file may be one that a helper can serve. After some that were not, it is left alone for a while.
    struct stat source;
    if (const usize n = recent_refusals(&st);
        n >= max_refusals || (n && (stat(input, &source) != 0 || !later(source.st_mtim, st.st_mtim))))
        return;
    if (mode == Mode::Auto && (!edited || one_of_many) && one_after_another()) return;
    make_room();
    start_helper();
}

// With a command: for a new file. Otherwise for this one.
void start_helper(const Vec<String>* command) {
    String mark = String(helper_variable) + (diag_color() ? "=1" : "=0")
        + (command ? "1:" + std::to_string(idle_seconds - new_file_seconds) + ":1" : std::to_string(unasked) + ":" + std::to_string(idle_before) + ":0");
    Vec<char*> env;
    for (char** e = environ; *e; ++e) env.push_back(*e);
    env.push_back(mark.data()), env.push_back(nullptr);
    Vec<char*> args(main_argv, main_argv + main_argc);
    if (command) std::ranges::transform(*command, args.begin(), [](const String& w) { return const_cast<char*>(w.c_str()); });
    args.push_back(nullptr);
    posix_spawn_file_actions_t f;
    posix_spawnattr_t at;
    posix_spawn_file_actions_init(&f), posix_spawnattr_init(&at);
    posix_spawn_file_actions_addopen(&f, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&f, 1, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&f, 2, "/dev/null", O_WRONLY, 0);
    // Without the files that are open here: whoever waits for the end of a pipe must not wait for the helper.
#if defined(__APPLE__)
    constexpr short only_these_files = 0x4000;  // POSIX_SPAWN_CLOEXEC_DEFAULT
#else
    constexpr short only_these_files = 0;
#endif
    posix_spawnattr_setflags(&at, short(POSIX_SPAWN_SETSID | only_these_files));
    pid_t pid;
    posix_spawn(&pid, self_exe(), &f, &at, args.data(), env.data());
}

}
