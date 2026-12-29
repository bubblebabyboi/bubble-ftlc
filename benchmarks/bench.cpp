// Compile times of GCC, Clang and any number of ftlcs on real code: docs/benchmarks.md, "Run it yourself".
//   ftlc run -O2 benchmarks/bench.cpp DIRECTORY ROUNDS ftlc=PATH [bubble=PATH ...] [gcc=PATH,PATH++] [clang=PATH,PATH++] [only=NAME ...]
// With edit=MS it adds a function to one file of each project, waits so many milliseconds, and times the build after that,
// with the default settings of each ftlc. GCC and Clang compile the changed file and link, as make does. With inside=MS it
// changes the inside of one function of a huge file instead, in the projects that have one.
#include "../tests/tools.h"

#include <atomic>
#include <map>
#include <thread>

struct Project {
    std::string name, dir;  // the files and -I are relative to dir
    Args flags, files;      // "x/*.c" is every C file in x
    Args leave_out;         // file names a pattern should not take, or compilers that cannot build it ("!gcc")
    std::string edit;       // the file that changes with edit=MS
    std::string huge = "", function = "";  // with inside=MS: the file, and the first line of the function
};
static const std::vector<Project> projects = {
    {"nlohmann", ".", {"-Ijson-3.11.3/single_include"}, {"json_app.cpp"}, {}, "json_app.cpp"},
    {"sqlite", "sqlite-amalgamation-3460100", {"-DSQLITE_THREADSAFE=0", "-DSQLITE_OMIT_LOAD_EXTENSION", "-I."}, {"sqlite3.c", "shell.c"}, {}, "shell.c",
     "sqlite3.c", "SQLITE_API char *sqlite3_mprintf(const char *zFormat, ...){\n"},
    {"zstd", "zstd-1.5.6", {"-DZSTD_DISABLE_ASM", "-Ilib", "-Ilib/common", "-Iexamples"},
     {"lib/common/*.c", "lib/compress/*.c", "lib/decompress/*.c", "examples/simple_compression.c"}, {}, "lib/compress/zstd_compress.c"},
    {"lua", "lua-5.4.7", {"-Isrc"}, {"src/*.c"}, {"luac.c"}, "src/lapi.c"},
    {"zlib", "zlib-1.3.1", {"-DHAVE_UNISTD_H", "-I."}, {"*.c", "test/minigzip.c"}, {}, "trees.c"},
    {"cjson", "cJSON-1.7.18", {"-I."}, {"cJSON.c", "test.c"}, {}, "cJSON.c"},
    {"fmt", ".", {"-Ifmt-11.0.2/include"}, {"fmt_app.cpp", "fmt-11.0.2/src/format.cc"}, {"!clang"}, "fmt_app.cpp"},
    {"tinyxml2", "tinyxml2-10.0.0", {"-I."}, {"tinyxml2.cpp", "xmltest.cpp"}, {}, "tinyxml2.cpp"},
    {"self", "bubble-ftlc", {"-DFTL_ARCH_A64", "-DFTL_OS_MACOS", "-Isrc", "-Ibuild/mac/gen"}, {"src/unity.cpp"}, {"!gcc"}, "src/front/lint.cpp"},
};

struct Tool {
    std::string name, c, cxx;  // an ftlc has no cxx: one command compiles C and C++ and links
    bool ftlc() const { return cxx.empty(); }
};

static bool is_cxx(const std::string& f) { return f.ends_with(".cpp") || f.ends_with(".cc"); }
static bool has(const Args& a, const std::string& x) { return std::find(a.begin(), a.end(), x) != a.end(); }

static double build(const Tool& t, const Project& p, const fs::path& top, const Args& files, const std::string& option,
                    const std::string& changed = "") {
    fs::path dir = top / p.dir, out = top / "out";
    Args flags{"-w", option};
    for (const std::string& f : p.flags) flags.push_back(f.starts_with("-I") ? "-I" + (dir / f.substr(2)).string() : f);
    std::string program = (out / (p.name + "-" + t.name)).string(), errors = program + ".errors";
    auto must = [&](const Args& a) {
        if (!run(a, "", "", errors).ok()) std::println(stderr, "{} {}:\n{}", t.name, p.name, contents(errors).substr(0, 800)), std::exit(1);
    };
    auto start = std::chrono::steady_clock::now();
    if (t.ftlc()) {
        Args a{t.c};
        if (is_cxx(files[0])) a.push_back("-std=c++23");
        append(a, flags), append(a, files), append(a, {"-o", program}), must(a);
    } else {  // one process for each file, as make -j does, then a link
        Args link{is_cxx(files[0]) ? t.cxx : t.c};
        for (size_t k = 0; k < files.size(); ++k) link.push_back(program + std::to_string(k) + ".o");
        std::atomic<size_t> next = 0;
        {
            std::vector<std::jthread> pool;
            for (size_t n = std::min<size_t>(files.size(), std::thread::hardware_concurrency()); n--;)
                pool.emplace_back([&] {
                    for (size_t k; (k = next++) < files.size();) {
                        if (!changed.empty() && files.size() > 1 && files[k] != changed) continue;
                        Args a{is_cxx(files[k]) ? t.cxx : t.c};
                        if (is_cxx(files[k])) a.push_back("-std=c++23");
                        append(a, flags), append(a, {"-c", files[k], "-o", link[k + 1]});
                        if (!run(a).ok()) std::println(stderr, "{} cannot compile {}", t.name, files[k]), std::_Exit(1);
                    }
                });
        }
        append(link, {"-o", program}), must(link);
    }
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

struct Case {
    const Project* p;
    std::string option;
    Args files;
    std::map<std::string, std::vector<double>> ms;
};

// The changed file is as it was at the end, also when this is stopped and started again.
static void after_edits(std::vector<Case>& cases, const std::vector<Tool>& tools, const fs::path& top, int rounds, int wait, bool inside) {
    constexpr std::string_view mark = "\n// bench edit\n";
    std::mt19937 rng(11);
    unsetenv("FTLC_NOCACHE"), unsetenv("CI"), unsetenv("SOURCE_DATE_EPOCH"), unsetenv("FTLC_KEEP_HEADERS");
    int n = 0;
    for (Case& c : cases) {
        const std::string file = (top / c.p->dir / (inside ? c.p->huge : c.p->edit)).string();
        const std::string was = contents(file);
        const size_t old = was.find(mark), place = inside ? was.find(c.p->function) : std::string::npos;
        if (inside && place == std::string::npos) std::println(stderr, "{}: no {}", file, c.p->function), std::exit(1);
        // What comes in front of the edit, and behind it.
        const std::string text = was.substr(0, inside ? place + c.p->function.size() : old);
        const std::string rest = inside ? was.substr(old == std::string::npos ? text.size() : was.find(";\n", old) + 2) : "";
        for (int r = -2; r < rounds; ++r) {
            std::vector<const Tool*> turns;
            for (const Tool& t : tools)
                if (!has(c.p->leave_out, "!" + t.name)) turns.push_back(&t);
            std::shuffle(turns.begin(), turns.end(), rng);
            for (const Tool* t : turns) {
                setenv("FTLC_CACHE_DIR", (top / "out" / ("c-" + t->name)).c_str(), 1);
                // The files of the others exist before the first edit.
                if (r == -2) build(*t, *c.p, top, c.files, c.option);
                ++n;
                if (inside) std::ofstream(file) << text << mark << "(void)" << n << ";\n" << rest;
                else std::ofstream(file) << text << mark << "int bench_edit_" << n << "(int a) { return a * " << n << "; }\n";
                std::this_thread::sleep_for(std::chrono::milliseconds(wait));
                if (double ms = build(*t, *c.p, top, c.files, c.option, file); r >= 0) c.ms[t->name].push_back(ms);
                // Time to get ready for the next edit.
                std::this_thread::sleep_for(std::chrono::milliseconds(r < 0 ? 1000 : 500));
            }
        }
        std::ofstream(file) << text << rest;
        std::println(stderr, "{} {} done", c.p->name, c.option);
    }
}

int main(int argc, char** argv) {
    if (argc < 4) return std::println(stderr, "usage: bench DIRECTORY ROUNDS NAME=COMPILER[,C++ COMPILER] ... [only=PROJECT ...] [edit=MS | inside=MS]"), 2;
    fs::path top = fs::absolute(argv[1]);
    int rounds = std::max(1, std::atoi(argv[2]));
    std::vector<Tool> tools;
    Args only;
    int wait = -1;
    bool inside = false;
    for (int k = 3; k < argc; ++k) {
        std::string a = argv[k];
        size_t eq = a.find('='), comma = a.find(',');
        if (eq == a.npos) return std::println(stderr, "{}: NAME=COMPILER expected", a), 2;
        if (a.starts_with("only=")) only.push_back(a.substr(5));
        else if (a.starts_with("edit=") || a.starts_with("inside=")) inside = a[0] == 'i', wait = std::max(0, std::atoi(a.c_str() + eq + 1));
        else tools.push_back({a.substr(0, eq), a.substr(eq + 1, comma - eq - 1), comma == a.npos ? "" : a.substr(comma + 1)});
    }
    clean_environment();
    fs::create_directories(top / "out");
    std::vector<Case> cases;
    for (const std::string& name : only) {
        if (std::ranges::any_of(projects, [&](const Project& p) { return p.name == name; })) continue;
        std::print(stderr, "no project {}; there are", name);
        for (const Project& p : projects) std::print(stderr, " {}", p.name);
        return std::println(stderr, ""), 2;
    }
    for (const Project& p : projects) {
        if ((!only.empty() && !has(only, p.name)) || (inside && p.huge.empty())) continue;
        Args files;
        for (const std::string& f : p.files) {
            fs::path at = top / p.dir / f;
            if (at.filename() != "*.c") {
                files.push_back(at.string());
                continue;
            }
            Args found;
            for (const auto& e : fs::directory_iterator(at.parent_path()))
                if (e.path().extension() == ".c" && !has(p.leave_out, e.path().filename().string())) found.push_back(e.path().string());
            std::sort(found.begin(), found.end()), append(files, found);
        }
        for (const char* o : {"-O0", "-O3"}) cases.push_back({&p, o, files, {}});
    }
    std::mt19937 rng(11);
    std::vector<Case*> order;
    for (Case& c : cases) order.push_back(&c);
    if (wait >= 0) after_edits(cases, tools, top, rounds, wait, inside);
    for (int r = -1; r < rounds && wait < 0; ++r) {  // before the first round, one build with each ftlc to warm up
        std::shuffle(order.begin(), order.end(), rng);
        for (Case* c : order) {
            std::vector<const Tool*> turns;
            for (const Tool& t : tools)
                if (!has(c->p->leave_out, "!" + t.name) && (r >= 0 || t.ftlc())) turns.insert(turns.end(), r >= 0 && t.ftlc() ? 3 : 1, &t);
            std::shuffle(turns.begin(), turns.end(), rng);
            for (const Tool* t : turns)
                if (double ms = build(*t, *c->p, top, c->files, c->option); r >= 0) c->ms[t->name].push_back(ms);
        }
        if (r >= 0) std::println(stderr, "round {} of {}", r + 1, rounds);
    }
    std::print("{:<16}", "median, ms");
    for (const Tool& t : tools) std::print("{:>12}", t.name);
    std::println("");
    for (Case& c : cases) {
        std::print("{:<16}", c.p->name + " " + c.option);
        for (const Tool& t : tools)
            if (auto& v = c.ms[t.name]; v.empty()) std::print("{:>12}", "-");
            else std::print("{:>12.1f}", median(v));
        std::println("");
    }
    // Each compiler next to the first one: the average over the rows, and its 95% range.
    for (size_t k = 1; k < tools.size(); ++k)
        for (const std::string& o : {std::string("all"), std::string("-O0"), std::string("-O3")}) {
            std::vector<std::vector<double>> logs;
            for (Case& c : cases) {
                const std::vector<double>&a = c.ms[tools[0].name], &b = c.ms[tools[k].name];
                if (a.empty() || b.empty() || (o != "all" && o != c.option)) continue;
                logs.emplace_back();
                for (size_t n = 0; n < std::min(a.size(), b.size()); ++n) logs.back().push_back(std::log(b[n] / a[n]));
            }
            if (logs.empty()) continue;
            Ratio r = ratio(logs, rng);
            std::println("{} / {} {}: {:.3f} [{:.3f} - {:.3f}]", tools[k].name, tools[0].name, o, r.mid, r.low, r.high);
        }
    std::println("\nevery run, ms");
    for (Case& c : cases)
        for (const Tool& t : tools) {
            if (c.ms[t.name].empty()) continue;
            std::print("{:<16}{:<8}", c.p->name + " " + c.option, t.name);
            for (double ms : c.ms[t.name]) std::print(" {:.1f}", ms);
            std::println("");
        }
}
