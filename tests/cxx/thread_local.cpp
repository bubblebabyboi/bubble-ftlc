// Thread-local objects: numbers of every size, a constructor and a destructor in each thread, and one inside a function.
#include <cstdio>
#include <thread>
#include <vector>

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
    long results[4];
    std::printf("%ld %ld ", use(1), use(2));
    for (int k = 0; k < 4; ++k) std::thread([&, k] { use(k), results[k] = use(k + 1); }).join();
    for (long r : results) std::printf("%ld ", r);
    std::printf("%ld %d\n", use(3), Local::gone);
}
