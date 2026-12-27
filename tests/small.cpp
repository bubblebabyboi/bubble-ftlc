// Quick checks of an ftlc on six small real programs: docs/testing.md. From the top directory:
//   ftlc run -O2 tests/small.cpp same REF NEW [changes]    both write the same bytes, and the programs NEW makes work
//   ftlc run -O2 tests/small.cpp speed REF NEW [rounds]    how long NEW takes next to REF; fails when it is clearly slower
//   ftlc run -O2 tests/small.cpp edits NEW                 with --keep-headers, a changed program compiles as without it
#include "tools.h"

#include <atomic>
#include <mutex>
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

// Compiles programs again and again with small changes, with a helper that keeps their headers and without one: the same
// messages, the same status, and programs that do the same.
static int edits(const std::string& ftlc) {
    struct Job {
        std::string name, file;
        Args options;
    };
    std::vector<Job> jobs;
    for (const char* o : {"-O0", "-O3"}) {
        jobs.push_back({"json", "tests/programs/json/app.cpp", {o, "-w", "-I", fs::absolute("tests/programs/json").string()}});
        jobs.push_back({"fmt", "tests/programs/fmt/app.cpp",
                        {o, "-w", "-DFMT_HEADER_ONLY", "-I", fs::absolute("tests/programs/fmt").string()}});
        for (const char* p : {"algorithms.cpp", "containers.cpp", "print_threads.cpp", "hello.c", "charconv.cpp", "ranges.cpp"})
            if (fs::exists(fs::path("src/tools/train") / p)) jobs.push_back({p, fs::path("src/tools/train") / p, {o, "-Wall"}});
    }
    static const std::vector<std::pair<std::string, std::string>> changes = {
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
    int wrong = 0, used = 0, total = 0;
    std::mutex mu;
    auto worker = [&] {
        for (size_t k; (k = next++) < jobs.size();) {
            const Job& j = jobs[k];
            fs::path dir = fs::absolute(work / "edits" / std::to_string(k));
            fs::remove_all(dir), fs::create_directories(dir);
            std::string file = (dir / fs::path(j.file).filename()).string(), original = contents(j.file);
            std::string cache = "FTLC_CACHE_DIR=" + (work / "edits" / std::to_string(k) / "c").string();
            for (size_t n = 0; n < changes.size(); ++n) {
                std::ofstream(file) << original << changes[n].second;
                std::string out = (dir / "program").string(), said[2], printed[2];
                Result r[2];
                for (int with : {0, 1}) {
                    fs::remove(out);
                    Args a{"/usr/bin/env", cache, with ? "FTLC_KEEP_HEADERS=trace" : "FTLC_KEEP_HEADERS=0", "FTLC_NOCACHE=1", ftlc};
                    append(a, j.options), append(a, {file, "-o", out});
                    r[with] = run(a, "", "", (dir / "said").string());
                    said[with] = contents(dir / "said");
                    // A new program takes long to start on a Mac: run two of them.
                    if (r[with].ok() && (n == 1 || n + 1 == changes.size())) {
                        Result p = run({out}, "", (dir / "printed").string());
                        printed[with] = std::to_string(p.status) + contents(dir / "printed");
                    }
                }
                bool by_helper = false;
                if (size_t at = said[1].find(note); at != std::string::npos) {
                    size_t end = said[1].find('\n', at);
                    by_helper = said[1].substr(at + note.size(), end - at - note.size()) == "used";
                    said[1].erase(at, end + 1 - at);
                }
                // Without a helper, an open comment is reported at the header that comes after it.
                bool good = r[0].status == r[1].status && (said[0] == said[1] || changes[n].first == "an open comment")
                    && printed[0] == printed[1];
                {
                    std::lock_guard lock(mu);
                    wrong += !good, total += n > 0, used += n > 0 && by_helper;
                    if (!good)
                        std::println("FAIL {} {} with {}: status {} and {}\n--- without\n{}--- with\n{}", j.name, j.options[0],
                                     changes[n].first, r[0].status, r[1].status, said[0].substr(0, 600), said[1].substr(0, 600));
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
    std::println("{} changed programs, {} compiled from kept headers, {} wrong", total, used, wrong);
    return wrong || used * 10 < total * 8;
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
    if (what != "edits" && (argc < 4 || (what != "same" && what != "speed"))) {
        std::println(stderr, "usage: small same REF NEW [changes] | small speed REF NEW [rounds] | small edits NEW");
        return 2;
    }
    if (!fs::exists(programs)) return std::println(stderr, "run this from the top directory of the repository"), 2;
    if (what == "edits") {
        std::string ftlc = fs::absolute(argv[2]).string();
        if (access(ftlc.c_str(), X_OK)) return std::println(stderr, "{}: no such program", ftlc), 2;
        clean_environment();
        return edits(ftlc);
    }
    std::string ref = fs::absolute(argv[2]).string(), now = fs::absolute(argv[3]).string(), more = argc > 4 ? argv[4] : "";
    for (const std::string& f : {ref, now})
        if (access(f.c_str(), X_OK)) return std::println(stderr, "{}: no such program", f), 2;
    clean_environment();
    return what == "same" ? same(ref, now, more == "changes") : speed(ref, now, more.empty() ? 15 : std::max(1, std::atoi(more.c_str())));
}
