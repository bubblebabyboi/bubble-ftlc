// How many instructions RISC-V programs take: Slopcore's CoreMark, Dhrystone and small programs, in the simulator src/tools/rv64_run.cpp.
//   ftlc run -O2 benchmarks/rv64.cpp SLOPCORE SIMULATOR COMPILER...
// SLOPCORE is a copy of that repository, in which sw/bench/coremark/fetch_coremark.sh has run. A compiler with "gcc" in its name builds
// for the bare core with Slopcore's SDK, an ftlc for Linux. Only the part that each program measures counts. The number behind each count
// is the ratio to the first column.
#include "../tests/tools.h"

#include <map>

static fs::path slopcore, work = "build/rv64-bench";
static std::string simulator;

struct Program {
    std::string name;
    Args flags, files;
    std::map<int, std::string> parts; // what it measures, by the number it prints
};

// The 1988 source leaves out the "int" of its functions, and some declarations.
static std::string dhrystone(const std::string& file) {
    std::istringstream in(contents(slopcore / "sw/bench/dhrystone" / file));
    std::string out = "int Proc_1(), Proc_2(), Proc_3(), Proc_4(), Proc_5(), Proc_6(), Proc_7(), Proc_8(), Func_2(), Func_3();\n";
    for (std::string line; std::getline(in, line); out += line + "\n")
        if (line.starts_with("Proc_") || line.starts_with("main ")) out += "int ";
    std::ofstream(work / file) << out;
    return (work / file).string();
}

// Builds and runs a program. Gives the instructions of each part, none if something went wrong.
static std::map<int, double> measure(const std::string& compiler, const std::string& level, const Program& p) {
    const fs::path sdk = slopcore / "sw/sdk", port = work / "port.o";
    const bool gcc = fs::path(compiler).filename().string().contains("gcc");
    const std::string to = (work / "program").string(), said = to + ".txt";
    Args a{compiler, level, "-w", "-std=gnu11", "-I" + (sdk / "include").string()};
    if (gcc)
        append(a, {"-march=rv64gc_zba_zbb_zbc_zbs_zcb_zicond_zbkb_zbkx_zkne_zknd_zknh", "-mabi=lp64d", "-mcmodel=medany", "-mstrict-align",
                   "-ffreestanding", "-fno-math-errno", "-nostdlib", "-nostartfiles", "-static", "-Wl,--no-warn-rwx-segments",
                   "-T", (sdk / "link.ld").string(), (sdk / "lib/crt0.S").string(), (sdk / "lib/runtime.c").string()});
    append(a, p.flags), append(a, p.files);
    if (gcc) a.push_back("-lgcc");
    else a.push_back(port.string()), run({compiler, level, "-w", a[4], "-c", "benchmarks/rv64_port.c", "-o", port.string()}, "", "", said);
    append(a, {"-o", to});
    std::map<int, double> counts;
    fs::remove(to);
    if (!run(a, "", "", said).ok()) {
        std::print(stderr, "{} {} does not build {}:\n{}\n", compiler, level, p.name, contents(said).substr(0, 1000));
        return counts;
    }
    if (!run({simulator, to}, "", said).ok()) {
        std::print(stderr, "{} built with {} {} does not work:\n{}\n", p.name, compiler, level, contents(said).substr(0, 1000));
        return counts;
    }
    std::istringstream lines(contents(said));
    for (std::string line; std::getline(lines, line);)
        if (int part; std::sscanf(line.c_str(), "SLOP PERF region=%d", &part) == 1) counts[part] = std::atof(line.c_str() + line.find("instret=") + 8);
    return counts;
}

int main(int argc, char** argv) {
    if (argc < 4) return std::print(stderr, "usage: rv64 SLOPCORE SIMULATOR COMPILER...\n"), 2;
    clean_environment();
    slopcore = fs::absolute(argv[1]), simulator = fs::absolute(argv[2]).string(), work = fs::absolute(work);
    fs::create_directories(work);
    const std::string bench = (slopcore / "sw/bench/").string(), coremark = (slopcore / "third_party/coremark/").string();
    const std::vector<Program> programs = {
        {"coremark",
         {"-I" + bench + "coremark", "-I" + coremark, "-DITERATIONS=20", "-DPERFORMANCE_RUN=1", "-DFLAGS_STR=\"\""},
         {coremark + "core_list_join.c", coremark + "core_main.c", coremark + "core_matrix.c", coremark + "core_state.c", coremark + "core_util.c",
          bench + "coremark/core_portme.c"},
         {{0, "CoreMark, 20 iterations"}}},
        {"dhrystone",
         {"-I" + bench + "dhrystone/port", "-I" + bench + "dhrystone", "-fno-inline", "-DSLOP_PORT", "-DTIME", "-DSLOP_DHRY_RUNS=2000"},
         {dhrystone("dhry_1.c"), dhrystone("dhry_2.c"), bench + "dhrystone/slop_port.c"},
         {{0, "Dhrystone, 2000 runs"}}},
        {"programs",
         {"-DPROGRAMS_ITERATIONS=4", "-DPROGRAMS_SCALE=1"},
         {bench + "programs/programs.c"},
         {{1, "quicksort"}, {2, "binary tree"}, {3, "interpreter"}, {4, "compression"}, {5, "hash table"}}},
    };
    std::string head = "| |", line = "|---|";
    std::vector<std::map<std::string, double>> columns;
    bool complete = true;
    for (int k = 3; k < argc; ++k)
        for (const char* level : {"-O2", "-O3"}) {
            const std::string compiler = argv[k];
            head += " " + fs::path(compiler).filename().string() + " " + level + " |", line += "--:|";
            auto& column = columns.emplace_back();
            for (const Program& p : programs) {
                std::map<int, double> counts = measure(compiler, level, p);
                for (const auto& [part, name] : p.parts)
                    if (counts.contains(part)) column[name] = counts[part];
                    else complete = false;
            }
        }
    std::print("{}\n{}\n", head, line);
    std::vector<double> logs(columns.size());
    int rows = 0;
    for (const Program& p : programs)
        for (const auto& [part, name] : p.parts) {
            std::print("| {} |", name);
            const double first = columns[0][name];
            for (std::size_t c = 0; c < columns.size(); ++c) {
                const double n = columns[c][name];
                if (n) std::print(" {:.0f} ({:.2f}) |", n, n / first);
                else std::print(" failed |");
                logs[c] += std::log(n / first);
            }
            std::print("\n"), ++rows;
        }
    if (!complete) return 1;
    std::print("| geometric mean |");
    for (double l : logs) std::print(" {:.3f} |", std::exp(l / rows));
    std::print("\n");
}
