// What runs before main and after it, statics in functions, and thread-local objects.
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <thread>
#include <vector>

struct Say {
    const char* name;
    int n;
    Say(const char* name, int n) : name(name), n(n) { std::printf("+%s%d ", name, n); }
    ~Say() { std::printf("-%s%d ", name, n); }
};
extern Say second;
Say first("first", second.n + 1); // second is not constructed yet
Say second("second", 2);
constinit int constant = 40;
int computed = constant + second.n;
double table[4] = {double(computed), 0.5 * computed, 0, -1};
const std::map<std::string, int> words{{"one", 1}, {"two", 2}, {"three", 3}};
template <int N> struct Length { static inline int value = int(std::to_string(N).size()) * N; };
inline const std::string number = std::to_string(1234567);
inline const std::string text = "a string that does not fit into the object itself " + number;
static Say* const pointers[] = {&first, &second, nullptr};
namespace { Say hidden("hidden", 3); }

[[gnu::noinline]] int next() { static int n = std::printf("once "); return ++n; }
[[gnu::noinline]] Say& lazy(int n) { static Say s("lazy", n); return s; }
[[gnu::noinline]] int fails(int n) { static int v = n < 2 ? throw n : n * 10; return v; }

struct Local {
    long sum = 5;
    alignas(16) char c[40]{};
    static inline int gone = 0;
    ~Local() { gone += int(sum); }
};
thread_local Local local;
thread_local int plain = 7, zero;
thread_local char small = 3;
thread_local short pair[3] = {1, 2, 3};
thread_local std::vector<int> list{1, 2};
[[gnu::noinline]] long use(int k) {
    thread_local int calls = k * 100;
    local.sum += k, local.c[k] = char(k), plain += k, zero -= k, small += 1, pair[k % 3] += 5;
    list.push_back(k), ++calls;
    return local.sum * 1000000 + plain * 10000 + zero * 100 + small + pair[0] + pair[1] + pair[2] + long(list.size()) + calls + long(reinterpret_cast<unsigned long>(&local) % 16);
}

int main() {
    std::printf("| %d %g %g %d %d %d %s\n", computed, table[0], table[1], words.at("three"), Length<250>::value, pointers[1]->n, text.c_str());
    for (int k = 0; k < 3; ++k) std::printf("%d ", next());
    std::printf("%d %d ", lazy(8).n, lazy(9).n);
    for (int k = 0; k < 4; ++k) try { std::printf("%d ", fails(k)); } catch (int e) { std::printf("no%d ", e); }
    std::puts("");
    long results[4];
    std::printf("%ld %ld ", use(1), use(2));
    for (int k = 0; k < 4; ++k) std::thread([&, k] { use(k), results[k] = use(k + 1); }).join();
    for (long r : results) std::printf("%ld ", r);
    std::printf("%ld %d\n", use(3), Local::gone);
    std::atexit([] { std::printf("atexit "); });
    static Say last("last", 4);
}
