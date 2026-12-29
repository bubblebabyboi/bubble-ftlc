// What runs before main and after it, and statics in functions.
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>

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

int main() {
    std::printf("| %d %g %g %d %d %d %s\n", computed, table[0], table[1], words.at("three"), Length<250>::value, pointers[1]->n, text.c_str());
    for (int k = 0; k < 3; ++k) std::printf("%d ", next());
    std::printf("%d %d ", lazy(8).n, lazy(9).n);
    for (int k = 0; k < 4; ++k) try { std::printf("%d ", fails(k)); } catch (int e) { std::printf("no%d ", e); }
    std::puts("");
    std::atexit([] { std::printf("atexit "); });
    static Say last("last", 4);
}
