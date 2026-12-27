// Quick checks of an ftlc on six small real programs: docs/testing.md. From the top directory:
//   ftlc run -O2 tests/small.cpp same REF NEW [changes]    both write the same bytes, and the programs NEW makes work
//   ftlc run -O2 tests/small.cpp speed REF NEW [rounds]    how long NEW takes next to REF; fails when it is clearly slower
//   ftlc run -O2 tests/small.cpp edits NEW                 with --keep-headers, a changed program compiles as without it
//   ftlc run -O2 tests/small.cpp runs NEW                  ftlc run: programs do the same from memory as from their file
#include "tools.h"

#include <atomic>
#include <cctype>
#include <mutex>
#include <set>
#include <sstream>
#include <thread>

static const fs::path programs = "tests/programs", work = "build/small";
static constexpr double slower_limit = 1.03;

struct Program {
    std::string name;
    Args flags;
};
static const std::vector<Program> all = {
    {"cjson", {}},
    {"zlib", {"-DHAVE_UNISTD_H"}},
    {"lua", {}},
    {"tinyxml2", {}},
    {"json", {"-Itests/programs/json"}},
    {"fmt", {"-Itests/programs/fmt"}},
};

static Args sources(const fs::path& dir) {
    Args files;
    for (const auto& e : fs::directory_iterator(dir))
        if (fs::path x = e.path().extension(); x == ".c" || x == ".cpp" || x == ".cc") files.push_back(e.path().string());
    std::sort(files.begin(), files.end());
    return files;
}

static Args command(const std::string& ftlc, const Program& p, const Args& options, const std::string& out) {
    Args a{ftlc, "-w"};
    append(a, options), append(a, p.flags), append(a, sources(programs / p.name)), append(a, {"-o", out});
    return a;
}

// Whether a program does its job. What it should print is in expected.txt, which does not come from ftlc.
static bool works(const std::string& name, const std::string& program, const fs::path& dir) {
    std::string a = (dir / "a").string(), b = (dir / "b").string();
    if (name == "zlib") {
        std::string text = (programs / "zlib/deflate.c").string();
        return run({program}, text, a).ok() && fs::file_size(a) < fs::file_size(text) / 2 && run({program, "-d"}, a, b).ok()
            && contents(b) == contents(text);
    }
    Args args{program};
    if (name == "lua") args.push_back((programs / "lua/test.lua").string());
    return run(args, "", a).ok() && contents(a) == contents(programs / name / "expected.txt");
}

static int same(const std::string& ref, const std::string& now, bool allow_changes) {
    struct Job {
        std::string what;
        const Program* program;  // or one of the training programs:
        std::string file;
        Args options;
        bool verify = false;  // generate the stored runtime code again, and stop when it is not the same
    };
    std::vector<Job> jobs;
    for (const Program& p : all) {
        for (Args o : {Args{"-O0"}, {"-O1"}, {"-O2"}, {"-O3"}, {"-Os"}, {"-O3", "-j1"}}) jobs.push_back({p.name, &p, "", o});
        for (const char* o : {"-O0", "-O3"}) jobs.push_back({p.name, &p, "", {o}, true});
    }
    for (const std::string& f : sources("src/tools/train"))
        if (std::string name = fs::path(f).filename().string(); !name.starts_with("simd."))
            for (const char* o : {"-O0", "-O3"}) jobs.push_back({name, nullptr, f, {o}});

    std::atomic<size_t> next = 0;
    int broken = 0, differ = 0;
    std::mutex mu;
    auto worker = [&] {
        for (size_t k; (k = next++) < jobs.size();) {
            const Job& j = jobs[k];
            std::string what = j.what, wrong;
            for (const std::string& o : j.options) what += " " + o;
            if (j.verify) what += " (stored code)";
            fs::path dir = work / "same" / std::to_string(k);
            // A Mac's code signature has the name of the output in it: the same name, in two directories.
            std::string out[2] = {(dir / "ref/program").string(), (dir / "new/program").string()}, errors = (dir / "errors").string();
            bool built[2];
            for (int side : {0, 1}) {
                fs::create_directories(fs::path(out[side]).parent_path());
                fs::remove(out[side]);
                const std::string& ftlc = side ? now : ref;
                Args a;
                if (j.program) a = command(ftlc, *j.program, j.options, out[side]);
                else a = {ftlc, "-w", j.options[0], j.file, "-o", out[side]};
                built[side] = run(a, "", "", errors, side && j.verify ? "FTLC_RTMEMO_VERIFY=1" : nullptr).ok();
            }
            bool changed = false;
            if (!built[1]) wrong = "does not compile\n" + contents(errors).substr(0, 600);
            else if (j.program && !works(j.what, out[1], dir)) wrong = "the program does not work";
            else changed = !built[0] || contents(out[0]) != contents(out[1]);
            std::lock_guard lock(mu);
            broken += !wrong.empty(), differ += changed;
            if (!wrong.empty()) std::println("FAIL {}: {}", what, wrong);
            else if (changed) std::println("{} {}: the output differs", allow_changes ? "note" : "FAIL", what);
        }
    };
    {
        std::vector<std::jthread> pool;
        for (unsigned t = std::max(2u, std::thread::hardware_concurrency() / 2); t--;) pool.emplace_back(worker);
    }
    std::println("{} builds: {} broken, {} with other output than the reference", jobs.size(), broken, differ);
    return broken || (differ && !allow_changes);
}

// What an object file of ftlc says. It lists the names that the file defines and needs in the order in which the compiler
// read them, which kept headers change; a link only looks names up. Names of ftlc's own library and numbered ones do not
// count: no other file can have them.
static std::string facts(const std::string& object) {
    std::string r;
    size_t at = object.find("ftlc-unit 1\n");
    if (at == std::string::npos) return "not an object file of ftlc";
    for (at += 12; at < object.size();) {
        size_t space = object.find(' ', at), line = object.find('\n', at);
        if (space == std::string::npos || line == std::string::npos || space > line || !std::isdigit(static_cast<unsigned char>(object[space + 1]))) break;
        std::string name = object.substr(at, space - at), value = object.substr(line + 1, std::stoul(object.substr(space + 1, line - space - 1)));
        at = line + 1 + value.size() + 1;
        if (name == "defs" || name == "undefs") {
            std::set<std::string> names;
            for (size_t a = 0, b; a < value.size(); a = b + 1) {
                b = std::min(value.find('\n', a), value.size());
                std::string n = value.substr(a, b - a), end = n.ends_with(".guard") ? n.substr(0, n.size() - 6) : n;
                size_t digits = end.find_last_not_of("0123456789");
                bool numbered = (digits != end.npos && digits + 1 < end.size() && end[digits] == '.') || n.contains("__lambda") || n.contains('@');
                if (!numbered && !n.starts_with("__") && !n.contains("__ftl_") && !n.contains("::__") && n != "string_view::npos") names.insert(n);
            }
            value.clear();
            for (const std::string& n : names) value += n + "\n";
        }
        r += name + ":\n" + value + "\n";
    }
    return r;
}

// The lines of one text that another does not have.
static std::string extra(const std::string& a, const std::string& b) {
    std::set<std::string> other;
    std::istringstream in_b(b), in_a(a);
    for (std::string line; std::getline(in_b, line);) other.insert(line);
    std::string r;
    for (std::string line; std::getline(in_a, line);)
        if (!other.contains(line)) r += "'" + line + "' ";
    return r;
}

using Changes = std::vector<std::pair<std::string, std::string>>;

// Compiles programs again and again with small changes, with a helper that keeps their headers and without one: the same
// messages, the same status, and programs that do the same, or object files that say the same.
static int edits(const std::string& ftlc) {
    struct Job {
        std::string name, file;
        Args options;
        bool object = false;
        const Changes* changes = nullptr;
        bool header = false;  // the changes are to a header
    };
    std::vector<Job> jobs;
    for (const char* o : {"-O0", "-O3"}) {
        jobs.push_back({"json", "tests/programs/json/app.cpp", {o, "-w", "-I", fs::absolute("tests/programs/json").string()}});
        jobs.push_back({"fmt", "tests/programs/fmt/app.cpp",
                        {o, "-w", "-DFMT_HEADER_ONLY", "-I", fs::absolute("tests/programs/fmt").string()}});
        for (const char* p : {"algorithms.cpp", "containers.cpp", "print_threads.cpp", "hello.c", "charconv.cpp", "ranges.cpp"})
            if (fs::exists(fs::path("src/tools/train") / p)) jobs.push_back({p, fs::path("src/tools/train") / p, {o, "-Wall"}});
    }
    jobs.push_back({"json -c", "tests/programs/json/app.cpp", {"-O0", "-c", "-I", fs::absolute("tests/programs/json").string()}, true});
    jobs.push_back({"tinyxml2 -c", "tests/programs/tinyxml2/tinyxml2.cpp", {"-O3", "-c", "-I", fs::absolute("tests/programs/tinyxml2").string()}, true});
    jobs.push_back({"lua -c", "tests/programs/lua/lapi.c", {"-O3", "-c", "-I", fs::absolute("tests/programs/lua").string()}, true});
    // Names that are keywords in C++ or in a later C, and words that are directives elsewhere.
    static const Changes in_words = {
        {"names", "int class = 3, new = 4;\nint main(void) { int template = 5, namespace = 6; return printf(\"%d\\n\", class + new + template + namespace) < 0; }\n"},
        {"bool", "typedef int bool;\nenum { false, true };\nint main(void) { bool nullptr = true + 7; return printf(\"%d %d\\n\", nullptr, (int)sizeof(bool)) < 0; }\n"},
        {"complex", "int main(void) { double complex z = 1.5; thread_local static int using = 2; return printf(\"%g %d\\n\", creal(z), using) < 0; }\n"},
        {"comments", "/* include the pragma\n * include */\nint main(void) { return printf(\"include %d\\n\", 4) < 0; } // pragma\n"},
        {"a late header", "int main(void) { return printf(\"%d\\n\", 5) < 0; }\n#include <limits.h>\nint most = INT_MAX;\n"},
        {"names again", "int main(void) { int typename = 5, constexpr = 6; return printf(\"%d\\n\", typename + constexpr) < 0; }\n"},
    };
    const fs::path words = fs::absolute(work / "words");
    fs::create_directories(words);
    std::ofstream(words / "words.c") << "#include <stdio.h>\n#include <complex.h>\n#include <threads.h>\n";
    std::ofstream(words / "names.c") << "#include <stdio.h>\n";
    for (const char* std : {"-std=c17", "-std=c23"}) {
        jobs.push_back({"words.c", (words / "words.c").string(), {"-O0", std}, false, &in_words});
        jobs.push_back({"names.c", (words / "names.c").string(), {"-O0", std}, false, &in_words});
    }
    // Each version uses other functions of a header, which need functions of other files. An object may only name what its
    // own version uses: a link takes files out of a library by these names.
    const fs::path parts = fs::absolute(work / "parts");
    fs::create_directories(parts);
    std::ofstream(parts / "parts.h") <<
        "#include <stdio.h>\n#include <string.h>\n#ifdef __cplusplus\n#include <string>\n#include <vector>\nextern \"C\" {\n#endif\n"
        "int far_a(int); int far_b(int); int far_c(int);\n"
        "static inline int near_a(int x) { return far_a(x) + 1; }\nstatic inline int near_b(int x) { return near_a(x) + far_b(x); }\n"
        "#ifdef __cplusplus\n}\ntemplate <class T> T deep(T x) { auto l = [&](int y) { return far_c(y) + x; }; return T(l(int(x))); }\n"
        "struct V { virtual int go() { return far_c(1); } virtual ~V() {} };\nstruct W : V { int go() override { return far_b(2); } };\n"
        "template <class T> struct Box { static int count; T v; int get() { return far_a(int(v)); } };\ntemplate <class T> int Box<T>::count = 3;\n#endif\n";
    for (const char* f : {"parts.c", "parts.cpp"}) std::ofstream(parts / f) << "#include \"parts.h\"\nint base(int x) { return x; }\n";
    static const Changes in_c = {
        {"everything", "int far_c(int x) { return near_b(x); }\nint u(void) { char b[9]; strcpy(b, \"a\"); return printf(\"%d\", far_c(1)); }\n"},
        {"near_a", "int u(void) { return near_a(1); }\n"},
        {"near_b", "int u(void) { return near_b(1); }\n"},
        {"nothing", "int u(void) { return 0; }\n"},
        {"far_c defined here", "int far_c(int x) { return x; }\nint u(void) { return far_c(1); }\n"},
        {"far_c moved away", "int u(void) { return 2; }\n"},
        {"a copy", "struct S { int v[99]; }; int u(struct S* a, struct S* b) { *a = *b; return (int)strlen((char*)a); }\n"},
        {"nothing again", "int u(void) { return 3; }\n"},
    }, in_cpp = {
        {"everything", "int u() { W w; V* v = &w; Box<int> b{1}; std::vector<std::string> s(3); char c[9]; strcpy(c, \"a\");\n"
                       "  return near_b(1) + int(deep(2.5)) + v->go() + b.get() + Box<long>::count + int(s.size()) + printf(\"%s\", c); }\n"},
        {"near_b", "int u() { return near_b(1); }\n"},
        {"deep", "int u() { return deep(2.5) > 1; }\n"},
        {"nothing", "int u() { return 0; }\n"},
        {"W", "int u() { W w; V* v = &w; return v->go(); }\n"},
        {"V", "int u() { V v; return v.go(); }\n"},
        {"Box", "int u() { Box<int> b{1}; return b.get() + Box<long>::count; }\n"},
        {"only the size", "int u() { return sizeof(deep(2.5)) + sizeof(near_a(1)); }\n"},
        {"far_c defined here", "extern \"C\" int far_c(int x) { return x; }\n"},
        {"far_c moved away", "int u() { return 2; }\n"},
    };
    for (const char* o : {"-O0", "-O3"}) {
        jobs.push_back({"parts.c -c", (parts / "parts.c").string(), {o, "-c", "-I", parts.string()}, true, &in_c});
        jobs.push_back({"parts.cpp -c", (parts / "parts.cpp").string(), {o, "-c", "-I", parts.string()}, true, &in_cpp});
    }
    std::ofstream(parts / "own.cpp") << "#include <string>\n#include <vector>\n#include \"own.h\"\nint main() { std::vector<std::string> v(3, name()); return printf(\"%s\\n\", v[2].c_str()) < 0; }\n";
    static const Changes in_header = {
        {"the first", "inline std::string name() { return \"first\"; }\n"},
        {"another text", "inline std::string name() { return \"second\"; }\n"},
        {"a mistake", "inline std::string name() { return missing; }\n"},
        {"without the mistake", "inline std::string name() { return \"third\"; }\n"},
        {"a template", "template <class T> T twice(T x) { return x + x; }\ninline std::string name() { return twice(std::string(\"four\")); }\n"},
        {"one more header", "#include <algorithm>\ninline std::string name() { std::string s = \"fifth\"; std::ranges::sort(s); return s; }\n"},
        {"the first again", "inline std::string name() { return \"first\"; }\n"},
    };
    for (const char* o : {"-O0", "-O3"}) jobs.push_back({"own.h", (parts / "own.cpp").string(), {o}, false, &in_header, true});
    static const Changes common = {
        {"as it was", ""},
        {"a function", "\nint added(int a) { return a * 3 + 1; }\n"},
        {"a syntax error", "\nint broken( { return 1; }\n"},
        {"a function, a macro and a string", "\n#define TWICE(x) ((x) + (x) + __LINE__)\nint twice(int a) { return TWICE(a); }\n"
                                             "const char* words(void) { return \"some words\"; }\n"},
        {"a warning", "\nint unset(void) { int x; int y = 2; return x; }\n"},
        {"an unknown name", "\nint missing(void) { return no_such_name; }\n"},
        {"a missing brace", "\nint unclosed(int a) { return a;\n"},
        {"an open comment", "\n/* no end\nint a;\n"},
        {"an open condition", "\n#ifdef __ftlc__\nint a;\n"},
        {"a static variable", "\nint count(void) { static int n = 4; return ++n; }\n"},
    };
    constexpr std::string_view note = "ftlc: kept headers: ";
    std::atomic<size_t> next = 0;
    int wrong = 0, used = 0, total = 0, others_used = 0, others = 0, on_save = 0, after_header = 0, header_changes = 0;
    std::mutex mu;
    auto worker = [&] {
        for (size_t k; (k = next++) < jobs.size();) {
            const Job& j = jobs[k];
            const Changes& changes = j.changes ? *j.changes : common;
            fs::path dir = fs::absolute(work / "edits" / std::to_string(k));
            fs::remove_all(dir), fs::create_directories(dir);
            std::string file = (dir / fs::path(j.file).filename()).string(), original = contents(j.file);
            std::string cache = "FTLC_CACHE_DIR=" + (work / "edits" / std::to_string(k) / "c").string();
            // Half of the jobs without compiling at the time of saving.
            const char* saving = (k + k / 8) % 2 && !j.header ? "FTLC_COMPILE_ON_SAVE=0" : "FTLC_COMPILE_ON_SAVE=1";
            if (j.header) std::ofstream(file) << original;
            for (size_t n = 0; n < changes.size(); ++n) {
                if (j.header) std::ofstream(dir / "own.h") << changes[n].second;
                else std::ofstream(file) << original << changes[n].second;
                // Time for another helper, which reads the new header.
                if (j.header && n % 2 == 0) std::this_thread::sleep_for(std::chrono::milliseconds(700));
                std::string out = (dir / "program").string(), said[2], printed[2];
                Result r[2];
                // The compile without a helper gives the other one time to begin when the file is saved. Every second change
                // is asked for at once.
                for (int with : {int(n % 2), int(1 - n % 2)}) {
                    fs::remove(out);
                    Args a{"/usr/bin/env", cache, with ? "FTLC_KEEP_HEADERS=trace" : "FTLC_KEEP_HEADERS=0", saving, "FTLC_NOCACHE=1", ftlc};
                    append(a, j.options), append(a, {file, "-o", out});
                    r[with] = run(a, "", "", (dir / "said").string());
                    said[with] = contents(dir / "said");
                    // A new program takes long to start on a Mac: run two of them.
                    if (j.object) printed[with] = r[with].ok() ? facts(contents(out)) : "";
                    else if (r[with].ok() && (n == 1 || n + 1 == changes.size() || j.header)) {
                        Result p = run({out}, "", (dir / "printed").string());
                        // The threads of a program can come in any order.
                        std::string text = contents(dir / "printed");
                        std::vector<std::string> lines;
                        for (size_t a = 0, b; a < text.size(); a = b + 1) b = std::min(text.find('\n', a), text.size()), lines.push_back(text.substr(a, b - a));
                        std::ranges::sort(lines);
                        printed[with] = std::to_string(p.status);
                        for (const std::string& l : lines) printed[with] += '\n' + l;
                    }
                }
                bool by_helper = false, saved = false;
                if (size_t at = said[1].find(note); at != std::string::npos) {
                    size_t end = said[1].find('\n', at);
                    const std::string how = said[1].substr(at + note.size(), end - at - note.size());
                    by_helper = how.starts_with("used"), saved = how != "used" && by_helper;
                    said[1].erase(at, end + 1 - at);
                }
                // Without a helper, an open comment is reported at the header that comes after it.
                bool good = r[0].status == r[1].status && (said[0] == said[1] || changes[n].first == "an open comment")
                    && printed[0] == printed[1];
                {
                    std::lock_guard lock(mu);
                    wrong += !good, on_save += saved;
                    // Versions that use other functions can need an ordinary compile now and then.
                    if (j.header) header_changes += n > 0, after_header += n > 0 && by_helper;
                    else if (!j.changes) total += n > 0, used += n > 0 && by_helper;
                    else others += n > 0, others_used += n > 0 && by_helper;
                    if (!good)
                        std::println("FAIL {} {} with {}: status {} and {}\n--- without\n{}--- with\n{}", j.name, j.options[0],
                                     changes[n].first, r[0].status, r[1].status, (said[0] + printed[0]).substr(0, 600), (said[1] + printed[1]).substr(0, 600));
                    if (!good && j.object)
                        for (int with : {0, 1})
                            std::println("  only in the object file {} kept headers: {}", with ? "with" : "without", extra(printed[with], printed[!with]).substr(0, 600));
                }
                if (!by_helper) std::this_thread::sleep_for(std::chrono::milliseconds(700));
            }
            // The helper ends when its place is gone.
            fs::remove_all(dir / "c");
        }
    };
    {
        std::vector<std::jthread> pool;
        for (unsigned t = std::max(2u, std::thread::hardware_concurrency() / 2); t--;) pool.emplace_back(worker);
    }
    std::println("{} changed programs, {} compiled from kept headers, {} of them since they were saved, {} wrong", total + others,
                 used + others_used, on_save, wrong);
    std::println("{} changes to a header, {} of them read before the compile", header_changes, after_header);
    return wrong || used * 10 < total * 8 || others_used * 2 < others;
}

// Without what is different in every run of some programs: addresses, and the time of day.
static std::string steady(std::string s) {
    auto digit = [&](size_t k) { return k < s.size() && std::isdigit(static_cast<unsigned char>(s[k])); };
    for (size_t k = 0; k < s.size(); ++k) {
        if (s.compare(k, 2, "0x") == 0) {
            size_t end = k + 2;
            while (end < s.size() && std::isxdigit(static_cast<unsigned char>(s[end]))) ++end;
            if (end - k > 9) s.replace(k, end - k, "ADDRESS");
        } else if (digit(k) && digit(k + 1) && s.compare(k + 2, 1, ":") == 0 && digit(k + 3) && digit(k + 4)
                   && s.compare(k + 5, 1, ":") == 0 && digit(k + 6) && digit(k + 7)) {
            s.replace(k, 8, "TIME");
        }
    }
    return s;
}

// Runs programs with ftlc run, which on a Mac starts them from memory, and once more from their file: the same output,
// messages and status.
static int runs(const std::string& ftlc) {
    struct Job {
        std::string name;
        Args flags;
        bool from_memory = true;
    };
    std::vector<Job> jobs;
    for (const std::string& f : sources("src/tools/train"))
        if (!fs::path(f).filename().string().starts_with("simd.")) jobs.push_back({f, {}});
    for (const Program& p : all)
        if (p.name == "json" || p.name == "fmt")
            jobs.push_back({(programs / p.name / "app.cpp").string(), p.name == "fmt" ? Args{"-DFMT_HEADER_ONLY", p.flags[0]} : p.flags});
    // How a program ends, what it is given, and what it may not write to.
    static const std::vector<std::pair<std::string, std::string>> own = {
        {"crash.c", "int main(void) { int* volatile p = 0; return *p; }\n"},
        {"abort.c", "#include <stdlib.h>\nint main(void) { abort(); }\n"},
        {"given.c", "#include <stdio.h>\nint main(int n, char** v) { for (int k = 1; k < n; k++) puts(v[k]); return 40 + n; }\n"},
        {"constant.c", "const char* const s[] = {\"a\", \"b\"};\nint main(void) { *(const char* volatile*)&s[1] = \"c\"; return 5; }\n"},
        {"deep.c", "int deep(int n) { volatile char a[1000]; a[0] = 1; return n ? deep(n - 1) + a[0] : 0; }\n"
                   "int main(void) { return deep(6000) == 6000 ? 7 : 1; }\n"},
        {"thrown.cpp", "#include <stdexcept>\nint main() { throw std::runtime_error(\"gone\"); }\n"},
        {"exit.cpp", "#include <cstdio>\n#include <cstdlib>\nstruct S { ~S() { std::puts(\"end\"); } } s;\n"
                     "int main() { std::atexit([] { std::puts(\"at exit\"); }); std::exit(3); }\n"},
        {"path.c", "#include <stdio.h>\n#include <unistd.h>\nint main(void) { char b[4096]; long n = readlink(\"/proc/self/exe\", b, 4095);\n"
                   "  b[n > 0 ? n : 0] = 0; puts(b); }\n"},
    };
    const fs::path top = fs::absolute(work / "runs");
    fs::remove_all(top), fs::create_directories(top);
    for (const auto& [name, text] : own) std::ofstream(top / name) << text, jobs.push_back({(top / name).string(), {}});
    // These have to start from their file: one for a debugger, and one with a function that the system finds by name.
    jobs.push_back({(top / "given.c").string(), {"-g"}, false});
#if defined(__APPLE__)
    std::ofstream(top / "found.c") <<
        "#include <stdio.h>\n__attribute__((import_module(\"env\"), import_name(\"dlsym\"))) void* find(void*, const char*);\n"
        "__attribute__((export_name(\"my_plugin_api\"))) int my_plugin_api(int x) { return x + 1; }\n"
        "int main(void) { int (*f)(int) = (int (*)(int))find((void*)-2, \"my_plugin_api\"); puts(f ? \"found\" : \"missing\"); return f ? f(41) : 1; }\n";
    jobs.push_back({(top / "found.c").string(), {}, false});
#endif
    const size_t half = jobs.size();
    std::atomic<size_t> next = 0;
    int wrong = 0, memory = 0, other_way = 0;
    std::mutex mu;
    auto worker = [&] {
        for (size_t k; (k = next++) < 2 * half;) {
            const Job& j = jobs[k % half];
            const char* level = k < half ? "-O0" : "-O3";
            fs::path dir = top / std::to_string(k);
            fs::create_directories(dir);
            std::string said[2];
            bool from_memory = false;
            int status[2];
            for (int file : {0, 1}) {
                Args a{"/usr/bin/env", "FTLC_NOCACHE=0", "FTLC_CACHE_DIR=" + (dir / "c").string(), "FTLC_KEEP_HEADERS=0",
                       file ? "FTLC_RUN_MEMORY=0" : "FTLC_RUN_MEMORY=trace", ftlc, "run", "-w", level};
                append(a, j.flags), append(a, {j.name, "one", "two words"});
                status[file] = run(a, "tests/small.cpp", (dir / "out").string(), (dir / "err").string()).status;
                std::string errors = contents(dir / "err");
                for (std::string_view note : {"ftlc: run: from memory\n", "ftlc: run: from its file\n"})
                    if (size_t at = errors.find(note); at != std::string::npos)
                        errors.erase(at, note.size()), from_memory = note.find("memory") != note.npos;
                said[file] = steady(contents(dir / "out") + errors);
            }
            std::lock_guard lock(mu);
            memory += from_memory;
            if (from_memory != j.from_memory) {
                ++other_way;
#if defined(__APPLE__)
                std::println("{} {} {}: started from {}", j.name, level, j.flags.empty() ? "" : j.flags[0], from_memory ? "memory" : "its file");
#endif
            }
            if (status[0] == status[1] && said[0] == said[1]) continue;
            ++wrong;
            std::println("FAIL {} {}: status {} and {}\n--- from memory\n{}--- from its file\n{}", j.name, level, status[0], status[1],
                         said[0].substr(0, 600), said[1].substr(0, 600));
        }
    };
    {
        std::vector<std::jthread> pool;
        for (unsigned t = std::max(2u, std::thread::hardware_concurrency() / 2); t--;) pool.emplace_back(worker);
    }
    std::println("{} programs, {} started from memory, {} wrong", 2 * half, memory, wrong);

    // One program, run by several at once just after it changed. The directory for programs is given relative to here.
    int late = 0;
    constexpr int rounds = 6, at_once = 8;
    const std::string many = fs::relative(top / "many").string();
    fs::create_directories(many);
    for (int r = 0; r < rounds; ++r) {
        std::ofstream(many + "/many.c") << "#include <stdio.h>\n#include <unistd.h>\nint main(void) { char b[4096]; long n = readlink(\"/proc/self/exe\", b, 4095);\n"
                                           "  printf(\"" << r << " %c\\n\", n > 0 ? b[0] : '?'); return 0; }\n";
        std::vector<std::jthread> pool;
        for (int k = 0; k < at_once; ++k)
            pool.emplace_back([&, k] {
                const std::string out = many + "/out" + std::to_string(k), err = many + "/err" + std::to_string(k);
                bool good = run({"/usr/bin/env", "FTLC_NOCACHE=0", "FTLC_CACHE_DIR=" + many + "/c", "FTLC_KEEP_HEADERS=0", ftlc, "run", "-w", many + "/many.c"},
                                "", out, err).ok() && contents(out) == std::to_string(r) + " /\n";
                std::lock_guard lock(mu);
                if (!good && !late++) std::println("FAIL several at once: {}{}", contents(out).substr(0, 300), contents(err).substr(0, 300));
            });
    }
    std::println("{} runs of one program, {} at once: {} wrong", rounds * at_once, at_once, late);
#if defined(__APPLE__)
    return wrong || late || other_way;
#else
    return wrong || late;
#endif
}

static int speed(const std::string& ref, const std::string& now, int rounds) {
    struct Case {
        const Program* program;
        std::string option;
        std::vector<double> ms[2], logs;
    };
    std::vector<Case> cases;
    for (const Program& p : all)
        for (const char* o : {"-O0", "-O3"}) cases.push_back({&p, o});
    fs::create_directories(work / "speed");
    std::mt19937 rng(1);
    std::vector<Case*> order;
    for (Case& c : cases) order.push_back(&c);
    for (int r = -1; r < rounds; ++r) {  // the first round only warms up
        std::shuffle(order.begin(), order.end(), rng);
        for (Case* c : order) {
            double ms[2];
            for (int k = 0, first = int(rng() % 2); k < 2; ++k) {
                int side = k ^ first;
                Args a = command(side ? now : ref, *c->program, {c->option}, (work / "speed" / c->program->name).string());
                Result x = run(a);
                if (!x.ok()) return std::println("{} {} {}: exit status {}", a[0], c->program->name, c->option, x.status), 1;
                ms[side] = x.ms;
            }
            if (r < 0) continue;
            // The two runs are next to each other in time: a slow moment of the machine hits both.
            c->ms[0].push_back(ms[0]), c->ms[1].push_back(ms[1]), c->logs.push_back(std::log(ms[1] / ms[0]));
        }
    }
    std::string text = "| Program | Reference, ms | New, ms | Ratio |\n|:--|--:|--:|--:|\n";
    std::vector<std::vector<double>> logs;
    for (Case& c : cases) {
        text += std::format("| {} {} | {:.1f} | {:.1f} | {:.3f} |\n", c.program->name, c.option, median(c.ms[0]), median(c.ms[1]),
                            std::exp(median(c.logs)));
        logs.push_back(c.logs);
    }
    Ratio t = ratio(logs, rng);
    bool slower = t.low > slower_limit;
    text += std::format("\n{}: new / reference = {:.3f} (95% range {:.3f} to {:.3f}), {} rounds\n", slower ? "SLOWER" : "ok", t.mid,
                        t.low, t.high, rounds);
    std::print("{}", text);
    if (const char* page = std::getenv("GITHUB_STEP_SUMMARY")) std::ofstream(page, std::ios::app) << "### Compile time\n\n" << text;
    return slower;
}

int main(int argc, char** argv) {
    std::string what = argc > 2 ? argv[1] : "";
    if (what != "edits" && what != "runs" && (argc < 4 || (what != "same" && what != "speed"))) {
        std::println(stderr, "usage: small same REF NEW [changes] | small speed REF NEW [rounds] | small edits NEW | small runs NEW");
        return 2;
    }
    if (!fs::exists(programs)) return std::println(stderr, "run this from the top directory of the repository"), 2;
    if (what == "edits" || what == "runs") {
        std::string ftlc = fs::absolute(argv[2]).string();
        if (access(ftlc.c_str(), X_OK)) return std::println(stderr, "{}: no such program", ftlc), 2;
        clean_environment();
        return what == "runs" ? runs(ftlc) : edits(ftlc);
    }
    std::string ref = fs::absolute(argv[2]).string(), now = fs::absolute(argv[3]).string(), more = argc > 4 ? argv[4] : "";
    for (const std::string& f : {ref, now})
        if (access(f.c_str(), X_OK)) return std::println(stderr, "{}: no such program", f), 2;
    clean_environment();
    return what == "same" ? same(ref, now, more == "changes") : speed(ref, now, more.empty() ? 15 : std::max(1, std::atoi(more.c_str())));
}
