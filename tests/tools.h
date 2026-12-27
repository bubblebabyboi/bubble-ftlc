// Running programs and comparing times, for tests/small.cpp and benchmarks/bench.cpp.
#pragma once
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <print>
#include <random>
#include <string>
#include <vector>

extern char** environ;
namespace fs = std::filesystem;
using Args = std::vector<std::string>;

inline void append(Args& to, const Args& more) { to.insert(to.end(), more.begin(), more.end()); }

struct Result {
    int status = -1;
    double ms = 0;
    bool ok() const { return status == 0; }
};

// Runs a program and waits for it. Its input and output are files; without a name, /dev/null.
inline Result run(const Args& args, const std::string& in = "", const std::string& out = "", const std::string& err = "",
                  const char* extra_env = nullptr) {
    std::vector<char*> argv, env;
    for (const std::string& a : args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    for (char** e = environ; *e; ++e) env.push_back(*e);
    if (extra_env) env.push_back(const_cast<char*>(extra_env));
    env.push_back(nullptr);
    auto file = [](const std::string& s) { return s.empty() ? "/dev/null" : s.c_str(); };
    posix_spawn_file_actions_t io;
    posix_spawn_file_actions_init(&io);
    posix_spawn_file_actions_addopen(&io, 0, file(in), O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&io, 1, file(out), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    posix_spawn_file_actions_addopen(&io, 2, file(err), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    Result r;
    auto start = std::chrono::steady_clock::now();
    pid_t pid;
    if (posix_spawn(&pid, argv[0], &io, nullptr, argv.data(), env.data()) == 0) {
        int s = 0;
        while (waitpid(pid, &s, 0) < 0 && errno == EINTR) {}
        r.status = WIFEXITED(s) ? WEXITSTATUS(s) : 128 + WTERMSIG(s);
    }
    r.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    posix_spawn_file_actions_destroy(&io);
    return r;
}

inline std::string contents(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}

inline double median(std::vector<double> v) {
    std::sort(v.begin(), v.end());
    return v.size() % 2 ? v[v.size() / 2] : (v[v.size() / 2 - 1] + v[v.size() / 2]) / 2;
}

struct Ratio {
    double low, mid, high;
};
// How much more time the second of two takes, over all cases, from the logarithms of b / a of each round. The range holds
// 95% of what comes out when the rounds are drawn again at random.
inline Ratio ratio(const std::vector<std::vector<double>>& logs, std::mt19937& rng) {
    auto total = [&](bool draw) {
        double sum = 0;
        for (const std::vector<double>& v : logs) {
            std::vector<double> w = v;
            if (draw)
                for (double& x : w) x = v[rng() % v.size()];
            sum += median(w);
        }
        return std::exp(sum / double(logs.size()));
    };
    std::vector<double> draws(1000);
    for (double& d : draws) d = total(true);
    std::sort(draws.begin(), draws.end());
    return {draws[25], total(false), draws[974]};
}

// Settings of the person running this must not change what is measured.
inline void clean_environment() {
    setenv("FTLC_NOCACHE", "1", 1);
    unsetenv("FTLC_CACHE");
    unsetenv("SDKROOT");
}
