// Quick checks of an ftlc on six small real programs: docs/testing.md. From the top directory:
//   ftlc run -O2 tests/small.cpp same REF NEW [changes]    both write the same bytes, and the programs NEW makes work
//   ftlc run -O2 tests/small.cpp speed REF NEW [rounds]    how long NEW takes next to REF; fails when it is clearly slower
//   ftlc run -O2 tests/small.cpp edits NEW                 with --keep-headers, a changed program compiles as without it
//   ftlc run -O2 tests/small.cpp meanings NEW              the same where the file changes what its headers do
//   ftlc run -O2 tests/small.cpp links NEW                 the same for a link of several .o files, one of them changed
//   ftlc run -O2 tests/small.cpp sources NEW               the same for several source files in one command
//   ftlc run -O2 tests/small.cpp large NEW                 the same for one large file, changed at its start, in the middle, at its end
//   ftlc run -O2 tests/small.cpp bodies NEW                the same for function bodies in it that mean something else further down
//   ftlc run -O2 tests/small.cpp runs NEW                  ftlc run: programs do the same from memory as from their file
//   ftlc run -O2 tests/small.cpp reuse NEW                 with --cache, a changed program gets the same bytes as without it
//   ftlc run -O2 tests/small.cpp c NEW [NATIVE]            the C programs of tests/c, and the real ones, print what they should.
//                                                          NEW may make RV64 programs; NATIVE then builds the simulator for them
//   ftlc run -O2 tests/small.cpp threads NEW               any number of threads writes the same bytes
//   ftlc run -O2 tests/small.cpp awake NEW                 a helper that keeps the Mac awake stops when it should
//   ftlc run -O2 tests/small.cpp ahead NEW                 a program that macOS examines ahead of time is moved, and never runs before
#include "tools.h"

#include <atomic>
#include <cctype>
#include <map>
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
    {"inline", {}},
    {"templates", {}},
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

// Whether a program does its job. What it should print is in expected.txt, which does not come from ftlc. The program can
// need another one to run it.
static bool works(const std::string& name, const Args& program, const fs::path& dir) {
    std::string a = (dir / "a").string(), b = (dir / "b").string();
    if (name == "zlib") {
        std::string text = (programs / "zlib/deflate.c").string();
        Args back = program;
        back.push_back("-d");
        return run(program, text, a).ok() && fs::file_size(a) < fs::file_size(text) / 2 && run(back, a, b).ok() && contents(b) == contents(text);
    }
    Args args = program;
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
            else if (j.program && !works(j.what, {out[1]}, dir)) wrong = "the program does not work";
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

// Does the jobs from 0 to n on several threads.
template <class F>
static void parallel(size_t n, F job) {
    std::atomic<size_t> next = 0;
    std::vector<std::jthread> pool;
    for (unsigned t = std::max(2u, std::thread::hardware_concurrency() / 2); t--;)
        pool.emplace_back([&] {
            for (size_t k; (k = next++) < n;) job(k);
        });
}

// The first line that is not the same in two texts, from each.
static std::pair<std::string, std::string> first_difference(const std::string& a, const std::string& b) {
    std::istringstream in_a(a), in_b(b);
    for (std::string x, y;;) {
        const bool more_a = bool(std::getline(in_a, x)), more_b = bool(std::getline(in_b, y));
        if (!more_a) x = "nothing";
        if (!more_b) y = "nothing";
        if (x != y || (!more_a && !more_b)) return {x, y};
    }
}

// The programs in tests/c, each at four levels, and those of the real programs that are C. A program with a line of types
// is built once for each. What they should print is in expected.txt; WRITE=1 writes it, which takes a compiler that is right.
static std::string native; // an ftlc for this machine, when the one to test makes RV64 programs
static int c_programs(const std::string& ftlc) {
    const fs::path from = "tests/c", dir = work / "c";
    struct Job {
        std::string name, file, type, level;
        const Program* real = nullptr;
        std::string printed;
    };
    std::vector<Job> jobs;
    for (const std::string& file : sources(from)) {
        std::string line, name = fs::path(file).stem().string(), type;
        std::ifstream(file) >> line >> type;
        std::vector<std::string> types{""};
        if (line == "//" && type == "types:") {
            std::getline(std::ifstream(file), line);
            std::istringstream words(line.substr(line.find(':') + 1));
            types = {std::istream_iterator<std::string>(words), {}};
        }
        for (const std::string& t : types)
            for (const char* level : {"-O0", "-O1", "-O2", "-O3"}) jobs.push_back({name + (t.empty() ? "" : " " + t), file, t, level});
    }
    for (const Program& p : all)
        if (p.name == "cjson" || p.name == "zlib" || p.name == "lua")
            for (const char* level : {"-O0", "-O1", "-O2", "-O3"}) jobs.push_back({p.name, "", "", level, &p});

    std::map<std::string, std::string> expected;
    std::ifstream list(from / "expected.txt");
    std::string* to = nullptr;
    for (std::string line; std::getline(list, line);)
        if (line.starts_with("== ")) to = &expected[line.substr(3)];
        else if (to) *to += line + "\n";

    fs::create_directories(dir);
    Args runner;
    auto command = [&](const std::string& compiler, const Job& j, const std::string& out, bool show) {
        Args a{compiler, "-w", "-std=c23", j.level};
        if (!j.type.empty()) a.push_back("-DT=" + j.type);
        if (show) a.push_back("-DSHOW");
        append(a, {j.file, "-o", out});
        return a;
    };
    auto print = [&](const Args& before, const std::string& program) {
        Args a = before;
        a.push_back(program);
        const int status = run(a, "", program + ".out", program + ".err").status;
        return contents(program + ".out") + "status " + std::to_string(status) + "\n";
    };
    const std::string first = (dir / "first").string();
    if (!run({ftlc, "tests/c/first.c", "-o", first}, "", "", first + ".err").ok()) return std::println("FAIL first: {}", contents(first + ".err")), 1;
    if (contents(first).starts_with("\177ELF")) {
        runner = {(dir / "rv64_run").string()};
        if (native.empty() || !run({native, "-O2", "src/tools/rv64_run.cpp", "-o", runner[0]}).ok()) return std::println("a native ftlc is needed for the simulator"), 2;
    }
    std::mutex mu;
    int bad = 0;
    parallel(jobs.size(), [&](size_t k) {
        Job& j = jobs[k];
        const fs::path place = dir / std::to_string(k);
        fs::create_directories(place);
        const std::string out = (place / "program").string();
        std::string wrong;
        if (!run(j.real ? ::command(ftlc, *j.real, {j.level}, out) : command(ftlc, j, out, false), "", "", out + ".err").ok()) wrong = "does not compile\n" + contents(out + ".err").substr(0, 600);
        else if (j.real) {
            Args program = runner;
            program.push_back(out);
            if (!works(j.name, program, place)) wrong = "the program does not work";
        } else if (j.printed = print(runner, out); j.printed != expected[j.name]) {
            auto [got, want] = first_difference(j.printed, expected[j.name]);
            wrong = "prints '" + got + "', should be '" + want + "'  " + contents(out + ".err").substr(0, 300);
            // Built again so that it prints each result, next to one from the other compiler: which is the first wrong one?
            const std::string shown = out + ".show", other = out + ".native";
            if (!native.empty() && run(command(ftlc, j, shown, true)).ok() && run(command(native, j, other, true)).ok()) {
                auto [bad_one, good_one] = first_difference(print(runner, shown), print({}, other));
                wrong += "\n    the first wrong result is '" + bad_one + "', should be '" + good_one + "'";
            }
        }
        std::lock_guard lock(mu);
        if (!wrong.empty() && !std::getenv("WRITE")) ++bad, std::println("FAIL {} {}: {}", j.name, j.level, wrong);
    });
    if (std::getenv("WRITE")) {
        std::ofstream file(from / "expected.txt");
        for (const Job& j : jobs)
            if (!j.real && j.level == "-O0") file << "== " << j.name << "\n" << j.printed;
    }
    std::println("c: {} builds, {} wrong", jobs.size(), bad);
    return bad != 0;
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

// The threads of a program can print in any order.
static std::string sorted_lines(const std::string& text) {
    std::vector<std::string> lines;
    for (size_t a = 0, b; a < text.size(); a = b + 1) b = std::min(text.find('\n', a), text.size()), lines.push_back(text.substr(a, b - a) + '\n');
    std::ranges::sort(lines);
    std::string all;
    for (const std::string& l : lines) all += l;
    return all;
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
    for (const char* o : {"-O0", "-O3"})
        jobs.push_back({"json -g -lm", "tests/programs/json/app.cpp", {o, "-g", "-lm", "-w", "-I", fs::absolute("tests/programs/json").string()}});
    jobs.push_back({"tinyxml2 -g -c", "tests/programs/tinyxml2/tinyxml2.cpp", {"-g", "-c", "-I", fs::absolute("tests/programs/tinyxml2").string()}, true});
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
    // Files that the rest of a program includes, all of them in each version.
    std::ofstream(parts / "table.h") << "1, 20,\n300 + BY,\n";
    std::ofstream(parts / "cases.h") << "case 1: return 10;\ncase 2: return BY;\n";
    std::ofstream(parts / "late.h") <<
        "#ifndef LATE_H\n#define LATE_H\n#include <limits.h>\n#include \"deep.h\"\n#ifdef __cplusplus\n#include <map>\n#include <string>\n"
        "struct Late { std::map<std::string, int> m; int at(const char* k) { if (!m.count(k)) throw 5; return m[k]; } };\n"
        "static inline int caught(void) { try { return Late().at(\"a\"); } catch (int e) { return e; } }\n#else\nstatic inline int caught(void) { return 5; }\n#endif\n"
        "static inline int late(int x) { return deep(x) * BY + (INT_MAX > 0); }\nstatic inline int late_line(void) { return __LINE__; }\n#endif\n";
    std::ofstream(parts / "deep.h") << "#pragma once\nstatic inline int deep(int x) { return x + 1; }\n";
    for (const char* f : {"late.c", "late.cpp"})
        std::ofstream(parts / f) << "typedef int number;\n#include <stdio.h>\nstruct Later;\nextern int far_away(number, struct Later*);\n#include <stddef.h>\n";
    std::ofstream(parts / "extra.h") << "static int extra(void) { return 44; }\n";
    const std::string table = "int t[] = {\n#include \"table.h\"\n};\n", late = "#include \"late.h\"\n#ifdef _WIN32\n#include <windows.h>\n#endif\n#ifdef EXTRA\n#include EXTRA\n#endif\n",
                      cases = "int pick(int x) {\n  switch (x) {\n#include \"cases.h\"\n  }\n  return BY + x;\n}\n#include <string.h>\n",
                      show = "int main(void) { number n = 4; return printf(\"%d %d %d %d %d %d %d %d\\n\", t[2], late(n), late_line(), caught(), pick(1), pick(2), (int)strlen(\"abc\"), __LINE__) < 0; }\n";
    const Changes in_late = {
        {"files in the middle", "#define BY 3\n" + table + late + cases + show},
        {"more lines before them", "#define BY 5\nint one(void) { return 1; }\n\n\nint two(void) { return BY; }\n" + table + "int three;\n" + late + cases + show},
        {"fewer lines", "#define BY 7\n" + table + late + cases + show},
        {"an unknown name after them", "#define BY 7\n" + table + late + cases + "int f(void) { return no_such_name; }\n" + show},
        {"an unknown name in them", "#define BY missing\n" + table + late + cases + show},
        {"a warning after them", "#define BY 9\n" + table + late + cases + "int f(void) { int x; int y = 2; return x; }\n" + show},
        {"one in a comment", "#define BY 11\n" + table + "/*\n" + late + "*/\n" + cases + "int main(void) { return printf(\"%d %d\\n\", t[2], pick(3)) < 0; }\n"},
        {"one that a macro names", "#define BY 13\n#define EXTRA \"extra.h\"\n" + table + late + cases + "int more(void) { return extra(); }\n" + show},
        {"one that is missing", "#define BY 12\n#define _WIN32 1\n" + table + late + cases + show},
        {"none left out", "#define BY 13\n" + table + late + cases + show},
        {"another order", "#define BY 14\n" + late + table + cases + show},
        {"the same order", "#define BY 15\n" + late + table + cases + show},
        {"one twice", "#define BY 16\n" + late + table + "int more[] = {\n#include \"table.h\"\n};\n" + cases + show},
        {"one twice again", "#define BY 17\n" + late + table + "int more[] = {\n#include \"table.h\"\n0};\n" + cases + show},
    };
    std::ofstream(parts / "quiet.h") << "#define QUIET _Pragma(\"GCC diagnostic push\") _Pragma(\"GCC diagnostic ignored \\\"-Wunused-variable\\\"\")\n"
                                        "#define LOUD _Pragma(\"GCC diagnostic pop\")\n";
    // Pragmas go by the place of a token among all others: here the header has as many as come before a pragma below.
    std::string many;
    for (int k = 0; k < 1000; ++k) many += "enum { E" + std::to_string(k) + " = " + std::to_string(k) + " };\n";
    std::ofstream(parts / "quiet2.h") << many << "QUIET\nstatic inline int in_header(void) { int hidden = 1; return 2; }\nLOUD\n";
    for (const char* f : {"pragmas.c", "pragmas.cpp"}) std::ofstream(parts / f) << "#include <stdio.h>\n#include \"quiet.h\"\n#include \"quiet2.h\"\n";
    const std::string unused = "(void) { int x = 1; return 2; }\n", ignore = "#pragma GCC diagnostic ignored \"-Wunused-variable\"\n",
                      sizes = "struct P { char c; int i; };\n#pragma pack(pop)\nstruct Q { char c; int i; };\nint main(void) { return printf(\"%d %d %d\\n\", (int)sizeof(struct P), (int)sizeof(struct Q), in_header()) < 0; }\n";
    std::string long_text;
    for (int k = 0; k < 1000; ++k) long_text += "enum { L" + std::to_string(k) + " = " + std::to_string(k) + " };\n";
    static const Changes in_pragmas = {
        {"a pack", "#pragma pack(push, 1)\n" + sizes},
        {"another pack", "#pragma  pack (push, 2)\nint f" + unused + sizes},
        {"a warning left out", "#pragma pack(push, 1)\n#pragma GCC diagnostic push\n" + ignore + "int f" + unused + "#pragma GCC diagnostic pop\nint g" + unused + sizes},
        {"from a macro of a header", "#pragma pack(push, 1)\nint e" + unused + "QUIET\nint f" + unused + "LOUD\nint g" + unused + sizes},
        {"left out to the end", "#pragma pack(push, 1)\nint e" + unused + ignore + "int f" + unused + "int g" + unused + sizes},
        {"an error instead", "#pragma pack(push, 1)\n#pragma GCC diagnostic error \"-Wunused-variable\"\nint f" + unused + sizes},
        {"in other files", "#pragma pack(push, 4)\n#pragma GCC visibility push(default)\nint f" + unused + "#pragma GCC visibility pop\n#pragma warning (disable : 4001)\n" + sizes},
        {"a loop", "#pragma pack(push, 1)\nint f(int* a, int n) { int s = 0;\n#pragma GCC unroll 4\n  for (int i = 0; i < n; i++) s += a[i]; return s; }\n" + sizes},
        {"a message", "#pragma pack(push, 1)\n#pragma message(\"said\")\n" + sizes},
        {"in a comment", "#pragma pack(push, 1)\n/* #pragma message(\"said\") */ // a pragma\n" + sizes},
        {"in the middle of a line", "#pragma pack(push, 1)\n/* one\n*/ #pragma GCC diagnostic ignored \"-Wunused-variable\"\nint f" + unused + sizes},
        {"on two lines", "#pragma pack(push, 1)\n#pragma GCC diagnostic \\\n ignored \"-Wunused-variable\"\nint f" + unused + sizes},
        {"after many lines", "#pragma pack(push, 1)\n" + long_text + "int e" + unused + ignore + "int f" + unused + sizes},
        {"after many lines again", "#pragma pack(push, 1)\n" + long_text + "int e" + unused + "int h" + unused + ignore + "int f" + unused + sizes},
        {"none", "int f" + unused + "struct P { char c; };\nstruct Q { int i; };\nint main(void) { return printf(\"%d\\n\", (int)sizeof(struct P)) < 0; }\n"},
    };
    for (const char* o : {"-O0", "-O3"})
        for (const char* f : {"pragmas.c", "pragmas.cpp"}) jobs.push_back({f, (parts / f).string(), {o, "-Wall", "-I", parts.string()}, false, &in_pragmas});
    for (const char* o : {"-O0", "-O3"})
        for (const char* f : {"late.c", "late.cpp"}) {
            jobs.push_back({f, (parts / f).string(), {o, "-Wall", "-I", parts.string()}, false, &in_late});
            jobs.push_back({f + std::string(" -c"), (parts / f).string(), {o, "-c", "-MD", "-I", parts.string()}, true, &in_late});
        }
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
    std::map<std::string, std::pair<int, int>> by_name;
    int wrong = 0, used = 0, total = 0, others_used = 0, others = 0, on_save = 0, errors = 0, after_header = 0, header_changes = 0;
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
                        printed[with] = std::to_string(p.status) + '\n' + sorted_lines(contents(dir / "printed"));
                    }
                }
                bool by_helper = false, saved = false, told = false;
                if (size_t at = said[1].find(note); at != std::string::npos) {
                    size_t end = said[1].find('\n', at);
                    const std::string how = said[1].substr(at + note.size(), end - at - note.size());
                    by_helper = how.starts_with("used"), saved = how != "used" && by_helper;
                    // With an error the ordinary compile has the last word, and the helper stays.
                    told = how.starts_with("not used");
                    said[1].erase(at, end + 1 - at);
                }
                // Without a helper, an open comment is reported at the header that comes after it.
                bool good = r[0].status == r[1].status && (said[0] == said[1] || changes[n].first == "an open comment")
                    && printed[0] == printed[1];
                {
                    std::lock_guard lock(mu);
                    wrong += !good, on_save += saved, errors += told && !good ? 0 : told;
                    by_helper |= told;
                    by_name[j.name].first += n > 0 && by_helper, by_name[j.name].second += n > 0;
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
            // None of the common changes gives a header another meaning, so the helper may go on reading ahead.
            if (!j.changes && fs::exists(dir / "c" / "headers"))
                for (const auto& e : fs::directory_iterator(dir / "c" / "headers"))
                    if (e.path().extension() == ".plain") {
                        std::lock_guard lock(mu);
                        ++wrong, std::println("FAIL {} {}: the helper does not read ahead any more", j.name, j.options[0]);
                    }
            // The helper ends when its place is gone.
            fs::remove_all(dir / "c");
        }
    };
    {
        std::vector<std::jthread> pool;
        for (unsigned t = std::max(2u, std::thread::hardware_concurrency() / 2); t--;) pool.emplace_back(worker);
    }
#if defined(__APPLE__)
    // With the default settings: a build of many files starts no helper, a compile of a file that somebody edits does, and
    // of many programs one after the other only the first gets one.
    {
        const fs::path dir = fs::absolute(work / "edits" / "m");
        fs::remove_all(dir), fs::create_directories(dir);
        const std::string file = (dir / "app.cpp").string(), app = contents("tests/programs/json/app.cpp"), cache = fs::relative(dir / "c").string();
        auto helpers = [&](const char* when, size_t expected, bool edit) {
            if (edit) std::ofstream(file) << app << "\nint " << when[0] << ";\n";
            Args a{"/usr/bin/env", "-u", "CI", "-u", "FTLC_NOCACHE", "-u", "SOURCE_DATE_EPOCH", "FTLC_CACHE_DIR=" + cache, ftlc, "-O0", "-w", file, "-I",
                   fs::absolute("tests/programs/json").string()};
            append(a, {"-c", "-o", file + ".o"});
            const bool ok = run(a, "", "", (dir / "said").string()).ok();
            size_t n = 0;
            for (int wait = 0; wait < (expected ? 40 : 10) && n <= expected && (!expected || n < expected); ++wait) {
                std::this_thread::sleep_for(std::chrono::milliseconds(50)), n = 0;
                if (fs::exists(dir / "c" / "headers"))
                    for (const auto& e : fs::directory_iterator(dir / "c" / "headers")) n += e.is_socket();
            }
            if (!ok || n != expected) ++wrong, std::println("FAIL helpers {}: {} instead of {}\n{}", when, n, expected, contents(dir / "said").substr(0, 300));
        };
        helpers("after the first compile", 0, true);
        helpers("built again without a change", 0, false);
        helpers("edited", 1, true);
        // One helper in two seconds: after a change to many files only the first one that is compiled gets one.
        std::this_thread::sleep_for(std::chrono::milliseconds(2100));
        {
            std::vector<std::jthread> pool;
            for (int k = 0; k < 6; ++k)
                pool.emplace_back([&, k] {
                    const std::string one = (dir / ("many" + std::to_string(k) + ".cpp")).string();
                    std::ofstream(one + ".o") << "old";
                    std::this_thread::sleep_for(std::chrono::milliseconds(20));
                    std::ofstream(one) << app;
                    run({"/usr/bin/env", "-u", "CI", "-u", "FTLC_NOCACHE", "-u", "SOURCE_DATE_EPOCH", "FTLC_CACHE_DIR=" + cache, ftlc, "-O0", "-w", "-c", one, "-o", one + ".o", "-I",
                         fs::absolute("tests/programs/json").string()});
                });
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1000));
        size_t many = 0;
        for (const auto& e : fs::directory_iterator(dir / "c" / "headers")) many += e.is_socket();
        if (many != 2) ++wrong, std::println("FAIL helpers after six changed files: {} instead of 2", many);
        std::this_thread::sleep_for(std::chrono::milliseconds(1200));
        bool built = true;
        for (int k = 0; k < 4; ++k)
            built &= run({"/usr/bin/env", "-u", "CI", "-u", "FTLC_NOCACHE", "-u", "SOURCE_DATE_EPOCH", "FTLC_CACHE_DIR=" + cache, ftlc, "-O0", "-w", file, "-I",
                 fs::absolute("tests/programs/json").string(), "-DAPP_NUMBER=" + std::to_string(k), "-o", (dir / ("app" + std::to_string(k))).string()}).ok();
        size_t n = 0;
        // Some more time after the first one is there, for others that should not come.
        for (int wait = 0, more = 0; wait < 100 && more < 10; ++wait, more += n > 2) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50)), n = 0;
            for (const auto& e : fs::directory_iterator(dir / "c" / "headers")) n += e.is_socket();
        }
        // Two are from before. On a busy machine these take longer than two seconds, and a second one gets a helper.
        if (!built || n < 3 || n > 4) ++wrong, std::println("FAIL helpers after four programs: {} instead of 3{}", n, built ? "" : ", and one does not compile");
        fs::remove_all(dir / "c");
    }
#endif
    for (const auto& [name, n] : by_name) std::print("{} {}/{}, ", name, n.first, n.second);
    std::println("by a helper");
    std::println("{} changed programs, {} compiled from kept headers, {} of them since they were saved, and {} more with an error; {} wrong", total + others,
                 used + others_used - errors, on_save, errors, wrong);
    std::println("{} changes to a header, {} of them read before the compile", header_changes, after_header);
    return wrong || used * 10 < total * 8 || others_used * 2 < others;
}

// Programs where the main file changes what the functions of a header do: an ordinary compile reads those at the end of the
// file, and a helper reads some of them before it has the file.
static int meanings(const std::string& ftlc) {
    struct Case {
        std::string name, header, main;
        const char* file = "m.cpp";
    };
    const std::string io = "#include <stdio.h>\n#include \"h.h\"\n";
    const std::string p = "struct P { int x; };\n", list = p + "template <class T> struct List { T v; void show() { print(v); } };\nstruct Scene { List<P> items; };\n";
    const std::string show = "int main() { Scene s{{{3}}}; s.items.show(); }\n";
    const std::string trait = "#include <stdio.h>\n" + p + "template <class T> struct Name { static const char* get() { return \"any\"; } };\ntemplate <class T> constexpr int number = 1;\n"
                              "template <class T> struct List { T v; void show() { printf(\"%s %d\\n\", Name<T>::get(), number<T>); } };\nstruct Scene { List<P> items; List<P*> more; };\n";
    const std::string owner = "#include <memory>\nstruct W { struct Impl; std::unique_ptr<Impl> p; W(); ~W(); };\n";
    const std::vector<Case> cases = {
        {"operator new", "inline int* make() { return new int(5); }\ninline void drop(int* p) { delete p; }\n",
         "#include <stdlib.h>\n" + io + "static int live;\n@void* operator new(size_t n) { ++live; return malloc(n); }\n@void operator delete(void* p) noexcept { --live; free(p); }\n"
         "@void operator delete(void* p, size_t) noexcept { --live; free(p); }\nint main() { int* p = make(); int a = live; drop(p); printf(\"%d %d\\n\", a, live); }\n"},
        {"operator new for a vector", "#include <vector>\ninline int sum() { std::vector<int> v(9, 2); int s = 0; for (int x : v) s += x; return s; }\n",
         "#include <stdlib.h>\n" + io + "static int calls;\n@void* operator new(size_t n) { ++calls; return malloc(n); }\n@void operator delete(void* p) noexcept { free(p); }\nint main() { int s = sum(); printf(\"%d %d\\n\", s, calls); }\n"},
        {"a hidden class", owner, io + "struct W::Impl { ~Impl() { puts(\"destroyed\"); } };\nW::W() : p(new Impl) {}\nW::~W() {}\nint main() { W w; }\n"},
        {"a hidden class with a plain pointer", "struct N;\nstruct Q { N* n; ~Q(); };\ntemplate <class T> void drop(T* t) { delete t; }\nstruct R { Q* q; N* n; void end() { drop(n); } };\n",
         io + "struct N { ~N() { puts(\"destroyed\"); } };\nQ::~Q() {}\nint main() { R r{nullptr, new N}; r.end(); }\n"},
        {"a base class that comes later", "struct Base { int b = 1; };\nstruct Shape;\ntemplate <class T> int kind(T*) { return __is_base_of(Base, T); }\ntemplate <class T> int whole(T* t) { return requires { sizeof(*t); }; }\n"
                                          "inline int ask(Shape* s) { return whole(s); }\n",
         io + "struct Shape : Base {};\nint main() { Shape s; printf(\"%d %d\\n\", kind(&s), ask(&s)); }\n"},
        {"an overload", "#include <stdio.h>\ninline void print(...) { puts(\"any\"); }\n" + list, io + "@void print(P p) { printf(\"P %d\\n\", p.x); }\n" + show},
        {"an overload in a namespace", "#include <stdio.h>\nnamespace n { struct P { int x; }; inline void print(...) { puts(\"any\"); } }\ntemplate <class T> struct List { T v; void show() { print(v); } };\nstruct Scene { List<n::P> items; };\n",
         io + "@namespace n { void print(P p) { printf(\"P %d\\n\", p.x); } }\n" + show},
        {"an overload by a using-declaration", "#include <stdio.h>\nnamespace n { struct P { int x; }; inline void print(...) { puts(\"any\"); } }\nnamespace o { inline void print(n::P p) { printf(\"o %d\\n\", p.x); } }\n"
                                               "template <class T> struct List { T v; void show() { print(v); } };\nstruct Scene { List<n::P> items; };\n",
         io + "@namespace n { using o::print; }\n" + show},
        {"an overload that is a template", "#include <stdio.h>\ninline void print(...) { puts(\"any\"); }\n" + list, io + "@template <class T> void print(T p) { printf(\"T %d\\n\", p.x); }\n" + show},
        {"an operator", "#include <map>\nstruct P { int x; operator int() const { return x; } };\nstruct S { std::map<P, int> m; };\n",
         io + "@bool operator<(P a, P b) { return a.x > b.x; }\nint main() { S s; s.m[P{1}] = 1; s.m[P{2}] = 2; for (auto& [k, v] : s.m) printf(\"%d \", k.x); puts(\"\"); }\n"},
        {"an operator of an enum", "enum E { A, B, C };\ntemplate <class T> struct Next { T v; int go() { return int(v + v); } };\ninline int two(E e) { return Next<E>{e}.go(); }\ninline int plus(int x) { return int(A + B) + x; }\n",
         io + "@E operator+(E, E) { return A; }\nint main() { printf(\"%d %d\\n\", two(B), Next<E>{C}.go()); }\n"},
        {"a constraint", "#include <stdio.h>\n" + p + "template <class T> concept Shown = requires(T t) { print(t); };\ntemplate <class T> struct List { T v; void show() { if constexpr (Shown<T>) print(v); else puts(\"not shown\"); } };\nstruct Scene { List<P> items; };\n",
         io + "@void print(P p) { printf(\"P %d\\n\", p.x); }\n" + show},
        {"a specialization", trait, io + "@template <> struct Name<P> { static const char* get() { return \"P\"; } };\n" + show},
        {"a partial specialization", trait, io + "@template <class T> struct Name<T*> { static const char* get() { return \"pointer\"; } };\nint main() { Scene s{}; s.more.show(); s.items.show(); }\n"},
        {"a variable template", trait, io + "@template <> constexpr int number<P> = 7;\n" + show},
        {"a partial variable template", trait, io + "@template <class T> constexpr int number<T*> = 8;\nint main() { Scene s{}; s.more.show(); }\n"},
        {"a hash", "#include <unordered_map>\nstruct P { int x; bool operator==(const P&) const = default; };\nstruct S;\ntemplate <class K> struct Table { std::unordered_map<int, K> m; };\nusing Mine = Table<P>;\n",
         io + "template <> struct std::hash<P> { size_t operator()(P p) const { puts(\"hash\"); return size_t(p.x); } };\nint main() { std::unordered_map<P, int> m; m[P{3}] = 4; Mine t; t.m[1] = {5}; printf(\"%d %d\\n\", m[P{3}], t.m[1].x); }\n"},
        {"a member that is specialized", p + "template <class T> struct B { T t; void show(); };\ntemplate <class T> void B<T>::show() { t.x = 9; }\nstruct S { B<P> b; };\n",
         io + "@template <> void B<P>::show() { t.x = 1; }\nint main() { S s; s.b.show(); printf(\"%d\\n\", s.b.t.x); }\n"},
        {"an instantiation by name", "template <class T> struct B { T t{}; int go() { return sizeof(T); } };\ntemplate <class T> int size(T) { return sizeof(T); }\n",
         io + "template struct B<short>;\ntemplate int size<char>(char);\nextern template struct B<int>;\ntemplate struct B<int>;\nint main() { printf(\"%d %d\\n\", B<int>().go(), size('a')); }\n"},
        {"a deduction guide", "template <class T> struct Box { T v; Box(T x) : v(x) {} };\ntemplate <class T> int size(T x) { return sizeof(Box(x).v); }\ninline int one() { return size('a'); }\n",
         io + "@Box(char) -> Box<long>;\nint main() { printf(\"%d\\n\", one()); }\n"},
        {"a default argument", "int f(int a, int b);\ninline int f(long) { return 1; }\ntemplate <class T> int call(T x) { return f(x); }\ninline int one() { return call(1L); }\n", io + "@int f(int a, int b = 4);\nint f(int a, int b) { return a + b; }\nint main() { printf(\"%d %d\\n\", one(), f(2, 3)); }\n"},
        {"a function of the library", "#include <string.h>\n#include <stdlib.h>\ninline int length(const char* s) { char* c = strdup(s); int n = int(strlen(c)); free(c); return n; }\n",
         io + "@extern \"C\" size_t strlen(const char* s) { size_t n = 0; while (s[n]) ++n; return n + 100; }\nint main() { printf(\"%d\\n\", length(\"abc\")); }\n"},
        {"a file that includes itself", "",
         "#include <stdio.h>\n#ifndef IN\n#define IN 1\n#include \"m.c\"\n#undef IN\n#define IN 2\n#endif\n#if IN == 1\nstatic int inner(void) { return 1; }\n#else\nint main(void) { printf(\"%d\\n\", inner()); }\n#endif\n", "m.c"},
        {"a header that includes the main file", "#ifndef H\n#define H\n#define PART\n#include \"m.c\"\n#undef PART\n#endif\n",
         "#include <stdio.h>\n#include \"h.h\"\n#ifdef PART\nstatic int part(void) { return 2; }\n#else\nint main(void) { printf(\"%d\\n\", part()); }\n#endif\n", "m.c"},
        {"a qualified call", "#include <stdio.h>\nnamespace n { struct P { int x; }; inline void print(...) { puts(\"any\"); } }\ntemplate <class T> struct List { T v; void show() { n::print(v); } };\nstruct Scene { List<n::P> items; };\ninline void once(n::P p) { n::print(p); ::n::print(p); }\n",
         io + "@namespace n { void print(P p) { printf(\"P %d\\n\", p.x); } }\nint main() { Scene s{{{3}}}; s.items.show(); once(s.items.v); }\n"},
        {"a call after a comparison", "#include <stdio.h>\nstruct P { int x; };\ninline int rank(...) { return 1; }\ntemplate <class T> bool below(T v, int a) { return a > ::rank(v); }\ntemplate <class T> int half(T v, int a) { return a >> ::rank(v); }\ninline int all() { return below(P{3}, 2) * 100 + half(P{3}, 64); }\n",
         io + "@int rank(P p) { return p.x; }\nint main() { printf(\"%d\\n\", all()); }\n"},
        {"a call from an ordinary function", "#include <stdio.h>\ninline void print(double) { puts(\"double\"); }\ninline void print(...) { puts(\"any\"); }\ninline void both() { print(1); print(\"a\"); }\ntemplate <class T> void each(T x) { print(x); }\ninline void more() { each(2); each(\"b\"); }\n",
         io + "@void print(int) { puts(\"int\"); }\n@void print(const char*) { puts(\"text\"); }\nint main() { both(); more(); }\n"},
        {"a call with template arguments", "#include <stdio.h>\n" + p + "template <class T> void print(T, long) { puts(\"first\"); }\ntemplate <class T> struct List { T v; void show() { print<T>(v, 1); } };\nstruct Scene { List<P> items; };\n",
         io + "@template <class T> void print(T, int) { puts(\"second\"); }\n" + show},
        {"a using-directive", "#include <stdio.h>\nnamespace n { inline void print(int) { puts(\"n\"); } }\ninline void print(double) { puts(\"double\"); }\ntemplate <class T> void each(T x) { print(x); }\ninline void both() { print(1); each(2); }\n",
         io + "@using namespace n;\nint main() { both(); }\n"},
        {"using namespace std", "#include <stdio.h>\n#include <stdlib.h>\n#include <algorithm>\n#include <string>\ninline int max(int a, int b) { puts(\"own max\"); return a > b ? a : b; }\ntemplate <class T> void swap(T& a, T& b) { puts(\"own swap\"); T c = a; a = b; b = c; }\n"
                                "inline int size(const std::string& s) { puts(\"own size\"); return int(s.size()); }\nstruct V { double x; };\ntemplate <class T> int most(T a, T b) { return max(a, b); }\ntemplate <class T> void turn(T& a, T& b) { swap(a, b); }\n"
                                "template <class T> int length(T s) { return size(s); }\ntemplate <class T> double positive(T x) { return abs(x); }\n"
                                "inline int all() { int x = 1, y = 2; turn(x, y); std::string s = \"x\", t = \"y\"; turn(s, t); return most(3, 4) + most(3L, 4L) + length(std::string(\"abcd\")) + x + int(positive(-3) * 10); }\n",
         io + "@using namespace std;\nint main() { printf(\"%d\\n\", all()); }\n"},
        {"using namespace std in a function", "#include <string>\n#include <vector>\ntemplate <class T> int count(const std::vector<T>& v) { return int(v.size()); }\ninline int all() { return count(std::vector<std::string>(3)); }\n",
         io + "// using namespace std;\nint main() {\n@  using namespace std;\n  printf(\"%d\\n\", all()); }\n"},
        {"a namespace in a namespace", "#include <stdio.h>\nnamespace o { inline void print(int) { puts(\"o\"); } }\nnamespace n { inline void print(double) { puts(\"double\"); } template <class T> void each(T x) { print(x); } inline void all() { each(1); } }\n",
         io + "@namespace n { using namespace o; }\nint main() { n::all(); }\n"},
        {"a friend", "#include <stdio.h>\ntemplate <class T> void print(const T&) { puts(\"any\"); }\ntemplate <class T> struct List { T* v; void show() { print(*v); } };\nstruct Q;\nstruct Scene { List<Q> items; };\n",
         io + "struct Q { int x; friend void print(const Q& q) { printf(\"Q %d\\n\", q.x); } };\nint main() { Q q{4}; Scene s{{&q}}; s.items.show(); }\n"},
        {"a conversion", "#include <stdio.h>\nstruct Q;\nstruct Any { template <class T> Any(const T&) {} };\ninline void take(Any) { puts(\"any\"); }\ninline void take(const void*) { puts(\"pointer\"); }\ntemplate <class T> void give(T* t) { take(t); if constexpr (requires { t->x; }) puts(\"x\"); else puts(\"no x\"); }\ninline void both(Q* q) { give(q); }\n",
         io + "struct Q { int x; };\nint main() { Q q{4}; both(&q); }\n"},
        {"a loop over a class", "#include <stdio.h>\nnamespace n { struct R { int v[3] = {1, 2, 3}; }; template <class T> int* begin(T& r) { return r.v; } template <class T> int* end(T& r) { return r.v + 3; } }\ntemplate <class T> int sum(T r) { int s = 0; for (int x : r) s += x; return s; }\ninline int all() { return sum(n::R()); }\n",
         io + "@namespace n { int* end(R& r) { return r.v + 2; } }\nint main() { printf(\"%d\\n\", all()); }\n"},
        {"a swap", "#include <algorithm>\n#include <vector>\nnamespace n { struct P { int x; }; }\ntemplate <class T> void turn(std::vector<T>& v) { using std::swap; swap(v[0], v[1]); std::ranges::reverse(v); std::sort(v.begin(), v.end(), [](const T& a, const T& b) { return a.x < b.x; }); }\ninline void all(std::vector<n::P>& v) { turn(v); }\n",
         io + "@namespace n { void swap(P& a, P& b) { int x = a.x; a.x = b.x + 10, b.x = x + 10; } }\nint main() { std::vector<n::P> v{{1}, {2}, {3}}; all(v); for (auto& p : v) printf(\"%d \", p.x); puts(\"\"); }\n"},
        {"an equality", "#include <algorithm>\n#include <vector>\nstruct P { int x; operator int() const { return x; } };\ninline int count(const std::vector<P>& v) { return int(std::count(v.begin(), v.end(), P{2})) * 10 + int(std::find(v.begin(), v.end(), P{3}) - v.begin()); }\n",
         io + "@bool operator==(const P&, const P&) { return true; }\nint main() { printf(\"%d\\n\", count({{1}, {2}, {3}})); }\n"},
        {"a constant", "extern const int size;\nstruct T { int a[4]; };\ninline int get() { return size; }\ntemplate <class X> int twice(X) { return size * 2; }\ninline int all() { return twice(1) + get(); }\nextern int table[];\ninline int second() { return table[1]; }\n",
         io + "const int size = 5;\nint table[] = {1, 2, 3};\nint main() { printf(\"%d %d %d\\n\", all(), second(), int(sizeof table)); }\n"},
        {"an enum", "enum class E : int;\ntemplate <class T> int value(T t) { return int(t); }\ninline int all(E e) { return value(e); }\n",
         io + "enum class E : int { A = 3, B };\n@int operator+(E e, int x) { return int(e) - x; }\n@int operator+(E e) { return -int(e); }\nint main() { printf(\"%d\\n\", all(E::B)); }\n"},
        {"a hidden class template", "#include <memory>\n#include <stdio.h>\ntemplate <class T> struct Node;\nstruct List { std::unique_ptr<Node<int>> p; List(); ~List(); };\n"
         "inline void reset(List& l) { l.p.reset(); }\n",
         io + "template <class T> struct Node { ~Node() { puts(\"destroyed\"); } };\nList::List() : p(new Node<int>) {}\nList::~List() {}\n"
         "int main() { List l; reset(l); puts(\"end\"); }\n"},
        {"a hidden template in a class", "#include <stdio.h>\nstruct Own { template <class T> struct Slot; Slot<int>* p; void drop() { delete p; } };\n"
         "template <class T> void drop(T& t) { t.drop(); }\ninline void go(Own& o) { drop(o); }\n",
         io + "template <class T> struct Own::Slot { ~Slot() { puts(\"destroyed\"); } };\nint main() { Own o{new Own::Slot<int>}; go(o); puts(\"end\"); }\n"},
        {"a base class of a hidden template", "#include <stdio.h>\nstruct Base {};\ntemplate <class T> struct D;\ninline const char* take(const Base*) { return \"base\"; }\n"
         "inline const char* take(const void*) { return \"void\"; }\ntemplate <class T> const char* pick(T* t) { return take(t); }\n"
         "inline const char* go(D<int>* d) { return pick(d); }\n",
         io + "template <class T> struct D : Base {};\nint main() { D<int> d; puts(go(&d)); }\n"},
        {"a default argument of a template", "#include <stdio.h>\ntemplate <class T, int N> struct Arr;\n"
         "template <class T> int count() { if constexpr (requires { typename Arr<T>; }) return 20; else return 7; }\ninline int go() { return count<int>(); }\n",
         io + "template <class T, int N = 5> struct Arr;\nint main() { printf(\"%d\\n\", go()); }\n"},
        {"a call in a constraint", "#include <stdio.h>\n#include <vector>\nstruct P { int x; };\ntemplate <class T> concept Shown = requires(const T& t) { show(t); };\n"
         "template <class T> const char* how(const T&) { return Shown<T> ? \"shown\" : \"hidden\"; }\ninline void use() { puts(how(P{1})); }\n",
         io + "@void show(const P&) {}\nint main() { use(); }\n"},
        {"a call in a type", "#include <stdio.h>\n#include <type_traits>\n#include <utility>\nstruct P { int x; };\ninline void show(int) {}\n"
         "template <class T, class = void> struct Has { static constexpr int v = 0; };\n"
         "template <class T> struct Has<T, std::void_t<decltype(show(std::declval<T>()))>> { static constexpr int v = 1; };\n"
         "template <class T> constexpr bool shows = requires(T t) { show(t); };\ntemplate <class T> int no() { return noexcept(noexcept(show(T{}))); }\n"
         "template <class T> int go() { return Has<T>::v * 10 + shows<T>; }\ninline int use() { return go<P>(); }\n",
         io + "@void show(const P&) {}\nint main() { printf(\"%d\\n\", use()); }\n"},
        {"a call that only a constraint has", "#include <stdio.h>\nstruct P { int x; };\ntemplate <class T> concept Tup = requires(T t) { get<0>(t); };\n"
         "template <class T> concept Rng = requires(T t) { begin(t); };\ntemplate <class T> int go(T) { return Tup<T> * 10 + Rng<T>; }\n"
         "inline int use() { return go(P{1}); }\n",
         io + "@template <int N> int get(P p) { return p.x; }\n@int* begin(P&) { return nullptr; }\nint main() { printf(\"%d\\n\", use()); }\n"},
        {"an address operator", "#include <stdio.h>\nstruct P { int x; };\ntemplate <class T> int null(T& t) { return &t == nullptr; }\ninline int use() { P p{1}; return null(p); }\n",
         io + "@P* operator&(P&) { return nullptr; }\nint main() { printf(\"%d\\n\", use()); }\n"},
        {"a comma operator", "#include <stdio.h>\nstruct P { int x; };\ntemplate <class T> int five(T t) { return (t, 5); }\ninline int use() { return five(P{1}); }\n",
         io + "@int operator,(P p, int) { return 6; }\nint main() { printf(\"%d\\n\", use()); }\n"},
        {"a comparison of two enums", "#include <stdio.h>\n#include <compare>\nenum class A { a }; enum class B { b };\n"
         "template <class T, class U> int less(T t, U u) { if constexpr (requires { t < u; }) return t < u; else return 7; }\n"
         "inline int use() { return less(A::a, B::b); }\n",
         io + "@std::strong_ordering operator<=>(A, B) { return 1 <=> 2; }\nint main() { printf(\"%d\\n\", use()); }\n"},
        {"the values of an enum", "#include <stdio.h>\nenum class Color : int;\nnamespace n { enum class E : int; }\n"
         "template <class E> const char* last(E) { if constexpr (requires { E::last; }) return \"has last\"; else return \"no last\"; }\n"
         "struct Pen { Color c; n::E e; void show() const { puts(last(c)); puts(last(e)); } };\ntemplate <class T> void all(T t) { t.show(); }\n"
         "inline void go(Color c, n::E e) { all(Pen{c, e}); }\n",
         io + "enum class Color : int { red, last };\nenum class n::E : int { x, last };\nint main() { go(Color::red, n::E::x); }\n"},
        {"the value of a constant", "#include <stdio.h>\nextern const int size;\nstruct S { static const int n; static int tab[]; };\ntemplate <int N> struct K {};\n"
         "template <class T> int isc() { if constexpr (requires { typename K<(T{}, size)>; }) return 1; else return 0; }\n"
         "template <class T> int isn() { if constexpr (requires { typename K<(T{}, S::n)>; }) return 1; else return 0; }\n"
         "template <class T> int ist() { if constexpr (requires { T{} + sizeof(S::tab); }) return 1; else return 0; }\n"
         "inline int go() { return isc<int>() * 100 + isn<int>() * 10 + ist<int>(); }\n",
         io + "const int size = 5;\nconst int S::n = 7;\nint S::tab[] = {1, 2};\nint main() { printf(\"%d\\n\", go()); }\n"},
        {"the value of a constant in a template", "#include <stdio.h>\ntemplate <class T> struct S { static const int k; };\ntemplate <int N> struct Num {};\n"
         "template <class T> int cap(T) { return requires { typename Num<S<T>::k + 0>; }; }\ninline int all() { return cap(1); }\n",
         io + "template <class T> const int S<T>::k = 5;\nint main() { printf(\"%d\\n\", all()); }\n"},
        {"a qualified call in a constraint", "#include <stdio.h>\nnamespace n { struct Q {}; void show(Q); }\nstruct P { int x; };\n"
         "template <class T> concept Shown = requires(const T& t) { n::show(t); };\ntemplate <class T> int how(const T&) { return Shown<T>; }\n"
         "inline int use() { return how(P{1}); }\n",
         io + "@namespace n { void show(const P&) {} }\nint main() { printf(\"%d\\n\", use()); }\n"},
        {"a function object", "#include <stdio.h>\nstruct P { int x; };\ntemplate <class T> int f1(T t) { if constexpr (requires { conv(t); }) return 1; else return 0; }\n"
         "inline int use() { return f1(P{1}); }\n",
         io + "@inline constexpr auto conv = [](auto) { return 1; };\nint main() { printf(\"%d\\n\", use()); }\n"},
        {"an operator for a type of a C header", "#include <stdio.h>\n#include <time.h>\ntemplate <class T> const char* k(T a) { if constexpr (requires { a < a; }) return \"less\"; else return \"none\"; }\n"
         "inline const char* all() { return k(timespec{}); }\n",
         io + "@bool operator<(timespec a, timespec b) { return a.tv_sec < b.tv_sec; }\nint main() { puts(all()); }\n"},
        {"an operator for a type of the library", "#include <stdio.h>\n#include <string>\ninline int same(const std::string& a, const std::string& b) { return a == b; }\n"
         "template <class T> int same2(const T& a, const T& b) { return a == b; }\n"
         "inline int all() { return same(\"a\", \"A\") * 10 + same2(std::string(\"a\"), std::string(\"A\")); }\n",
         io + "@bool operator==(const std::string& a, const std::string& b) { return true; }\nint main() { printf(\"%d\\n\", all()); }\n"},
        {"a variable in a nearer namespace", "#include <stdio.h>\ninline int level = 1;\nnamespace n { struct S { int get() const { return level; } }; }\n",
         io + "@namespace n { int level = 2; }\nint main() { printf(\"%d\\n\", n::S().get()); }\n"},
        {"a namespace that the header leaves open", "#include <stdio.h>\nnamespace n {\ninline int one() { return 1; }\n",
         io + "}\nint main() { printf(\"%d\\n\", n::one()); }\n"},
        {"functions that the header declares", "#pragma once\n#include <stdio.h>\n#include <string>\nint old(int x);\nstd::string name(const std::string& s);\n"
         "namespace app { struct Shape { int w, h; int area() const; }; int scale(const Shape& s, int by); extern int count; }\n"
         "template <class T> T twice(T x) { return old(x) + old(x); }\n"
         "inline int more(const app::Shape& s) { ++app::count; return app::scale(s, 2) + twice(3); }\ninline std::string greet() { return name(\"x\") + \"!\"; }\n",
         io + "int old(int x) { return x + 1; }\nstd::string name(const std::string& s) { return \"n\" + s; }\n"
         "namespace app { int count = 3; int Shape::area() const { return w * h; } int scale(const Shape& s, int by) { return s.area() * by; } }\n"
         "@static int unused_one() { return 1; }\nint main() { app::Shape s{2, 3}; printf(\"%d %s %d\\n\", more(s), greet().c_str(), app::count); }\n"},
        {"names that are words in contracts", "#include <stdio.h>\ntemplate <class T> T pre(T x) { return x + 1; }\ninline int go() { int post = 3; return pre(post); }\n",
         io + "@static int other() { int pre = 4; return pre; }\nint both(int post) { int pre = 2; return post + pre; }\nint main() { int pre = go(); printf(\"%d %d\\n\", pre, both(pre)); }\n"},
        {"nothing", "#include <vector>\n" + p + "template <class T> int size(const std::vector<T>& v) { return int(v.size()); }\ninline int two() { return size(std::vector<P>(2)); }\n",
         io + "void print(P) {}\nstruct Q { P p; };\ntemplate <class T> int size(T) { return 0; }\nint main() { printf(\"%d\\n\", two()); }\n"},
    };
    std::atomic<size_t> next = 0;
    int wrong = 0, used = 0, total = 0;
    std::mutex mu;
    auto worker = [&] {
        for (size_t k; (k = next++) < cases.size() * 2;) {
            const Case& c = cases[k / 2];
            const char* level = k % 2 ? "-O3" : "-O0";
            // A line with @ is not in the first two versions, or not in the third: a helper has read ahead without it, or with it.
            const bool grows = (k / 2 + k) % 2;
            std::string without, whole = c.main;
            for (size_t at = 0, end; at < c.main.size(); at = end) {
                end = std::min(c.main.find('\n', at), c.main.size() - 1) + 1;
                if (c.main[at] != '@') without += c.main.substr(at, end - at);
            }
            std::erase(whole, '@');
            const fs::path dir = fs::absolute(work / "meanings" / std::to_string(k));
            fs::remove_all(dir), fs::create_directories(dir);
            const std::string cache = "FTLC_CACHE_DIR=" + (work / "meanings" / std::to_string(k) / "c").string(), file = (dir / c.file).string();
            std::ofstream(dir / "h.h") << c.header;
            std::string hows;
            for (int n = 0; n < 5; ++n) {
                std::ofstream(file) << ((grows ? n < 2 : n == 2) ? without : whole) << "int added" << n << ";\n";
                // Every second change is asked for when it is saved and compiled.
                if (n % 2) std::this_thread::sleep_for(std::chrono::milliseconds(150));
                std::string text[2];
                for (int with : {1, 0}) {
                    const std::string out = (dir / "program").string(), errors = (dir / "said").string();
                    fs::remove(out);
                    const Result r = run({"/usr/bin/env", cache, with ? "FTLC_KEEP_HEADERS=trace" : "FTLC_KEEP_HEADERS=0", "FTLC_NOCACHE=1", ftlc, level, "-w", file, "-o", out}, "", "", errors);
                    std::string said = contents(errors);
                    if (size_t at = said.find("ftlc: kept headers: "); at != std::string::npos) {
                        const size_t end = said.find('\n', at);
                        if (n) hows += " [" + said.substr(at + 20, end - at - 20) + "]";
                        std::lock_guard lock(mu);
                        if (n) ++total, used += said.compare(at + 20, 4, "used") == 0;
                        said.erase(at, end + 1 - at);
                    }
                    text[with] = std::to_string(r.status) + "\n" + said;
                    if (r.ok()) {
                        const Result p = run({out}, "", (dir / "printed").string());
                        text[with] += std::to_string(p.status) + "\n" + contents(dir / "printed");
                    } else {
                        text[with] += "does not compile\n";
                    }
                }
                std::lock_guard lock(mu);
                if (text[0] != text[1] || text[0].ends_with("does not compile\n"))
                    ++wrong, std::println("FAIL {} {} version {}{}\n--- without\n{}--- with\n{}", c.name, level, n, hows, text[0].substr(0, 600), text[1].substr(0, 600));
                if (n < 4) std::this_thread::sleep_for(std::chrono::milliseconds(n % 2 ? 400 : 250));
            }
            if (std::getenv("SHOW")) std::println("{} {}:{}", c.name, level, hows);
            fs::remove_all(dir / "c");
        }
    };
    {
        std::vector<std::jthread> pool;
        for (unsigned t = std::max(2u, std::thread::hardware_concurrency()); t--;) pool.emplace_back(worker);
    }
    std::println("{} programs that change what a header does, {} of {} builds after an edit by a helper, {} wrong", cases.size(), used, total, wrong);
    return wrong != 0;
}

// Programs of several files, where one object file changes and the rest is linked again: with a helper that has read the
// other files, and without one. In C the helper puts the changed file last, so everything that goes by the order of the files
// is in here. `sources` gives the source files to one command, and no object files.
static int links(const std::string& ftlc, bool sources_only) {
    const std::string mode = sources_only ? "sources" : "links";
    struct Edit {
        std::string what, file, text;
    };
    struct Job {
        std::string name;
        Args options, files;  // in the order of the link
        std::vector<Edit> edits;
        const Program* real = nullptr;
        fs::path from;
    };
    std::vector<Job> jobs;
    const std::string say = "#include <cstdio>\nstruct Say { const char* s; Say(const char* t) : s(t) { std::puts(t); } ~Say() { std::printf(\"end %s\\n\", s); } };\n";
    const std::string c = "#include <stdio.h>\n";
    auto small = [&](std::string name, std::vector<Edit> files, std::vector<Edit> edits) {
        for (const char* o : {"-O0", "-O3"}) {
            Job j{name, {o}, {}, {}, nullptr, {}};
            const fs::path dir = fs::absolute(work / mode / (name + o) / "from");
            fs::create_directories(dir);
            for (const Edit& f : files) {
                std::ofstream(dir / f.file) << f.text;
                if (!f.file.ends_with(".h")) j.files.push_back(f.file);
            }
            // The first edit only makes the helper know which file changes.
            for (const Edit& e : edits) j.edits.push_back(e);
            j.from = dir;
            jobs.push_back(std::move(j));
        }
    };
    small("start-up",
          {{"", "a.cpp", say + "Say a{\"a1\"};\n"}, {"", "b.cpp", say + "Say b{\"b1\"};\nint main() { std::puts(\"main\"); }\n"}, {"", "c.cpp", say + "Say c{\"c1\"};\n"}},
          {{"the first file", "a.cpp", say + "Say a{\"a2\"};\n"},
           {"nothing at the start", "a.cpp", say + "int a;\n"},
           {"still nothing", "a.cpp", say + "int a = 3;\n"},
           {"something again", "a.cpp", say + "Say a{\"a3\"};\n"},
           {"the middle file", "b.cpp", say + "Say b{\"b2\"};\nint main() { std::puts(\"main 2\"); }\n"},
           {"the last file", "c.cpp", say + "Say c{\"c2\"};\n"},
           {"the last file again", "c.cpp", say + "Say c{\"c3\"}, d{\"d3\"};\n"},
           {"the last file once more", "c.cpp", say + "Say c{\"c4\"};\nstatic int n = std::printf(\"n\\n\");\n"}});
    const std::string own_max = "#include <algorithm>\n#include <cstdio>\n#include <string>\nnamespace own { inline int max(int a, int b) { std::puts(\"own max\"); return a > b ? a : b; } }\nusing own::max;\n"
                                "template <class T> void swap(T& a, T& b) { std::puts(\"own swap\"); T c = a; a = b; b = c; }\ntemplate <class T> int most(T a, T b) { swap(a, b); return int(max(a, b)); }\n"
                                "inline int longest(std::string a, std::string b) { swap(a, b); return int(a.size()); }\n";
    small("using namespace std in one file",
          {{"", "h.h", own_max},
           {"", "a.cpp", "#include \"h.h\"\nint a() { return most(1, 2) + longest(\"a\", \"bb\"); }\n"},
           {"", "b.cpp", "#include \"h.h\"\nusing namespace std;\nint a();\nint b() { return most(1L, 5L) + most(1.0, 2.0) + longest(\"a\", \"bbb\"); }\nint main() { printf(\"%d %d\\n\", a(), b()); }\n"}},
          {{"the first file", "a.cpp", "#include \"h.h\"\nint a() { return most(1, 3) + longest(\"a\", \"bb\"); }\n"},
           {"the first file again", "a.cpp", "#include \"h.h\"\nint a() { return most(1, 4) + most(1u, 2u); }\n"},
           {"the directive in the first file too", "a.cpp", "#include \"h.h\"\nusing namespace std;\nint a() { return most(1, 4) + most(1u, 2u); }\n"},
           {"a new number", "a.cpp", "#include \"h.h\"\nusing namespace std;\nint a() { return most(1, 7) + most(1u, 2u); }\n"},
           {"not in the second", "b.cpp", "#include \"h.h\"\nint a();\nint main() { std::printf(\"%d %d\\n\", a(), most(1L, 5L) + longest(\"a\", \"bbb\")); }\n"},
           {"only in the first now", "a.cpp", "#include \"h.h\"\nusing namespace std;\nint a() { return most(1, 8) + most(1u, 2u); }\n"},
           {"nowhere", "a.cpp", "#include \"h.h\"\nint a() { return most(1, 9) + most(1u, 2u); }\n"}});
    small("constructors",
          {{"", "a.c", c + "__attribute__((constructor)) static void f(void) { puts(\"a1\"); }\n"},
           {"", "b.c", c + "__attribute__((constructor)) static void f(void) { puts(\"b1\"); }\nint main(void) { puts(\"main\"); }\n"}},
          {{"the first file", "a.c", c + "__attribute__((constructor)) static void f(void) { puts(\"a2\"); }\n"},
           {"the first file again", "a.c", c + "__attribute__((constructor)) static void f(void) { puts(\"a3\"); }\n"},
           {"a destructor", "a.c", c + "__attribute__((destructor)) static void f(void) { puts(\"a4\"); }\n"},
           {"neither", "a.c", c + "void f(void) { puts(\"a5\"); }\n"},
           {"neither again", "a.c", c + "void f(void) { puts(\"a6\"); }\n"}});
    small("thread-local",
          {{"", "a.cpp", say + "thread_local Say a{\"a1\"};\nvoid fa() { std::puts(a.s); }\n"},
           {"", "b.cpp", say + "thread_local Say b{\"b1\"};\nvoid fa();\nint main() { std::puts(b.s); fa(); }\n"}},
          {{"the first file", "a.cpp", say + "thread_local Say a{\"a2\"};\nvoid fa() { std::puts(a.s); }\n"},
           {"the first file again", "a.cpp", say + "thread_local Say a{\"a3\"}, z{\"z3\"};\nvoid fa() { std::puts(z.s); }\n"}});
    small("weak",
          {{"", "w1.h", "__attribute__((weak)) int w(void) { return 1; }\n__attribute__((weak)) int v = 10;\n"},
           {"", "w2.h", "__attribute__((weak)) int w(void) { return 2; }\n__attribute__((weak)) int v = 20;\n"},
           {"", "a.c", c + "#include \"w1.h\"\nint a(void) { return w(); }\n"},
           {"", "b.c", c + "#include \"w2.h\"\nint a(void);\nint main(void) { printf(\"%d %d %d\\n\", a(), w(), v); }\n"}},
          {{"a use", "a.c", c + "#include \"w1.h\"\nint a(void) { return w() + 100; }\n"},
           {"another use", "a.c", c + "#include \"w1.h\"\nint a(void) { return w() + 200; }\n"},
           {"a weak one here", "a.c", c + "__attribute__((weak)) int w(void) { return 3; }\nint a(void) { return w(); }\n"},
           {"a strong one here", "a.c", c + "int w(void) { return 4; }\nint a(void) { return w(); }\n"},
           {"a strong one again", "a.c", c + "int w(void) { return 5; }\nint a(void) { return w(); }\n"}});
    small("inline",
          {{"", "i1.h", "inline int f() { return 1; }\nstruct S { int g(); };\ninline int S::g() { return 10; }\ninline int v = 100;\ntemplate <class T> T t(T x) { return x + 1; }\n"},
           {"", "i2.h", "inline int f() { return 2; }\nstruct S { int g(); };\ninline int S::g() { return 20; }\ninline int v = 200;\ntemplate <class T> T t(T x) { return x + 2; }\n"},
           {"", "a.cpp", "#include \"i1.h\"\nint a() { return f() + S().g() + v + t(1); }\n"},
           {"", "b.cpp", "#include <cstdio>\n#include \"i2.h\"\nint a();\nint main() { std::printf(\"%d %d %d %d %d\\n\", a(), f(), S().g(), v, t(1)); }\n"}},
          {{"the first file", "a.cpp", "#include \"i1.h\"\nint a() { return f() + S().g() + v + t(3); }\n"},
           {"the first file again", "a.cpp", "#include \"i1.h\"\nint a() { return f() + S().g() + v + t(5); }\n"},
           {"without the header", "a.cpp", "#include <vector>\nint a() { return int(std::vector<int>(3).size()); }\n"},
           {"without the header again", "a.cpp", "#include <vector>\nint a() { return int(std::vector<int>(4).size()); }\n"},
           {"an inline function in the file", "a.cpp", "#include <vector>\ninline int f() { return 7; }\nint a() { return f(); }\n"}});
    small("same names",
          {{"", "s.h", "struct S;\nstruct S* get(void);\nint use(struct S*);\n#define SIZE 3\n"},
           {"", "a.c", c + "#include \"s.h\"\nstruct S { int x; };\nstatic struct S one = {1};\nstatic int help(void) { return 1; }\nstruct S* get(void) { one.x += help() + SIZE; return &one; }\n"},
           {"", "b.c", c + "#include \"s.h\"\nstruct S { char pad[40]; double y; };\nstatic struct S one = {{0}, 2.5};\nstatic int help(void) { return 2; }\n"
                       "int use(struct S* s) { return s == &one ? -1 : help(); }\nint main(void) { printf(\"%d %g %d\\n\", use(get()), one.y, (int)sizeof(struct S)); }\n"}},
          {{"the first file", "a.c", c + "#include \"s.h\"\nstruct S { int x, z; };\nstatic struct S one = {1};\nstruct S* get(void) { one.x += SIZE + sizeof one; printf(\"%d\\n\", one.x); return &one; }\n"},
           {"without the class", "a.c", c + "#include \"s.h\"\nstruct S* get(void) { puts(\"none\"); return 0; }\n"},
           {"with a class again", "a.c", c + "#include \"s.h\"\nstruct S { long x[5]; };\nstatic struct S one;\nstruct S* get(void) { printf(\"%d\\n\", (int)sizeof one); return &one; }\n"},
           {"the same class as in the other file", "a.c", c + "#include \"s.h\"\nstruct S { char pad[40]; double y; };\nstatic struct S one;\nstruct S* get(void) { printf(\"%d\\n\", (int)sizeof one); return &one; }\n"},
           {"another name", "a.c", c + "#include \"s.h\"\n#undef SIZE\n#define SIZE 5\nstruct T { int q; };\nstruct S* get(void) { struct T t = {SIZE}; printf(\"%d\\n\", t.q); return 0; }\n"}});
    small("shared header",
          {{"", "x.h", "#include <cstdio>\n#include <string>\n#include <vector>\nstruct X { const char* s; X(const char* t) : s(t) { std::printf(\"x %s\\n\", t); } };\ninline X shared{\"shared\"};\nnamespace { int mine = 4; }\n"
                       "inline std::string join(const std::vector<std::string>& v) { std::string r; for (auto& s : v) r += s; return r; }\n"},
           {"", "a.cpp", "#include \"x.h\"\nint a() { return ++mine; }\n"},
           {"", "b.cpp", "#include \"x.h\"\nint a();\nint main() { std::printf(\"%d %d %s\\n\", a(), mine, join({\"p\", \"q\"}).c_str()); }\n"}},
          {{"the first file", "a.cpp", "#include \"x.h\"\nint a() { return mine += 2; }\n"},
           {"the first file again", "a.cpp", "#include \"x.h\"\nint a() { return mine += int(join({\"abc\", \"d\"}).size()); }\n"},
           {"the last file", "b.cpp", "#include \"x.h\"\nint a();\nint main() { std::printf(\"%d %d %s\\n\", a(), mine, join({\"r\", \"s\"}).c_str()); }\n"},
           {"the last file again", "b.cpp", "#include \"x.h\"\nint a();\nnamespace { struct L { int k = 5; }; }\nint main() { std::printf(\"%d %d %d\\n\", a(), mine, L().k); }\n"}});
    small("late header",
          {{"", "t.h", "1, 2, 3 * BY,\n"},
           {"", "l.h", "#ifndef L_H\n#define L_H\n#include <string.h>\nstatic int late(const char* s) { return (int)strlen(s) + BY; }\n#endif\n"},
           {"", "a.c", c + "#define BY 2\nint t[] = {\n#include \"t.h\"\n};\n#include \"l.h\"\nint a(void) { return late(\"abc\") + t[2]; }\n"},
           {"", "b.c", c + "#define BY 7\nextern int t[];\nint a(void);\n#include \"l.h\"\nint main(void) { printf(\"%d %d %d\\n\", a(), late(\"x\"), t[2]); }\n"}},
          {{"the first file", "a.c", c + "#define BY 3\nint t[] = {\n#include \"t.h\"\n};\n#include \"l.h\"\nint a(void) { return late(\"abc\") + t[2]; }\n"},
           {"the first file again", "a.c", c + "#define BY 4\n\n\nint t[] = {\n#include \"t.h\"\n9};\n#include \"l.h\"\nint a(void) { return late(\"abcd\") + t[2] + t[3]; }\n"},
           {"another order", "a.c", c + "#define BY 5\n#include \"l.h\"\nint t[] = {\n#include \"t.h\"\n};\nint a(void) { return late(\"abc\") + t[2]; }\n"},
           {"the last file", "b.c", c + "#define BY 8\nextern int t[];\nint a(void);\n#include \"l.h\"\nint main(void) { printf(\"%d %d %d\\n\", a(), late(\"xy\"), t[1]); }\n"},
           {"the last file again", "b.c", c + "#define BY 9\nextern int t[];\nint a(void);\nint z;\n#include \"l.h\"\nint main(void) { printf(\"%d %d %d\\n\", a(), late(\"xyz\"), t[0] + z); }\n"}});
    small("late header of C++",
          {{"", "l.h", "#pragma once\n#include <vector>\ninline int late(std::vector<int> v) { return int(v.size()) + BY; }\n"},
           {"", "a.cpp", "#include <cstdio>\n#define BY 2\n#include \"l.h\"\nint a() { return late({1, 2}); }\n"},
           {"", "b.cpp", "#include <cstdio>\nint a();\nint b() { return 3; }\n#define BY 2\n#include \"l.h\"\nint main() { std::printf(\"%d %d %d\\n\", a(), b(), late({1})); }\n"}},
          {{"the first file", "a.cpp", "#include <cstdio>\nint z;\n#define BY 2\n#include \"l.h\"\nint a() { return late({1, 2, 3}); }\n"},
           {"the first file again", "a.cpp", "#include <cstdio>\nint z = 4;\n#define BY 2\n#include \"l.h\"\nint a() { return late({1, 2, 3, 4}) + z; }\n"},
           {"the last file", "b.cpp", "#include <cstdio>\nint a();\nint b() { return 4; }\n#define BY 2\n#include \"l.h\"\nint main() { std::printf(\"%d %d %d\\n\", a(), b(), late({1})); }\n"},
           {"the last file again", "b.cpp", "#include <cstdio>\nint a();\nint b() { return 5; }\n#define BY 2\n#include \"l.h\"\nint main() { std::printf(\"%d %d %d\\n\", a(), b(), late({1, 1})); }\n"}});
    small("messages",
          {{"", "a.c", c + "int two(void) { return 2; }\nint a(void) { return two(); }\n"},
           {"", "b.c", c + "int a(void);\nint main(void) { printf(\"%d\\n\", a()); }\n"}},
          {{"a change", "a.c", c + "int two(void) { return 3; }\nint a(void) { return two(); }\n"},
           {"a function that is nowhere", "a.c", c + "int two(void);\nint a(void) { return two(); }\n"},
           {"mended", "a.c", c + "int two(void) { return 4; }\nint a(void) { return two(); }\n"},
           {"the function is gone", "a.c", c + "int two(void) { return 5; }\n"},
           {"mended again", "a.c", c + "int two(void) { return 6; }\nint a(void) { return two(); }\n"},
           {"two of one name", "a.c", c + "int a(void) { return 7; }\nint main(void) { return 0; }\n"},
           {"mended once more", "a.c", c + "int a(void) { return 8; }\n"},
           {"another type", "a.c", c + "double a(double x) { return x; }\n"}});
    small("c inline",
          {{"", "h.h", "inline int twice(int x) { return x + x; }\nstatic inline int more(int x) { return x + 1; }\nint shared;\nextern int size[];\n"},
           {"", "a.c", c + "#include \"h.h\"\nextern int twice(int);\nint size[3] = {1, 2, 3};\nint a(void) { return twice(4) + more(shared); }\n"},
           {"", "b.c", c + "#undef NDEBUG\nint a(void);\ninline int twice(int x) { return x + x; }\nint main(void) { printf(\"%d %d\\n\", a(), twice(5)); }\n"}},
          {{"the first file", "a.c", c + "#include \"h.h\"\nextern int twice(int);\nint size[4] = {1, 2, 3, 4};\nint a(void) { return twice(4) + more(shared) + size[3]; }\n"},
           {"the first file again", "a.c", c + "#include \"h.h\"\nextern int twice(int);\nint size[5] = {1, 2, 3, 4, 9};\nint a(void) { return twice(7) + more(shared) + size[4]; }\n"},
           {"the last file", "b.c", c + "int a(void);\ninline int twice(int x) { return x + x; }\nint main(void) { printf(\"%d %d\\n\", a(), twice(6)); }\n"},
           {"the last file again", "b.c", c + "int a(void);\ninline int twice(int x) { return x + x; }\nint main(void) { printf(\"%d %d\\n\", a(), twice(7)); }\n"}});
    const size_t made_up = jobs.size();
    for (const Program& p : all)
        for (const char* o : {"-O0", "-O3"}) {
            Job j{p.name, {o}, {}, {}, &p, fs::absolute(programs / p.name)};
            append(j.options, p.flags);
            for (const std::string& f : sources(programs / p.name)) j.files.push_back(fs::path(f).filename().string());
            if (j.files.size() < 2) continue;
            for (size_t k = 0; k < j.files.size(); k += j.files.size() > 20 ? 5 : j.files.size() > 8 ? 3 : 1)
                for (int n : {1, 2, 3})
                    j.edits.push_back({"version " + std::to_string(n), j.files[k], contents(j.from / j.files[k]) + "\nint added" + std::to_string(k) + "(int a) { return a * " + std::to_string(n) + "; }\n"});
            jobs.push_back(std::move(j));
        }
    constexpr std::string_view note = "ftlc: kept headers: ";
    std::atomic<size_t> next = 0;
    int wrong = 0, total = 0, used = 0, small_total = 0, small_used = 0;
    std::map<std::string, std::pair<int, int>> by_name;
    std::mutex mu;
    auto worker = [&] {
        for (size_t k; (k = next++) < jobs.size();) {
            const Job& j = jobs[k];
            const fs::path dir = fs::absolute(work / mode / std::to_string(k));
            fs::remove_all(dir), fs::create_directories(dir);
            for (const auto& e : fs::directory_iterator(j.from))
                if (e.is_regular_file()) fs::copy_file(e.path(), dir / e.path().filename());
            // A short name, because a socket cannot have a long one.
            const std::string cache = "FTLC_CACHE_DIR=" + (work / mode / std::to_string(k) / "c").string(), errors = (dir / "said").string();
            auto object = [&](const std::string& f) { return (dir / f).string() + ".o"; };
            auto compile = [&](const std::string& f) {
                if (sources_only) return true;
                Args a{ftlc, "-w", "-c", (dir / f).string(), "-o", object(f), "-I", dir.string()};
                append(a, j.options);
                return run(a, "", "", errors, "FTLC_KEEP_HEADERS=0").ok();
            };
            bool built = true;
            for (const std::string& f : j.files) built &= compile(f);
            std::string last;
            int in_row = 0;
            for (const Edit& e : j.edits) {
                std::ofstream(dir / e.file) << e.text;
                built &= compile(e.file);
                in_row = e.file == last ? in_row + 1 : 0, last = e.file;
                std::string said[2], printed[2];
                Result r[2];
                for (int with : {1, 0}) {
                    std::string out = (dir / "program").string();
                    fs::remove(out);
                    Args a{"/usr/bin/env", cache, with ? "FTLC_KEEP_HEADERS=trace" : "FTLC_KEEP_HEADERS=0", "FTLC_NOCACHE=1", ftlc};
                    for (const std::string& f : j.files) a.push_back(sources_only ? (dir / f).string() : object(f));
                    append(a, {"-o", out});
                    if (sources_only) append(a, j.options), append(a, {j.real ? "-w" : "-Wall", "-I", dir.string()});
                    r[with] = run(a, "", "", errors);
                    said[with] = contents(errors);
                    if (!r[with].ok() || (j.real && in_row != 2)) continue;
                    if (j.real) printed[with] = works(j.name, {out}, dir) ? "works" : "does not work";
                    else printed[with] = std::to_string(run({out}, "", (dir / "printed").string()).status) + contents(dir / "printed");
                }
                bool by_helper = false;
                if (size_t at = said[1].find(note); at != std::string::npos) {
                    by_helper = said[1].compare(at + note.size(), 4, "used") == 0;
                    said[1].erase(at, said[1].find('\n', at) + 1 - at);
                }
                const bool good = built && r[0].status == r[1].status && said[0] == said[1] && printed[0] == printed[1]
                               && (!j.real || in_row != 2 || printed[1] == "works");
                {
                    std::lock_guard lock(mu);
                    wrong += !good;
                    if (j.real) total += in_row > 0, used += in_row > 0 && by_helper;
                    else small_total += in_row > 0, small_used += in_row > 0 && by_helper;
                    by_name[j.name].first += in_row > 0 && by_helper, by_name[j.name].second += in_row > 0;
                    if (!good)
                        std::println("FAIL {} {} with {} in {}{}: status {} and {}\n--- without\n{}\n--- with\n{}", j.name, j.options[0], e.what, e.file,
                                     by_helper ? " by the helper" : "", r[0].status, r[1].status, (said[0] + printed[0]).substr(0, 600), (said[1] + printed[1]).substr(0, 600));
                }
                if (!by_helper) std::this_thread::sleep_for(std::chrono::milliseconds(700));
            }
            fs::remove_all(dir / "c");
        }
    };
    {
        std::vector<std::jthread> pool;
        for (unsigned t = std::max(2u, std::thread::hardware_concurrency() / 2); t--;) pool.emplace_back(worker);
    }
    for (const auto& [name, n] : by_name) std::print("{} {}/{}, ", name, n.first, n.second);
    std::println("by a helper");
    std::println("{} builds of real programs, {} by a helper; {} of made-up ones ({}), {} by a helper; {} wrong", total, used, small_total, made_up, small_used, wrong);
    // Most of the made-up ones are what a helper has to leave to an ordinary link.
    return wrong || used * 10 < total * 8 || small_used * 5 < small_total;
}

// All of Lua in one file, like sqlite3.c: with its headers in the middle and nothing but an #ifndef in front. The program
// also prints what four small functions return, which the test changes: at the start of the file, in its middle, at its end and
// in a file that it includes.
static std::string all_of_lua(const std::map<std::string, std::string>& own) {
    const fs::path from = programs / "lua";
    std::set<std::string> seen;
    auto take = [&](auto& self, const std::string& name) -> std::string {
        std::istringstream in(contents(from / name));
        std::string text;
        for (std::string line; std::getline(in, line);) {
            if (!line.starts_with("#include \"")) text += line + "\n";
            else if (std::string other = line.substr(10, line.find('"', 10) - 10); seen.insert(other).second) text += self(self, other);
        }
        return text;
    };
    std::string text = "/* All of Lua in one file. */\n#ifndef ONE_C\n#define ONE_C\n";
    for (const char* f : {"lzio", "START", "lctype", "lopcodes", "lmem", "lundump", "ldump", "lstate", "lgc", "llex", "lcode", "lparser", "ldebug", "MIDDLE", "INSIDE",
                          "lfunc", "lobject", "ltm", "lstring", "ltable", "ldo", "lvm", "lapi", "lauxlib", "lbaselib", "lcorolib", "ldblib", "liolib",
                          "lmathlib", "loadlib", "loslib", "lstrlib", "ltablib", "lutf8lib", "linit", "END"})
        if (auto it = own.find(f); it == own.end()) text += take(take, f + std::string(".c"));
        else text += f == std::string("INSIDE") ? "#include \"inside.h\"\n" : it->second;
    return text + "#endif\n";
}

// One program compiled with a helper and without one: the same messages and status, and programs that print the same, or
// object files that say the same.
struct Compared {
    bool good = false, by_helper = false, told = false;
};
static Compared with_and_without(const std::string& ftlc, const fs::path& dir, const std::string& name, const Args& options, const Args& files, const Args& input, int first) {
    constexpr std::string_view note = "ftlc: kept headers: ";
    const std::string out = (dir / "program").string();
    // A short path: the helper has a socket there.
    const std::string cache = "FTLC_CACHE_DIR=" + fs::relative(dir / "c").string();
    const bool object = files.back().empty();
    std::string said[2], printed[2];
    Result r[2];
    // Every second change is asked for at once, the others when the helper had time to begin.
    for (int with : {first, 1 - first}) {
        fs::remove(out);
        Args a{"/usr/bin/env", cache, with ? "FTLC_KEEP_HEADERS=trace" : "FTLC_KEEP_HEADERS=0", "FTLC_NOCACHE=1", ftlc};
        append(a, options), append(a, {"-I", fs::absolute(programs / "lua").string(), "-I", dir.string(), "-o", out});
        for (const std::string& f : files)
            if (!f.empty()) a.push_back((dir / f).string());
        r[with] = run(a, "", "", (dir / "said").string());
        said[with] = contents(dir / "said");
        if (!r[with].ok()) continue;
        Args go{out};
        append(go, input);
        if (object) printed[with] = facts(contents(out));
        else printed[with] = std::to_string(run(go, "", (dir / "printed").string()).status) + contents(dir / "printed");
    }
    Compared c;
    if (size_t at = said[1].find(note); at != std::string::npos) {
        const std::string how = said[1].substr(at + note.size(), said[1].find('\n', at) - at - note.size());
        // Not when a helper only started an ordinary compile.
        c.by_helper = how.starts_with("used") && !how.ends_with("in an ordinary compile"), c.told = how.starts_with("not used");
        said[1].erase(at, note.size() + how.size() + 1);
    }
    c.good = r[0].status == r[1].status && said[0] == said[1] && printed[0] == printed[1];
    if (std::getenv("SHOW")) std::println("{}: {}", name, c.by_helper ? "by the helper" : c.told ? "not used, there are messages" : "none");
    if (!c.good)
        std::println("FAIL {}{}: status {} and {}\n--- without\n{}\n--- with\n{}\n{}", name, c.by_helper ? " by the helper" : "", r[0].status,
                     r[1].status, (said[0] + printed[0]).substr(0, 600), (said[1] + printed[1]).substr(0, 600), object ? extra(printed[1], printed[0]).substr(0, 600) : "");
    return c;
}

// Changes one large file again and again, and compiles it with a helper and without one: the same messages and status, and
// programs that print the same, or object files that say the same.
static int large(const std::string& ftlc) {
    struct Edit {
        std::string what, place, text;
    };
    auto returns = [](const std::string& name, const std::string& value) { return "int " + name + "(void) { return " + value + "; }\n"; };
    const std::vector<Edit> edits = {
        {"a number at the start", "START", returns("at_start", "2")},
        {"another number at the start", "START", returns("at_start", "3")},
        {"a number in the middle", "MIDDLE", returns("in_the_middle", "4")},
        {"a number at the end", "END", returns("at_the_end", "5")},
        {"a number in the included file", "INSIDE", returns("inside", "6")},
        {"another number in the included file", "INSIDE", returns("inside", "7")},
        {"a line number in the middle", "MIDDLE", returns("in_the_middle", "__LINE__")},
        {"more lines at the start", "START", "\n\n\n" + returns("at_start", "8") + "\n"},
        {"fewer lines", "START", returns("at_start", "9")},
        {"another function in the middle", "MIDDLE", "static int added(int n) { return n * n; }\n" + returns("in_the_middle", "added(10)")},
        {"that function with a variable", "MIDDLE", "static int added(int n) { static int all = 5; all += n; return all; }\n" + returns("in_the_middle", "added(10) + added(1)")},
        {"without the function", "MIDDLE", returns("in_the_middle", "11")},
        {"a macro of the start used at the end", "END", returns("at_the_end", "NOT_YET + 1")},
        {"that macro", "START", "#define NOT_YET 12\n" + returns("at_start", "NOT_YET")},
        {"another value of it", "START", "#define NOT_YET 13\n" + returns("at_start", "NOT_YET")},
        {"a type at the start", "START", "#define NOT_YET 14\nstruct Pair { char a; int b; };\n" + returns("at_start", "(int)sizeof(struct Pair)")},
        {"a larger type", "START", "#define NOT_YET 14\nstruct Pair { char a; int b[4]; };\n" + returns("at_start", "(int)sizeof(struct Pair)")},
        {"a mistake in the middle", "MIDDLE", returns("in_the_middle", "no_such_name")},
        {"a missing brace in the middle", "MIDDLE", "int in_the_middle(void) { return 15;\n"},
        {"mended", "MIDDLE", returns("in_the_middle", "15")},
        {"a warning at the end", "END", returns("at_the_end", "1 << 40")},
        {"no warning", "END", returns("at_the_end", "(int)sizeof \"some \\\"words\\\"\"")},
    };
    struct Job {
        std::string name;
        Args options;
        bool object;
    };
    const std::vector<Job> jobs = {{"-O0", {"-O0"}, false}, {"-O3", {"-O3", "-D_FORTIFY_SOURCE=2"}, false}, {"-c -O0", {"-O0", "-c"}, true}, {"-O0 -Wall", {"-O0", "-Wall"}, false}};
    std::atomic<size_t> next = 0;
    int wrong = 0, total = 0, used = 0, errors = 0;
    std::mutex mu;
    auto worker = [&] {
        for (size_t k; (k = next++) < jobs.size();) {
            const Job& j = jobs[k];
            const fs::path dir = fs::absolute(work / "large" / std::to_string(k));
            fs::remove_all(dir), fs::create_directories(dir);
            std::map<std::string, std::string> own = {{"START", returns("at_start", "1")}, {"MIDDLE", returns("in_the_middle", "1")}, {"INSIDE", returns("inside", "1")}, {"END", returns("at_the_end", "1")}};
            std::ofstream(dir / "main.c") << "#define main lua_main\n#include \"lua.c\"\n#undef main\nint at_start(void); int in_the_middle(void); int inside(void); int at_the_end(void);\n"
                                             "int main(int n, char** v) { printf(\"%d %d %d %d\\n\", at_start(), in_the_middle(), inside(), at_the_end()); return lua_main(n, v); }\n";
            for (size_t n = 0; n <= edits.size(); ++n) {
                if (n) own[edits[n - 1].place] = edits[n - 1].text;
                std::ofstream(dir / "inside.h") << own["INSIDE"];
                std::ofstream(dir / "one.c") << all_of_lua(own);
                const Compared c = with_and_without(ftlc, dir, j.name + " with " + (n ? edits[n - 1].what : "nothing"), j.options, {"one.c", j.object ? "" : "main.c"}, {(programs / "lua/test.lua").string()}, n % 2);
                {
                    std::lock_guard lock(mu);
                    wrong += !c.good, total += n > 0, used += n > 0 && c.by_helper, errors += n > 0 && c.told;
                }
                const bool by_helper = c.by_helper;
                if (!by_helper) std::this_thread::sleep_for(std::chrono::milliseconds(1200));
            }
            fs::remove_all(dir / "c");
        }
    };
    {
        std::vector<std::jthread> pool;
        for (int t = 0; t < 2; ++t) pool.emplace_back(worker);
    }
    std::println("{} changes to one large file, {} compiled by a helper, and {} more with messages; {} wrong", total, used, errors, wrong);
    // An ftlc that does not watch files compiles new functions, macros and types in the ordinary way.
    return wrong || used * 3 < total;
}

// Changes the body of one function near the start of a large file. The new body often says something that has a meaning only
// further down, where a helper may be when it reads the body again. All of them by the helper would be wrong: some need a full compile.
// [[this=>that]] is this first and then that.
static int bodies(const std::string& ftlc) {
    struct Case {
        std::string name, before, first, then, after;
    };
    const std::vector<Case> cases = {
        {"a number", "", "return a + 1;", "return a + 2;", ""},
        {"more lines", "", "return a;", "\n\n\nreturn a + 2;", "int line(void) { return __LINE__; }"},
        {"fewer lines", "", "\n\n\nreturn a;", "return a + 2;", "int line(void) { return __LINE__; }"},
        {"its own line", "", "return a;", "\nreturn __LINE__;", ""},
        {"its own name", "", "return a;", "return (int)sizeof __func__;", ""},
        {"a string", "", "return \"one\"[a % 3];", "return \"two\"[a % 3];", "const char* s(void) { return \"one\"; }"},
        {"a macro defined later", "", "return a;", "return LATER;", "#define LATER 5\nint later(void) { return LATER; }"},
        {"a macro in a macro defined later", "#define OUTER INNER\n", "return a;", "return OUTER;", "#define INNER 6"},
        {"a macro undefined later", "#define GONE 7\n", "return a;", "return GONE;", "#undef GONE"},
        {"a macro with another value later", "#define VALUE 7\n", "return a;", "return VALUE;", "#undef VALUE\n#define VALUE 8"},
        {"a condition on a later macro", "", "return a;", "#ifdef LATER\nreturn 1;\n#else\nreturn 2;\n#endif\n", "#define LATER 5"},
        {"a macro of the function", "", "#define OWN 5\nreturn a + OWN;", "#define OWN 6\nreturn a + OWN;", "int own(void) { return OWN; }"},
        {"a macro only of the function", "", "#ifndef OWN\n#define OWN 5\n#endif\nreturn a + OWN;", "a += 2;\n#ifndef OWN\n#define OWN 5\n#endif\nreturn a + OWN;", "int own(void) { return OWN; }"},
        {"a pasted name defined later", "#define PASTE(a, b) a##b\n", "return a;", "return PASTE(LA, TER);", "#define LATER 5"},
        {"a macro of a header with __COUNTER__, only in functions", "#include \"next.h\"\n", "return a;", "return NEXT;", "int count(void) { return NEXT; } __attribute__((constructor)) static void say(void) { printf(\"%d\\n\", count()); }"},
        {"__COUNTER__", "", "return a;", "return __COUNTER__;", "int count(void) { return __COUNTER__; }"},
        {"a macro of a header with __COUNTER__", "#include \"next.h\"\nint zero(void) { return NEXT; }\n", "return a;", "return NEXT;", "int count(void) { return NEXT; }"},
        {"_Pragma", "", "return a;", "_Pragma(\"pack(1)\") struct { char c; int n; } s; return sizeof s;", "struct Packed { char c; int n; }; int packed(void) { return sizeof(struct Packed); }"},
        {"a pragma", "", "return a;", "\n#pragma pack(1)\nstruct { char c; int n; } s; return sizeof s;", "struct Packed { char c; int n; }; int packed(void) { return sizeof(struct Packed); }"},
        {"a header that packs all after it", "", "return a;", "struct { char c; int n; } s; return sizeof s;", "#include \"pack.h\"\nstruct Packed { char c; int n; }; int packed(void) { return sizeof(struct Packed); }"},
        {"a function declared later", "", "return a;", "return later(a);", "int later(int a) { return a * 2; }"},
        {"a function with another type later", "int later();\n", "return a;", "return later(3);", "int later(long a) { return (int)a; }"},
        {"a variable declared later", "", "return a;", "return later;", "int later = 4;"},
        {"a variable defined later", "extern int later;\n", "return a;", "return later + 1;", "int later = 4;"},
        {"a constant defined later", "extern const int later;\n", "return a;", "int v[later]; return __builtin_constant_p(later) * 100 + (int)sizeof v;", "const int later = 4;"},
        {"a case of a constant defined later", "static const int later;\n", "return a;", "switch (a) { case later: return 1; } return 0;", "static const int later = 3;"},
        {"an array with a length later", "extern int later[];\n", "return a;", "return (int)sizeof later;", "int later[7];"},
        {"the size of an object known later", "extern char later[];\n", "return a;", "return (int)__builtin_object_size(later, 0);", "char later[8];"},
        {"an alignment given later", "extern int later;\n", "return a;", "return (int)_Alignof(later);", "_Alignas(64) int later;"},
        {"an attribute with an alignment later", "extern char later[4];\n", "return a;", "return (int)__alignof__(later);", "extern char later[4] __attribute__((aligned(64))); char later[4];"},
        {"another name for the linker later", "int later(void);\n", "return a;", "return later ? 1 : 0;", "int later(void) __asm__(\"_other\"); int later(void) { return 1; }"},
        {"a table filled later", "extern int later[4];\n", "return a;", "return later[a & 1];", "int later[4] = {5, 6};"},
        {"a weak function later", "int later(void);\n", "return a;", "return later ? 1 : 0;", "int later(void) __attribute__((weak));"},
        {"a function that does not return, later", "void later(void);\n", "return a;", "if (a) return 1; later();", "__attribute__((noreturn)) void later(void); void later(void) { __builtin_trap(); }"},
        {"a function deprecated later", "int later(void);\n", "return a;", "return later();", "__attribute__((deprecated)) int later(void); int later(void) { return 1; }"},
        {"a result to use, later", "int later(void);\n", "return a;", "later(); return 2;", "__attribute__((warn_unused_result)) int later(void); int later(void) { return 1; }"},
        {"an enumerator declared later", "", "return a;", "return LATER;", "enum { LATER = 3 };"},
        {"an enum completed later", "enum Later;\n", "return a;", "return (int)sizeof(enum Later);", "enum Later { BIG = 0x100000000 };"},
        {"a type declared later", "", "return a;", "return (int)sizeof(Later);", "typedef long Later;"},
        {"a variable with the name of a later type", "", "return a;", "int Later = 2; return a * Later;", "typedef long Later;"},
        {"a struct completed later", "struct Later;\n", "return a;", "struct Later* p = 0; return (int)sizeof *p;", "struct Later { int a, b; };"},
        {"a member of a struct completed later", "struct Later; extern struct Later* later;\n", "return a;", "return later->b;", "struct Later { int a, b; } it = {1, 2}; struct Later* later = &it;"},
        {"a pointer to a struct completed later", "struct Later; extern struct Later* later;\n", "return a;", "struct Later* p = later; return p != 0;", "struct Later { int a, b; } it = {1, 2}; struct Later* later = &it;"},
        {"its own struct with a later name", "", "return a;", "struct Later { char c[3]; }; return (int)sizeof(struct Later);", "struct Later { int a, b; }; int size(void) { return (int)sizeof(struct Later); }"},
        {"a struct without a type, later", "", "return a;", "struct Later* p = 0; return _Generic(p, struct Later*: 1, default: 2);", "struct Later { int a; };"},
        {"a static variable", "", "static int n; return ++n;", "static int n = 5, m = 6; n += m; return ++n;", "int other(void) { static int n = 1; return ++n; }"},
        {"no static variable", "", "static int n; return ++n;", "return a;", "int other(void) { static int n = 1; return ++n; }"},
        {"static variables that point to others", "", "static int n; return ++n;", "static int n = 3; static int* p = &n; return ++*p;", ""},
        {"a static compound literal", "", "return a;", "static int* p = (int[]){1, 2, 3}; return p[a % 3]++;", ""},
        {"a static variable that nothing uses now", "static int only;\n", "return only;", "return a;", ""},
        {"a static function that nothing uses now", "static int only(int a) { return a; }\n", "return only(a);", "return a;", ""},
        {"a constructor", "__attribute__((constructor)) ", "static int n; return n += a > 3 ? 0 : 1;", "static int n; return n += a > 3 ? 0 : 2;", ""},
        {"a constructor by the line before", "__attribute__((constructor))\n", "static int n; return n += a > 3 ? 0 : 1;", "static int n; return n += a > 3 ? 0 : 2;", ""},
        {"attributes by the line before", "__attribute__((noinline, aligned(64)))\n", "return a;", "return ((long)f & 63) == 0;", ""},
        {"a section for the function", "__attribute__((section(\"__TEXT,__own\")))\n", "return a;", "return a + 1;", ""},
        {"a line number outside of functions", "", "return a;", "\nreturn a + 1;", "int place = __LINE__; int at(void) { return place; }"},
        {"a comment that takes a function too", "/* [[*/=>]]\nint gone(int a) { return a; }\n/* one */\n", "return a;", "return a;", "int gone(int a); __attribute__((constructor)) static void use(void) { if (gone(1) > 5) puts(\"no\"); }"},
        {"a comment and the function after it", "/* [[some=>other]] words */\nint near(int a) { return a; }\n", "return a + near(1);", "return a + near(2);", ""},
        {"a line comment in front of a function", "[[=>//]]int gone(int a) { return a; }\n", "return a;", "return a;", "int gone(int a); __attribute__((constructor)) static void use(void) { if (gone(1) > 5) puts(\"no\"); }"},
        {"a line comment that goes on", "int y;\n// c[[=> \\ ]]\nint y = 4;\n", "return y;", "return y;", ""},
        {"an empty line after one that goes on", "int y;\n#define Z 1 \\\n[[\n=>]]int y = 4;\n", "return y;", "return y;", ""},
        {"a comment around a macro of the function", "", "\n[[=>/*]]\n#define OWN 5\n[[=>*/]]\nreturn a;", "\n[[=>/*]]\n#define OWN 5\n[[=>*/]]\nreturn a;", "#ifdef OWN\n#define f(x) 99\n#endif"},
        {"a comment around #undef", "#define GONE 7\n", "\n[[=>/*]]\n#undef GONE\n[[=>*/]]\nreturn a;", "\n[[=>/*]]\n#undef GONE\n[[=>*/]]\nreturn a;", "#ifdef GONE\n#define f(x) 99\n#endif"},
        {"a macro that goes on after a comment", "", "\n#define OWN 5 /* five,\n not six */ * 2\nreturn a;", "\n#define OWN 5 /* five,\n not six */ * 3\nreturn a;", "#define f(x) OWN"},
        {"a prototype that only the old body had", "", "int abs(int); return abs(-a);", "return abs(-a);", ""},
        {"a prototype in another body", "", "return a;", "return abs(-a);", "int other(int a) { int abs(int); return abs(a); }"},
        {"a function of another file", "", "return a;", "return in_two(a);", "int other(int a) { return a; }"},
        {"a function of another file, declared later", "", "return a;", "return in_two(a);", "int in_two(int a);"},
        {"an enum completed later, in a struct", "enum Later; struct Has { enum Later* p; }; extern struct Has has;\n", "return a;", "return (int)sizeof *has.p;", "enum Later { BIG = 0x100000000 }; struct Has has;"},
        {"a macro of the function after a form feed", "", "return a;", "\n\f#define OWN 5\nreturn a;", "#ifdef OWN\n#define f(x) 99\n#endif"},
        {"a string after a digit separator", "int n = 1'000; const char s[] = \"it's /* [[x=>y]] */\";\n", "return s[8];", "return s[8];", ""},
        {"a line comment after the function", "", "return a;", "return a; }\n// \\\nint gone(int a) { return a;", "int gone(int a);"},
        {"a column after the function", "", "return a; } int column(void) { return __builtin_COLUMN();", "return a + 1; } int column(void) { return __builtin_COLUMN();", ""},
        {"a warning", "", "return a;", "int x; return x;", ""},
        {"a warning about a format", "", "return a;", "return printf(\"%d\\n\", 1L);", ""},
        {"a warning about an index", "", "return a;", "int v[3] = {0}; for (int i = 0; i <= 3; i++) a += v[i]; return a;", ""},
        {"a warning that an attribute had taken away", "", "int x __attribute__((unused)); return a;", "int x; return a;", ""},
        {"a warning that a comment had taken away", "", "switch (a) { case 1: a++; /* fall through */ default: a++; } return a;", "switch (a) { case 1: a++; default: a++; } return a;", ""},
        {"noreturn in the old body", "", "void other(int) __attribute__((noreturn)); if (a > 100) other(1); return a;", "return a;", "int calls(int a) { void other(int); other(a); return a + 1; }\nvoid other(int a) { printf(\"%d\\n\", a); }\n__attribute__((constructor)) static void use(void) { calls(1); }"},
        {"weak in the old body", "", "int none(void) __attribute__((weak)); return none ? a : 1;", "return a;", "int has(void) { int none(void); return none ? 1 : 0; }"},
        {"extern in the old body", "int later;\n", "extern int later __attribute__((aligned(64))); return a;", "return a;", "int aligned(void) { return __alignof__(later); }"},
        {"extern in another body", "", "return a;", "return later;", "int other(void) { extern int later; return later; }\nint later = 4;"},
        {"a header that packs, and another one that ends it", "#include \"pack.h\"\n", "return a;", "struct { char c; int n; } s; return sizeof s;", "#include \"unpack.h\""},
        {"a macro that a header pushes, and another one pops", "#include \"push.h\"\n", "return a;", "return PUSHED;", "#include \"pop.h\""},
        {"__has_include", "", "return a;", "\n#if __has_include(\"next.h\")\nreturn 1;\n#endif\nreturn 2;", ""},
        {"addresses of labels", "", "static void* t[] = {&&x, &&y}; goto *t[a & 1]; x: return 1; y: return 2;", "static void* t[] = {&&y, &&x}; goto *t[a & 1]; x: return 1; y: return 2;", ""},
        {"extern in the body", "", "extern int later; return later;", "extern int later; return later + 1;", "int later = 4;"},
        {"extern in the new body", "", "return a;", "extern int later; return later + 1;", "int later = 4;"},
        {"a header in the body", "", "return a;", "\n#include <limits.h>\nreturn INT_MAX;", ""},
        {"a library function without its header", "", "return a;", "return (int)strlen(\"four\");", "#include <string.h>\nint length(void) { return (int)strlen(\"four\"); }"},
        {"a mistake", "", "return a;", "return no_such_name;", ""},
        {"another type for the result", "", "return a;", "return \"text\";", ""},
        {"a warning", "", "return a;", "return 1 << 40;", ""},
        {"a comment that does not end", "", "return a;", "return a; /*", "int later(void) { return 1; } /* here */"},
        {"a condition that does not end", "", "return a;", "return a;\n#if 1\n", ""},
        {"a string that does not end", "", "return a;", "return \"a;", ""},
        {"a brace too many", "", "return a;", "return a; }", ""},
        {"a brace too few", "", "return a;", "if (a) { return a;", ""},
        {"two functions", "", "return a;", "return a; } int more(int a) { return a + 1;", ""},
        {"a line that goes on", "", "return a;", "return a\\\n + 1;", ""},
        {"assembly", "", "return a;", "__asm__(\"\"); return a + 1;", ""},
    };
    std::string filler;
    for (int k = 0; filler.size() < 150000; ++k) filler += std::format("int filler_{}(int a) {{\n    return a > 0 ? a * {} + filler_{}(a - 1) : 0;\n}}\n", k, k, k ? k - 1 : 0);
    const std::vector<Args> options = {{"-O2"}, {"-O0", "-Wall", "-Wextra"}};
    std::atomic<size_t> next = 0;
    int wrong = 0, total = 0, used = 0, errors = 0;
    std::mutex mu;
    auto worker = [&] {
        for (size_t k; (k = next++) < cases.size() * options.size() * 2;) {
            const Case& c = cases[k / options.size() % cases.size()];
            const bool swapped = k >= cases.size() * options.size();  // what the old body leaves behind counts as much as what the new one needs
            const Args& o = options[k % options.size()];
            const fs::path dir = fs::absolute(work / "bodies" / std::to_string(k));
            fs::remove_all(dir), fs::create_directories(dir);
            std::ofstream(dir / "pack.h") << "#pragma pack(1)\n";
            std::ofstream(dir / "unpack.h") << "#pragma pack()\n";
            std::ofstream(dir / "push.h") << "#define PUSHED 1\n#pragma push_macro(\"PUSHED\")\n#undef PUSHED\n#define PUSHED 2\n";
            std::ofstream(dir / "pop.h") << "#pragma pop_macro(\"PUSHED\")\n";
            std::ofstream(dir / "two.c") << "int in_two(int a) { return a + 6; }\n";
            std::ofstream(dir / "next.h") << "#define NEXT __COUNTER__\n";
            for (int n = 0; n <= 2; ++n) {
                const bool then = (n == 1) != swapped;
                std::string text = "#include <stdio.h>\n" + c.before + "int f(int a) {\n    " + (then ? c.then : c.first) + "\n}\n" + filler + c.after
                    + "\nint main(void) {\n    printf(\"%d %d %d\\n\", f(3), f(2), __LINE__);\n}\n";
                for (size_t at; (at = text.find("[[")) != std::string::npos;) {
                    const size_t arrow = text.find("=>", at), end = text.find("]]", at);
                    text.replace(at, end + 2 - at, then ? text.substr(arrow + 2, end - arrow - 2) : text.substr(at + 2, arrow - at - 2));
                }
                std::ofstream(dir / "one.c") << text;
                const Compared r = with_and_without(ftlc, dir, c.name + ", " + o.back() + (swapped ? ", swapped" : "") + (n == 2 ? ", and back" : ""), o, k % 2 ? Args{"one.c", "two.c"} : Args{"one.c"}, {}, int(k / 2 % 2));
                {
                    std::lock_guard lock(mu);
                    wrong += !r.good, total += n > 0, used += n > 0 && r.by_helper, errors += n > 0 && r.told;
                }
                if (!r.by_helper && n < 2) std::this_thread::sleep_for(std::chrono::milliseconds(1000));
            }
            fs::remove_all(dir);
        }
    };
    {
        std::vector<std::jthread> pool;
        for (int t = 0; t < 4; ++t) pool.emplace_back(worker);
    }
    std::println("{} changed bodies in a large file, {} compiled by a helper, and {} more with messages; {} wrong", total, used, errors, wrong);
    return wrong || used * 3 < total;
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
                // Some write to the file that the first argument names. Each job has its own, because several run at once.
                append(a, j.flags), append(a, {j.name, (dir / "one").string(), "two words"});
                status[file] = run(a, "tests/small.cpp", (dir / "out").string(), (dir / "err").string()).status;
                std::string errors = contents(dir / "err");
                for (std::string_view note : {"ftlc: run: from memory\n", "ftlc: run: from its file\n"})
                    if (size_t at = errors.find(note); at != std::string::npos)
                        errors.erase(at, note.size()), from_memory = note.find("memory") != note.npos;
                const std::string out = contents(dir / "out");
                said[file] = steady((j.name.ends_with("print_threads.cpp") ? sorted_lines(out) : out) + errors);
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

// Programs whose code names what only a table or a pass brings in: strings and globals out of constant tables, mostly when a loop
// over the table is unrolled, constants made while optimizing, calls to memset. A version takes the place of the @.
struct Versions {
    const char *name, *program;
    std::vector<const char*> versions;
};
static const std::vector<Versions> reused = {
    {"strings in a table", R"(#include <stdio.h>
struct S { const char *a, *b; };
@
__attribute__((noinline)) int say(const char* a, const char* b, int k) { return printf("%s %s %d\n", a, b, k); }
__attribute__((noinline)) int all(int k) { int n = 0; for (int i = 0; i < 3; ++i) n += say(t[i].a, t[i].b, k); return n; }
int main(int argc, char** argv) { return all(argc) == 0; })",
     {R"(static const struct S t[] = {{"x", "x"}, {"y", "z"}, {"w", "x"}};)", R"(static const struct S t[] = {{"x", "y"}, {"y", "z"}, {"w", "x"}};)",
      R"(static const struct S t[] = {{"y", "x"}, {"y", "y"}, {"z", "x"}};)", R"(static const struct S t[] = {{"x", "x"}, {"x", "x"}, {"x", "w"}};)",
      R"(static const char* const more[] = {"z", "y"}; static const struct S t[] = {{"x", "x"}, {"y", "z"}, {"w", "x"}}; const char* const* use = more;)",
      R"(static struct S t[] = {{"x", "x"}, {"y", "z"}, {"w", "x"}}; void set(void) { t[1].b = "set"; })"}},
    {"globals in a table", R"(#include <stdio.h>
int one = 1, two = 2, three = 3;
@
__attribute__((noinline)) int say(int* a, int k) { return printf("%d %d\n", *a, k); }
__attribute__((noinline)) int all(int k) { int n = 0; for (int i = 0; i < 3; ++i) n += say(t[i], k); return n; }
__attribute__((noinline)) int all_deep(int k) { int n = 0; for (int i = 0; i < 2; ++i) n += say(*deep[i], k); return n; }
int main(int argc, char** argv) { two += argc; return all(argc) + all_deep(argc) == 0; })",
     {"static int* const t[] = {&one, &two, &three}; static int* const* const deep[] = {&t[0], &t[1]};",
      "static int* const t[] = {&two, &one, &three}; static int* const* const deep[] = {&t[0], &t[1]};",
      "static int* const t[] = {&one, &one, &two}; static int* const* const deep[] = {&t[2], &t[0]};",
      "static int* const u[] = {&three, &one}; static int* const t[] = {&one, &two, &three}; static int* const* const deep[] = {&t[0], &u[0]};",
      "static int* t[] = {&one, &two, &three}; static int* const* const deep[] = {&t[0], &t[1]}; void set(void) { t[1] = &one; }"}},
    {"a thread-local that comes and goes", R"(int one = 1, two = 2, three = 3;
static const struct { const char* name; int* at; } t[] = {{"one", &one}, {"two", &two}, {"three", &three}};
@
__attribute__((noinline)) int say(const char* name, int* at) { return name[1] * *at; }
__attribute__((noinline)) int all(void) { int n = 0; for (int i = 0; i < 3; ++i) n = n * 3 + say(t[i].name, t[i].at); return n; }
int main(int argc, char** argv) { two += argc; return (all() + other()) & 127; })",
     {"int other(void) { return 5; }", "_Thread_local int mine = 4; int other(void) { return ++mine; }", "int other(void) { return 6; }",
      "_Thread_local int mine[3]; _Thread_local int more = 2; int other(void) { return ++mine[one] + more; }"}},
    {"calls and constants from the optimizer", R"(#include <stdio.h>
@
void clear(char* p, int n) { for (int k = 0; k < n; ++k) p[k] = 0; }
void ramp(float* p, int n) { for (int k = 0; k < n; ++k) p[k] = p[k] * SCALE + ADD; }
unsigned sum(const unsigned* p, int n) { unsigned s = 0; for (int k = 0; k < n; ++k) s += (p[k] ^ MASK) * 7; return s; }
int main(int argc, char** argv) {
    char c[100]; float f[64]; unsigned u[64];
    for (int k = 0; k < 64; ++k) f[k] = k, u[k] = k * argc;
    clear(c, 99 + argc); ramp(f, 63 + argc); printf("%d %g %u\n", c[50], f[33], sum(u, 64));
})",
     {"enum { SCALE = 3, ADD = 5, MASK = 0x1234567 };", "enum { SCALE = 3, ADD = 6, MASK = 0x1234567 };", "enum { SCALE = 5, ADD = 3, MASK = 0x7654321 };",
      "#include <string.h>\nenum { SCALE = 3, ADD = 5, MASK = 0x1234567 }; void also(char* p) { memset(p, 1, 300); }"}},
};

static int reuse(const std::string& ftlc) {
    int bad = 0, builds = 0;
    for (const Versions& v : reused)
        for (const char* level : {"-O1", "-O2", "-O3", "-Os"}) {
            const fs::path dir = work / "reuse";
            fs::create_directories(dir);
            const std::string file = (dir / "p.c").string(), plain = (dir / "p").string();
            const std::string cache = "FTLC_CACHE_DIR=" + (dir / "c").string();
            auto write = [&](size_t k) {
                std::string text = v.program;
                text.replace(text.find('@'), 1, v.versions[k]);
                std::ofstream(file) << text;
            };
            const Args with{"/usr/bin/env", "-u", "FTLC_NOCACHE", "FTLC_KEEP_HEADERS=0", cache, ftlc, "--cache", "-w", level, file, "-o", plain};
            for (size_t to = 0; to < v.versions.size(); ++to) {
                write(to);
                const bool made = run({ftlc, "-w", level, file, "-o", plain}).ok();
                const std::string want = contents(plain);
                // Each version after each other one. A new cache each time: one that has the whole program does not look at functions.
                for (size_t from = 0; from < v.versions.size(); ++from) {
                    if (from == to) continue;
                    fs::remove_all(dir / "c");
                    write(from);
                    bool good = made && run(with).ok();
                    write(to);
                    good = good && run(with).ok() && contents(plain) == want;
                    ++builds, bad += !good;
                    if (!good) std::println("FAIL {} {}: version {} after {}", v.name, level, to, from);
                }
            }
        }
    std::println("reuse: {} builds of {} programs, {} wrong", builds, reused.size(), bad);
    return bad != 0;
}

// Two units whose headers reach each other by two paths. What `__FILE__` says depends on the path that came first.
static const std::vector<std::pair<const char*, const char*>> two_paths = {
    {"left/a.c", R"(#include "a.h"
#include "../right/b.h"
#include "part.h"
int main(void) { return puts(types_file()), puts(a_file()), puts(b_file()), other() + part_1 + part_2 != 6; })"},
    {"right/b.c", R"(#include "b.h"
#define SECOND
#include "../left/part.h"
#include "../left/a.h"
int other(void) { struct A a = {1, 0}; struct B b = {&a, part_2}; return puts(types_file()), puts(a_file()), b.a->x + b.y; })"},
    {"left/a.h", R"(#ifndef A_H
#define A_H
#include "../right/b.h"
#include "types.h"
#include <stdio.h>
static const char* a_file(void) { return __FILE__; }
#endif)"},
    {"right/b.h", R"(#pragma once
#include "../left/types.h"
#include "../left/a.h"
static const char* b_file(void) { return __FILE__; }
int other(void);)"},
    {"left/types.h", R"(#pragma once
struct A { int x; struct B* b; };
struct B { struct A* a; int y; };
static const char* types_file(void) { return __FILE__; })"},
    {"left/part.h", R"(#ifdef SECOND
enum { part_2 = 2 };
#else
enum { part_1 = 1 };
#define SECOND
#include "../left/part.h"
#endif)"},
};

static int threads(const std::string& ftlc) {
    const fs::path dir = fs::absolute(work / "threads");
    Args own;
    for (auto& [name, text] : two_paths) {
        const fs::path file = dir / name;
        fs::create_directories(file.parent_path());
        std::ofstream to(file);
        to << text << "\n";
        if (file.extension() != ".c") continue;
        own.push_back(file.string());
        for (int k = 0; k < 10'000; ++k) to << "int unused" << k << "(int);\n";  // small files are read one after the other
    }
    const std::string out = (dir / "program").string(), errors = (dir / "errors").string();
    int builds = 0, bad = 0;
    auto check = [&](const std::string& what, const Args& args, auto works) {
        std::string one;
        for (const char* jobs : {"1", "2", "4", "8"}) {
            const bool built = run(args, "", "", errors, (std::string("FTLC_JOBS=") + jobs).c_str()).ok();
            if (*jobs == '1') one = contents(out);
            const bool good = built && contents(out) == one && works();
            ++builds, bad += !good;
            if (!good) std::println("FAIL {} with {} threads\n{}", what, jobs, contents(errors).substr(0, 600));
        }
    };
    for (const char* level : {"-O0", "-O3"}) {
        Args args{ftlc, "-w", level};
        append(args, own), append(args, {"-o", out});
        check(std::string("two paths ") + level, args, [&] { return run({out}, "", out + ".txt").ok(); });
        for (const Program& p : all)
            check(p.name + " " + level, command(ftlc, p, {level}, out), [&] { return works(p.name, {out}, dir); });
    }
    std::println("threads: {} builds, {} wrong", builds, bad);
    return bad != 0;
}

// How many seconds the processes with this word in their command have worked.
static double worked(const std::string& word) {
    double sum = 0;
    char line[4096];
    FILE* ps = popen("ps -axwwo time=,command=", "r");
    while (ps && std::fgets(line, sizeof line, ps)) {
        int minutes = 0;
        double seconds = 0;
        if (std::strstr(line, word.c_str()) && std::sscanf(line, "%d:%lf", &minutes, &seconds) == 2) sum += minutes * 60 + seconds;
    }
    if (ps) pclose(ps);
    return sum;
}

static int awake(const std::string& ftlc) {
    const fs::path dir = work / "awake";
    fs::remove_all(dir), fs::create_directories(dir);
    setenv("FTLC_CACHE_DIR", (dir / "cache").c_str(), 1);
    int bad = 0;
    for (int seconds : {2, 0}) {
        setenv("FTLC_STAY_AWAKE", std::to_string(seconds).c_str(), 1);
        // Each in a directory of its own: a helper also compiles new files next to its own, with its own settings.
        const std::string name = "awake" + std::to_string(seconds) + "-" + std::to_string(getpid()), file = (dir / name / (name + ".cpp")).string();
        fs::create_directories(dir / name);
        fs::copy_file(programs / "json/app.cpp", file);
        if (!run({ftlc, "-w", "--keep-headers", "-Itests/programs/json", file, "-o", (dir / name / name).string()}).ok()) return std::println("FAIL no program"), 1;
        // The helper first reads the headers. Then it is awake, unless the Mac has work anyway.
        auto wait = [](double s) { std::this_thread::sleep_for(std::chrono::duration<double>(s)); };
        double at[4];
        for (int k = 0; k < 4; ++k) wait(k == 2 ? seconds + 1.0 : 1.0), at[k] = worked(name);
        const bool good = at[0] > 0 && at[3] - at[2] < .05 && (seconds || at[2] - at[0] < .05);
        bad += !good;
        std::println("{}FTLC_STAY_AWAKE={}: {:.2f} s of work in the 2nd second, {:.2f} s in the last", good ? "" : "FAIL ", seconds, at[1] - at[0],
                     at[3] - at[2]);
    }
    std::println("awake: {} wrong", bad);
    return bad != 0;
}

// The program that a helper has made and given to macOS to examine: it may not have run, and a command moves it to its place.
static int ahead(const std::string& ftlc) {
    int bad = 0;
    auto wait = [](int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); };
    for (const std::string how : {"moved", "umask 077", "turned off", "ftlc run", "a new file", "a mistake", "undone"}) {
        const fs::path dir = fs::absolute(work / "ahead" / how), first = dir / "a.c", ran = dir / "ran";
        const bool fresh = how == "a new file", mistake = how == "a mistake", undone = how == "undone";
        const fs::path file = fresh ? dir / "b.c" : first, app = dir / (fresh ? "b" : "a");
        // The name of a socket is in there, which has to be short.
        const fs::path cache = fs::temp_directory_path() / ("ahead" + std::to_string(getpid()));
        fs::remove_all(dir), fs::create_directories(dir), fs::remove_all(cache);
        setenv("FTLC_CACHE_DIR", cache.c_str(), 1), setenv("FTLC_CHECK_AHEAD", how == "turned off" ? "0" : "1", 1);
        auto save = [&](int version) {
            std::ofstream(version == 1 ? first : file) << "#include <stdio.h>\n__attribute__((constructor)) static void begin(void) { fclose(fopen(\"" << ran.string()
                                << "\", \"w\")); }\nint main(void) { printf(\"version " << version << "\\n\"); }\n" << (mistake && version == 2 ? "int bad = missing;\n" : "");
        };
        auto waiting = [&]() -> ino_t {
            struct stat st;
            std::error_code none;
            for (const auto& e : fs::directory_iterator(cache / "headers", none))
                if (e.path().extension() == ".made" && stat(e.path().c_str(), &st) == 0) return st.st_ino;
            return 0;
        };
        const bool runs = how == "ftlc run", made = how == "moved" || how == "umask 077" || fresh || undone;
        const mode_t old = umask(how == "umask 077" ? 077 : 022);
        auto command = [&](const fs::path& source) {
            return runs ? Args{"/usr/bin/env", "FTLC_NOCACHE=0", ftlc, "run", "--keep-headers", source.string()}
                        : Args{"/usr/bin/env", "FTLC_KEEP_HEADERS=trace", undone ? "FTLC_NOCACHE=0" : "FTLC_NOCACHE=1", "FTLC_CACHE=1", ftlc, "--keep-headers", source.string(), "-o", (dir / source.stem()).string()};
        };
        std::string wrong;
        // Both versions are in the build cache then.
        if (undone && (save(2), !run(command(first)).ok())) wrong = "no program at first";
        save(1);
        if (!run(command(first)).ok()) wrong = "no program";
        wait(1000), fs::remove(ran), save(2);
        for (int k = 0; k < 50 && !waiting() && made; ++k) wait(100);
        wait(1000);
        const ino_t file_made = waiting();
        if (fs::exists(ran)) wrong = "it ran before anybody started it";
        if (made != (file_made != 0)) wrong = made ? "no program was made ahead" : "a program was made ahead";
        const std::string said = (dir / "said").string();
        const Result r = run(command(file), "", "", said);
        struct stat st{};
        if (r.ok() == mistake) wrong = mistake ? "no error" : "no program after the change";
        if (mistake && (!contents(said).contains("used, compiled when it was saved") || !contents(said).contains("undeclared identifier 'missing'")))
            wrong = "the helper did not have the messages ready: " + contents(said);
        double ms = 0;
        if (!runs && !mistake) {
            const std::string printed = (dir / "printed").string();
            ms = run({app.string()}, "", printed).ms;
            if (contents(printed) != "version 2\n") wrong = "it printed " + contents(printed);
            stat(app.c_str(), &st);
            if (made && st.st_ino != file_made) wrong = "the program was written again";
            if ((st.st_mode & 0777) != (how == "umask 077" ? 0700 : 0755)) wrong = "other permissions";
        }
        if (waiting()) wrong = "a file was left";
        umask(old), bad += !wrong.empty();
        fs::remove_all(cache);
        std::println("{}{}{}{}", wrong.empty() ? "" : "FAIL ", how, wrong.empty() ? "" : ": " + wrong, runs || mistake ? "" : std::format(": the first start took {:.0f} ms", ms));
    }
    std::println("ahead: {} wrong", bad);
    return bad != 0;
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
    // The tests that look at one compiler. The others compare two.
    static constexpr std::pair<std::string_view, int (*)(const std::string&)> tests[] = {
        {"edits", edits}, {"meanings", meanings}, {"runs", runs}, {"awake", awake}, {"ahead", ahead}, {"reuse", reuse}, {"threads", threads},
        {"large", large}, {"bodies", bodies},
        {"links", [](const std::string& ftlc) { return links(ftlc, false); }},
        {"sources", [](const std::string& ftlc) { return links(ftlc, true); }},
        {"c", c_programs},
    };
    const auto* test = std::ranges::find(tests, what, [](const auto& t) { return t.first; });
    const bool alone = test != std::end(tests);
    if (!alone && (argc < 4 || (what != "same" && what != "speed"))) {
        std::print(stderr, "usage: small same REF NEW [changes] | small speed REF NEW [rounds] | small c NEW [NATIVE]");
        for (const auto& [name, _] : tests)
            if (name != "c") std::print(stderr, " | small {} NEW", name);
        std::println(stderr);
        return 2;
    }
    if (!fs::exists(programs)) return std::println(stderr, "run this from the top directory of the repository"), 2;
    if (alone) {
        std::string ftlc = fs::absolute(argv[2]).string();
        if (access(ftlc.c_str(), X_OK)) return std::println(stderr, "{}: no such program", ftlc), 2;
        clean_environment();
        if (argc > 3) native = fs::absolute(argv[3]).string();
        return test->second(ftlc);
    }
    std::string ref = fs::absolute(argv[2]).string(), now = fs::absolute(argv[3]).string(), more = argc > 4 ? argv[4] : "";
    for (const std::string& f : {ref, now})
        if (access(f.c_str(), X_OK)) return std::println(stderr, "{}: no such program", f), 2;
    clean_environment();
    return what == "same" ? same(ref, now, more == "changes") : speed(ref, now, more.empty() ? 15 : std::max(1, std::atoi(more.c_str())));
}
