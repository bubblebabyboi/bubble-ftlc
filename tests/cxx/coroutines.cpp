// Coroutines: generators, tasks that wait for each other, exceptions through them, large frames, and frames destroyed early.
#include <coroutine>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <exception>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#define APART [[gnu::noinline]]
struct Say { int n; explicit Say(int n) : n(n) { std::printf("+%d ", n); } Say(const Say&) = delete; ~Say() { std::printf("-%d ", n); } };
static long frames = 0;

template <class T> struct Gen {
    struct promise_type {
        const T* now = nullptr;
        std::exception_ptr error;
        Gen get_return_object() { return Gen(std::coroutine_handle<promise_type>::from_promise(*this)); }
        std::suspend_always initial_suspend() noexcept { return {}; }
        std::suspend_always final_suspend() noexcept { return {}; }
        std::suspend_always yield_value(const T& v) noexcept { now = &v; return {}; }
        void return_void() {}
        void unhandled_exception() { error = std::current_exception(); }
        static void* operator new(std::size_t n) { return ++frames, std::malloc(n); }
        static void operator delete(void* p) { --frames, std::free(p); }
    };
    std::coroutine_handle<promise_type> h;
    explicit Gen(std::coroutine_handle<promise_type> h) : h(h) {}
    Gen(Gen&& o) noexcept : h(std::exchange(o.h, nullptr)) {}
    ~Gen() { if (h) h.destroy(); }
    bool next() { h.resume(); if (h.promise().error) std::rethrow_exception(std::exchange(h.promise().error, nullptr)); return !h.done(); }
    const T& operator*() const { return *h.promise().now; }
    struct Iter { Gen* g; void operator++() { if (!g->next()) g = nullptr; } const T& operator*() const { return **g; } bool operator!=(std::default_sentinel_t) const { return g; } };
    Iter begin() { return {next() ? this : nullptr}; }
    std::default_sentinel_t end() { return {}; }
};
template <class T> struct Task {
    struct promise_type {
        std::optional<T> value;
        std::exception_ptr error;
        std::coroutine_handle<> waits = std::noop_coroutine();
        Task get_return_object() { return Task(std::coroutine_handle<promise_type>::from_promise(*this)); }
        std::suspend_always initial_suspend() noexcept { return {}; }
        struct Final { bool await_ready() noexcept { return false; } std::coroutine_handle<> await_suspend(std::coroutine_handle<promise_type> h) noexcept { return h.promise().waits; } void await_resume() noexcept {} };
        Final final_suspend() noexcept { return {}; }
        template <class U> void return_value(U&& v) { value.emplace(std::forward<U>(v)); }
        void unhandled_exception() { error = std::current_exception(); }
    };
    std::coroutine_handle<promise_type> h;
    explicit Task(std::coroutine_handle<promise_type> h) : h(h) {}
    Task(Task&& o) noexcept : h(std::exchange(o.h, nullptr)) {}
    ~Task() { if (h) h.destroy(); }
    bool await_ready() { return false; }
    std::coroutine_handle<> await_suspend(std::coroutine_handle<> from) { h.promise().waits = from; return h; }
    T await_resume() { if (h.promise().error) std::rethrow_exception(h.promise().error); return std::move(*h.promise().value); }
};
static std::deque<std::coroutine_handle<>> ready;
struct Later { bool await_ready() { return false; } void await_suspend(std::coroutine_handle<> h) { ready.push_back(h); } void await_resume() {} };
template <class T> T run(Task<T> t) { t.h.resume(); while (!ready.empty()) { auto h = ready.front(); ready.pop_front(); h.resume(); } return t.await_resume(); }

APART Gen<int> count(int from, int to) { Say s(from); for (int k = from; k < to; ++k) co_yield k; }
APART Gen<long> fib() { for (long a = 0, b = 1;; a = std::exchange(b, a + b)) co_yield a; }
APART Gen<std::string> words(std::string text, char at) {
    std::string word;
    for (char c : text) if (c == at) { co_yield word; word.clear(); } else word += c;
    co_yield word + "!";
}
struct Tree { int n; std::unique_ptr<Tree> left, right; };
APART Gen<int> walk(const Tree* t) { if (!t) co_return; for (int n : walk(t->left.get())) co_yield n; co_yield t->n; for (int n : walk(t->right.get())) co_yield n; }
// Much stays alive in the frame: numbers of every kind, an over-aligned object and a large one.
APART Gen<double> many(signed char a, short b, int c, long d, float e, double f, bool g, unsigned char h) {
    double room[300];
    alignas(16) char aligned[24] = "aligned";
    for (int k = 0; k < 300; ++k) room[k] = k * f;
    for (int k = 0; k < 5; ++k) {
        a += 40, b *= 3, c -= k, d <<= 3, e /= 2, f = -f, g = !g, h -= 100, aligned[k]++;
        co_yield a + b + c + double(d) + e + f + g + h + room[k * 70] + aligned[k] + double(reinterpret_cast<unsigned long>(aligned) % 16);
    }
}
APART Task<int> leaf(int n) { if (n == 7) throw std::string("seven"); co_await Later{}; co_return n * n; }
APART Task<long> sum(int n) { long s = 0; for (int k = 0; k < n; ++k) { Say guard(k); s += co_await leaf(k); } co_return s; }
APART Task<int> deep(int n) { if (!n) co_return 0; int below = co_await deep(n - 1); co_return below + 1; }
APART Task<std::string> caught(int n) {
    std::string r;
    try { r = std::to_string(co_await sum(n)); } catch (const std::string& s) { r = "caught " + s; }
    co_await Later{};
    co_return r + " after";
}
APART Gen<int> fails(int at) { Say s(100); for (int k = 0;; ++k) { if (k == at) throw k; co_yield k; } }

int main() {
    for (int n : count(3, 6)) std::printf("%d ", n);
    { auto g = count(10, 20); g.next(), g.next(), std::printf("%d early ", *g); }
    { auto never = count(30, 40); }
    std::puts("");
    for (long n : fib()) { if (n > 5000) break; std::printf("%ld ", n); }
    for (const std::string& w : words("a text,of several words,long enough for the heap", ',')) std::printf("[%s] ", w.c_str());
    std::puts("");
    Tree tree{4, std::make_unique<Tree>(Tree{2, std::make_unique<Tree>(Tree{1}), std::make_unique<Tree>(Tree{3})}), std::make_unique<Tree>(Tree{6, std::make_unique<Tree>(Tree{5})})};
    for (int n : walk(&tree)) std::printf("%d ", n);
    for (double d : many(1, 2, 3, 4, 5, 0.5, true, 7)) std::printf("%g ", d);
    std::puts("");
    std::printf("= %ld\n", run(sum(5)));
    std::printf("= %d\n", run(deep(20000)));
    for (int n : {3, 9}) std::printf("= %s\n", run(caught(n)).c_str());
    try { for (int n : fails(3)) std::printf("%d ", n); } catch (int n) { std::printf("threw %d ", n); }
    std::vector<Gen<long>> all;
    for (int k = 0; k < 50; ++k) all.push_back(fib());
    long total = 0;
    for (int round = 0; round < 20; ++round) for (auto& g : all) g.next(), total += *g;
    all.clear();
    auto lambda = [](int n) -> Gen<int> { while (n--) co_yield n * 3; };
    for (int n : lambda(4)) total = total * 10 + n;
    std::printf("%ld, %ld frames\n", total, frames);
}
