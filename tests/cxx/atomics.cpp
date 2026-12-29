// Atomic objects of every size, and threads that need them: counters, a lock, a queue, waiting, once, shared pointers.
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <functional>
#include <future>
#include <latch>
#include <barrier>
#include <memory>
#include <mutex>
#include <semaphore>
#include <shared_mutex>
#include <string>
#include <thread>
#include <vector>

#define APART [[gnu::noinline]]
template <class T> APART void whole(const char* what, T a, T b, T c) {
    struct { char before = 1; std::atomic<T> x; char after = 2; } s;
    std::atomic<T>& x = s.x;
    x.store(a);
    T old = x.exchange(b), wrong = c;
    bool no = x.compare_exchange_strong(wrong, a), yes = x.compare_exchange_strong(wrong, c, std::memory_order_acq_rel, std::memory_order_relaxed);
    T now = x.load(std::memory_order_acquire), weak = now;
    while (!x.compare_exchange_weak(weak, a, std::memory_order_release, std::memory_order_relaxed)) {}
    std::printf("%s: %d %d %d %d %d %d %d ", what, old == a, no, yes, wrong == b, now == c, x == a, s.before + s.after);
}
template <class T> APART void number(const char* what) {
    whole<T>(what, T(1), T(-2), T(100));
    std::atomic<T> x[5]; // the neighbours must stay as they are
    for (auto& e : x) e = T(-1);
    T r[] = {x[1].fetch_add(T(120)), x[1].fetch_sub(T(7), std::memory_order_relaxed), T(x[1] += 100), T(x[1] -= 3)};
    long sum = 0;
    for (T v : r) sum = sum * 3 + long(v);
    if constexpr (std::is_integral_v<T>) sum += long(x[1]++) + long(--x[1]) + long(x[1].fetch_and(T(0x5c))) * 5 + long(x[1].fetch_or(T(0x83), std::memory_order_acquire)) * 7 + long(x[1].fetch_xor(T(0xff))) * 11;
    T plain[3] = {T(3), T(4), T(5)};
    std::atomic_ref<T> ref(plain[1]);
    ref += 6, ref.fetch_sub(2);
    std::printf("%ld %g %g %g %g %g\n", sum, double(x[0]), double(x[1]), double(x[2]), double(plain[0] + plain[1] * 100), double(plain[2]));
}
struct Three { char c[3]; bool operator==(const Three&) const = default; };
struct Pair { int a, b; bool operator==(const Pair&) const = default; };
struct Twelve { int a, b, c; bool operator==(const Twelve&) const = default; };
struct Wide { long a, b; bool operator==(const Wide&) const = default; };
struct Large { long a[5]; bool operator==(const Large&) const = default; };
enum class Kind : short { a = 1, b, c };

template <class F> void on_threads(int n, F f) { std::vector<std::jthread> t; for (int k = 0; k < n; ++k) t.emplace_back(f, k); }

struct Queue {
    std::mutex mu; std::condition_variable ready; std::deque<int> items; bool done = false;
    void put(int n) { { std::lock_guard lock(mu); items.push_back(n); } ready.notify_one(); }
    void end() { { std::lock_guard lock(mu); done = true; } ready.notify_all(); }
    bool take(int& n) { std::unique_lock lock(mu); ready.wait(lock, [&] { return done || !items.empty(); }); if (items.empty()) return false; n = items.front(), items.pop_front(); return true; }
};

int main() {
    number<signed char>("i8"), number<unsigned char>("u8"), number<short>("i16"), number<unsigned short>("u16"), number<int>("i32"), number<unsigned>("u32");
    number<long>("i64"), number<unsigned long>("u64"), number<float>("f32"), number<double>("f64");
    whole<bool>("bool", true, false, true), whole<Kind>("enum", Kind::a, Kind::b, Kind::c), whole<Pair>("pair", {1, 2}, {3, 4}, {5, 6}), std::puts("");
    whole<Three>("3 bytes", {1, 2, 3}, {4, 5, 6}, {7, 8, 9}), whole<Twelve>("12 bytes", {1, 2, 3}, {4, 5, 6}, {7, 8, 9});
    whole<Wide>("16 bytes", {1, 2}, {3, 4}, {5, 6}), whole<Large>("40 bytes", {1, 2}, {3, 4}, {5, 6}), std::puts("");
    int row[10];
    std::atomic<int*> p = row;
    ++p, p += 4, p.fetch_sub(2);
    std::atomic_flag flag;
    std::printf("%d %d %d\n", int(p - row), flag.test_and_set(), flag.test_and_set() + flag.test());

    std::atomic<char> small[4] = {};
    std::atomic<long> big = 0;
    std::atomic<double> real = 0;
    std::atomic<Wide> wide{};
    on_threads(4, [&](int k) {
        for (int n = 0; n < 3000; ++n) {
            ++small[k % 2], small[2 + k % 2].fetch_xor(char(n)), big += k, real.fetch_add(0.5);
            Wide old = wide;
            while (!wide.compare_exchange_weak(old, {old.a + 1, old.b - 2})) {}
        }
    });
    std::printf("%d %d %d %d %ld %g %ld %ld\n", int(small[0]) & 255, int(small[1]) & 255, small[2] == 0, small[3] == 0, big.load(), real.load(), wide.load().a, wide.load().b);

    std::atomic_flag spin;
    std::mutex mutex;
    std::shared_mutex shared;
    std::once_flag once;
    long guarded[3] = {}, made = 0;
    on_threads(4, [&](int k) {
        std::call_once(once, [&] { ++made; });
        for (int n = 0; n < 2000; ++n) {
            while (spin.test_and_set(std::memory_order_acquire)) std::this_thread::yield();
            guarded[0] += n, spin.clear(std::memory_order_release);
            { std::scoped_lock lock(mutex); guarded[1] += k; }
            if (n % 8) { std::shared_lock lock(shared); if (guarded[2] < 0) std::puts("?"); } else { std::unique_lock lock(shared); ++guarded[2]; }
        }
    });
    std::printf("%ld %ld %ld %ld\n", guarded[0], guarded[1], guarded[2], made);

    Queue queue;
    std::atomic<long> sum = 0;
    std::counting_semaphore<3> slots(3);
    std::latch all(3);
    {
        std::jthread makes([&] { for (int k = 1; k <= 500; ++k) queue.put(k); queue.end(); });
        on_threads(3, [&](int) { for (int n; queue.take(n);) { slots.acquire(), sum += n, slots.release(); } all.count_down(); });
    }
    all.wait();
    int rounds = 0;
    std::barrier meet(3, [&]() noexcept { ++rounds; });
    on_threads(3, [&](int) { for (int k = 0; k < 20; ++k) meet.arrive_and_wait(); });
    std::printf("%ld %d ", sum.load(), rounds);

    std::atomic<int> turn = 0;
    on_threads(3, [&](int k) { for (int n = k; n < 60; n += 3) { for (int t; (t = turn) != n;) turn.wait(t); turn = n + 1, turn.notify_all(); } });
    std::printf("%d ", turn.load());
    auto later = std::async(std::launch::async, [] { return std::string("later"); });
    std::promise<int> promise;
    std::jthread fails([&] { try { throw 5; } catch (...) { promise.set_exception(std::current_exception()); } });
    try { promise.get_future().get(); } catch (int n) { std::printf("%d ", n); }
    std::printf("%s ", later.get().c_str());
    std::packaged_task<long(long)> task([](long n) { return n * n; });
    task(12), std::printf("%ld ", task.get_future().get());

    auto strong = std::make_shared<std::string>("shared");
    std::weak_ptr<std::string> weak = strong;
    on_threads(4, [strong](int) { for (int k = 0; k < 2000; ++k) { auto copy = strong; if (copy->size() != 6) std::puts("?"); } });
    std::printf("%ld %d ", strong.use_count(), weak.expired()), strong.reset(), std::printf("%d ", weak.lock() == nullptr);
    std::condition_variable_any never;
    std::jthread stops([&](std::stop_token stop) { std::unique_lock lock(mutex); never.wait(lock, stop, [] { return false; }); });
    std::printf("%d\n", stops.request_stop());
    using namespace std::chrono_literals;
    const auto start = std::chrono::steady_clock::now();
    std::this_thread::sleep_for(2ms);
    std::timed_mutex timed;
    timed.lock();
    std::jthread([&] { std::printf("%d\n", timed.try_lock_for(1ms)); }).join();
    std::printf("%d\n", std::chrono::steady_clock::now() - start >= 3ms);
}
