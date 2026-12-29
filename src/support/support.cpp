// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <fcntl.h>
#include <sys/mman.h>
#if defined(__linux__)
#include <sys/prctl.h>
#endif
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <thread>

#include "support/common.h"
#include "support/parallel.h"

namespace Ftl {

#if defined(__APPLE__) && defined(__aarch64__) && defined(__clang__)
// The first call comes from the first `new`, before there is a second thread.
[[gnu::noinline, gnu::cold]] ThreadState& make_thread_state() {
    if (!thread_state_key) {
        pthread_key_t key;
        if (pthread_key_create(&key, nullptr) != 0) std::abort();
        thread_state_key = key;
    }
    void* p = pthread_getspecific(thread_state_key);
    // Never freed: what a thread destroys at its end still gives its memory back here.
    if (!p && (!(p = std::calloc(1, sizeof(ThreadState))) || pthread_setspecific(thread_state_key, p) != 0)) std::abort();
    return *static_cast<ThreadState*>(p);
}
#else
thread_local constinit ThreadState thread_state{};
#endif
namespace {
char* map_aligned_chunks(usize n) {
    constexpr usize size = arena_chunk_size;
    usize len = n * size;
    void* m = mmap(nullptr, len + size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (m == MAP_FAILED) return nullptr;
    uptr at = reinterpret_cast<uptr>(m), aligned = (at + size - 1) & ~(size - 1);
    if (aligned > at) munmap(m, aligned - at);
    munmap(reinterpret_cast<void*>(aligned + len), at + size - aligned);
    madvise(reinterpret_cast<void*>(aligned), len, MADV_HUGEPAGE);
    return reinterpret_cast<char*>(aligned);
}
Mutex& chunk_mutex() {
    // Never destroyed: other threads still come here for memory while the process exits.
    alignas(Mutex) static char at[sizeof(Mutex)];
    static Mutex& mu = *new (at) Mutex;
    return mu;
}
// Chunks that were given back. Their pages are in memory already: whoever takes one has no page faults.
struct ReleasedChunk { ReleasedChunk* next; };
ReleasedChunk* released_chunks = nullptr;
bool keep_released_chunks = true;
void* take_released_chunk() {
    Guard lock(chunk_mutex());
    ReleasedChunk* c = released_chunks;
    if (c) released_chunks = c->next;
    return c;
}
// After fork() the pages may be shared with the other process, and a write would copy them.
void forget_released_chunks() { released_chunks = nullptr, keep_released_chunks = false; }
void* map_chunk() {
    constexpr usize per_region = 16;
    static char* next = nullptr;
    static usize left = 0;
    {
        Guard lock(chunk_mutex());
        if (!left && (next = map_aligned_chunks(per_region))) left = per_region;
        if (left) {
            void* r = next;
            next += arena_chunk_size;
            --left;
            return r;
        }
    }
    if (char* m = map_aligned_chunks(1)) return m;
    fatal("out of memory");
}

thread_local bool in_job = false;
struct ChunkPrefetch {
    static constexpr usize ahead = 2;
    std::condition_variable wanted;
    Vec<void*> ready;
    usize taken = 0;
    Mutex mu;
    bool started = false;
};
ChunkPrefetch& chunk_prefetch() {
    // Not with `new`: that may ask for a chunk, and come back here.
    alignas(ChunkPrefetch) static char at[sizeof(ChunkPrefetch)];
    static ChunkPrefetch* c = new (at) ChunkPrefetch;
    return *c;
}
int job_request = 0, job_count = 0;
thread_local bool prefetching = false;
void* chunk_prefetcher(void*) {
    ChunkPrefetch& c = chunk_prefetch();
    for (;;) {
        {
            std::unique_lock<Mutex> lock(c.mu);
            c.wanted.wait(lock, [&] { return c.ready.size() < min(ChunkPrefetch::ahead, c.taken); });
        }
        char* m = static_cast<char*>(map_chunk());
        for (usize o = 0; o < arena_chunk_size; o += 4096) reinterpret_cast<volatile char*>(m)[o] = 0;
        Guard lock(c.mu);
        c.ready.push_back(m);
    }
}
}

#if defined(__APPLE__) && !defined(__FTLC__)
// A page fault takes half a microsecond on macOS and more, and the thread that compiles would take most of them. Another
// thread takes them ahead of it: the one that main() began on if it has nothing else to do. Two were not faster.
extern "C" const char mach_header_start __asm("__mh_execute_header");
namespace {
constexpr usize host_page = 16384;
// Nothing here may allocate: the allocator gets its chunks through it.
struct MemoryHelper {
    struct Range {
        char* at;
        char* end;
        bool file;
    };
    static constexpr usize max_todo = 24, piece = 16 * host_page;
    std::condition_variable wanted, idle;
    // The last one is the next one.
    Range todo[max_todo];
    usize ntodo = 0;
    Range busy{};
    void* spare = nullptr;
    Mutex mu;
    // `first`: the thread that main() began on does it. Otherwise one is started.
    bool started = false, first = false, no_spare = false, over = false;
    Atomic<bool> begin{false};
    void add(const void* p, usize n, bool file) {
        char* at = static_cast<char*>(const_cast<void*>(p));
        if (n && ntodo < max_todo) todo[ntodo++] = {at, at + n, file};
    }
};
MemoryHelper& memory_helper() {
    alignas(MemoryHelper) static char at[sizeof(MemoryHelper)];
    static MemoryHelper* h = new (at) MemoryHelper;
    return *h;
}
void touch_file(const char* from, const char* to) {
    volatile char sink = 0;
    for (const char* p = from; p < to; p += host_page) sink = sink + *p;
}
void* touch_pages(void*) {
    MemoryHelper& h = memory_helper();
    std::unique_lock<Mutex> lock(h.mu);
    for (;;) {
        h.wanted.wait(lock, [&] { return h.ntodo || h.no_spare || h.over; });
        if (h.over) return nullptr;
        if (!h.ntodo) {
            h.no_spare = false;
            lock.unlock();
            void* m = map_chunk();
            lock.lock();
            h.spare = m;
            h.add(m, arena_chunk_size, false);
            continue;
        }
        MemoryHelper::Range &r = h.todo[h.ntodo - 1], &b = h.busy;
        // Memory is written from the start on, maybe already: come from the other end.
        if (r.file) b = {r.at, min(r.end, r.at + h.piece), true}, r.at = b.end;
        else b = {usize(r.end - r.at) > h.piece ? r.end - h.piece : r.at, r.end, false}, r.end = b.at;
        if (r.at == r.end) --h.ntodo;
        lock.unlock();
        if (b.file) touch_file(b.at, b.end);
        // The owner may be writing here already: add nothing, atomically.
        else for (char* p = b.at; p < b.end; p += host_page) __atomic_fetch_add(p, char(0), __ATOMIC_RELAXED);
        lock.lock();
        b = {};
        h.idle.notify_all();
    }
}
template <typename F> void ask_helper(const F& add) {
    MemoryHelper& h = memory_helper();
    bool start;
    {
        Guard lock(h.mu);
        add(h);
        start = !exchange(h.started, true);
        h.no_spare |= start;
    }
    h.begin.store(true, std::memory_order_release);
    pthread_t t;
    if (!start || h.first) h.wanted.notify_one();
    else if (pthread_create(&t, nullptr, touch_pages, nullptr) == 0) pthread_detach(t);
}
// What the first thread does while the one with the large stack works.
void help_with_pages() {
    if (!memory_helper().first) return;
    // A compile begins at once: stay awake for it.
    for (int k = 0; k < 4000 && !memory_helper().begin.load(std::memory_order_acquire); ++k) __builtin_ia32_pause();
    touch_pages(nullptr);
}
void end_help_with_pages() {
    MemoryHelper& h = memory_helper();
    Guard lock(h.mu);
    h.over = true;
    h.wanted.notify_one();
}
}
void touch_ahead(void* p, usize n) {
    if (!prefetching || jobs() <= 1 || !n) return;
    ask_helper([&](MemoryHelper& h) { h.add(p, n, false); });
}
void stop_touching(void* p, usize n) {
    MemoryHelper& h = memory_helper();
    const char *from = static_cast<char*>(p), *to = from + n;
    std::unique_lock<Mutex> lock(h.mu);
    usize w = 0;
    for (usize i = 0; i < h.ntodo; ++i)
        if (h.todo[i].at >= to || from >= h.todo[i].end) h.todo[w++] = h.todo[i];
    h.ntodo = w;
    h.idle.wait(lock, [&] { return h.busy.at >= to || from >= h.busy.end; });
}
void load_file_ahead(std::initializer_list<StringView> parts) {
    if (jobs() <= 1) return;
    ask_helper([&](MemoryHelper& h) {
        for (usize k = parts.size(); k-- > 0;) h.add(parts.begin()[k].data(), parts.begin()[k].size(), true);
    });
}
StringView own_code(usize from, usize to) {
    return {&mach_header_start + from * host_page, (to - from) * host_page};
}
extern "C" {
extern const char constants_start __asm("section$start$__TEXT$__const"), strings_start __asm("section$start$__TEXT$__cstring");
extern const char strings_end __asm("section$end$__TEXT$__cstring"), data_start __asm("section$start$__DATA$__data");
}
void load_start_ahead(StringView index, const char* tables) {
    // Before the options are known, so without jobs(), which remembers its answer.
    const char* asked = std::getenv("FTLC_JOBS");
    if (asked && std::atoi(asked) == 1) return;
    auto range = [](const char* from, const char* to) { return StringView(from, from < to ? usize(to - from) : 0); };
    // Between the first strings and the last ones is the source of the library.
    const StringView parts[] = {range(&strings_end - 14 * host_page, &data_start),
                                range(tables, &strings_start + 3 * host_page),
                                range(&constants_start, &constants_start + 2 * host_page), index, own_code(16, 64)};
    ask_helper([&](MemoryHelper& h) {
        for (usize k = std::size(parts); k-- > 0;) h.add(parts[k].data(), parts[k].size(), true);
    });
}
void forget_page_helpers() {
    forget_released_chunks();
    new (&memory_helper()) MemoryHelper;
}
static void* new_touched_chunk() {
    MemoryHelper& h = memory_helper();
    void* m = nullptr;
    {
        Guard lock(h.mu);
        swap(m, h.spare);
        if (m) h.no_spare = true;
    }
    if (m) h.wanted.notify_one();
    else touch_ahead(m = map_chunk(), arena_chunk_size);
    return m;
}
#else
void touch_ahead(void*, usize) {}
void stop_touching(void*, usize) {}
void load_file_ahead(std::initializer_list<StringView>) {}
StringView own_code(usize, usize) { return {}; }
void load_start_ahead(StringView, const char*) {}
void forget_page_helpers() { forget_released_chunks(); }
static void help_with_pages() {}
static void end_help_with_pages() {}
#endif

void enable_arena_chunk_prefault() { prefetching = true; }

void release_arena_chunk(void* m, usize size, bool reuse) {
    if (size == arena_chunk_size && reuse && keep_released_chunks) {
        // The helper may still touch its pages, which changes nothing in them.
        Guard lock(chunk_mutex());
        released_chunks = new (m) ReleasedChunk{released_chunks};
        return;
    }
    if (size == arena_chunk_size) {
        stop_touching(m, size);
        munmap(m, size);
        return;
    }
    std::free(m);
}

void* new_arena_chunk(usize size) {
    if (size != arena_chunk_size) {
        if (void* m = std::malloc(size)) return m;
        fatal("out of memory");
    }
    if (void* m = take_released_chunk()) return m;
#if defined(__APPLE__) && !defined(__FTLC__)
    if (prefetching && jobs() > 1) return new_touched_chunk();
#endif
    if (prefetching) {
        ChunkPrefetch& c = chunk_prefetch();
        void* m = nullptr;
        bool start;
        {
            Guard lock(c.mu);
            start = ++c.taken >= 4 && !c.started && job_count > 1;
            c.started |= start;
            if (!c.ready.empty()) m = take_back(c.ready);
        }
        pthread_t t;
        if (start && pthread_create(&t, nullptr, chunk_prefetcher, nullptr) == 0) pthread_detach(t);
        c.wanted.notify_one();
        if (m) return m;
    }
    return map_chunk();
}

namespace {
struct Pool {
    std::condition_variable start, done;
    const Function<void()>* job = nullptr;
    usize slots = 0, running = 0, started = 0;
    CpuMask place{};
    Mutex mu;
    u32 placed = 0;
};
Pool& pool() {
    static Pool* p = new Pool;
    return *p;
}
thread_local u32 worker_placed = 0;
void pin_thread(const CpuMask& m) {
#if defined(__linux__)
    sched_setaffinity(0, sizeof m, reinterpret_cast<const cpu_set_t*>(m.data()));
#else
    static_cast<void>(m);
#endif
}
constexpr usize worker_stack = usize{256} << 20;
void* pool_worker(void*) {
    set_stack_floor(worker_stack);
    alternate_signal_stack();
    Pool& p = pool();
    std::unique_lock<Mutex> lock(p.mu);
    for (;;) {
        p.start.wait(lock, [&] { return p.slots > 0; });
        --p.slots;
        const Function<void()>* job = p.job;
        bool move = p.placed != worker_placed;
        CpuMask m = move ? p.place : CpuMask{};
        worker_placed = p.placed;
        lock.unlock();
        if (move) pin_thread(m);
        in_job = true;
        (*job)();
        in_job = false;
        lock.lock();
        if (--p.running == 0) p.done.notify_one();
    }
}
void* create_workers(void* n) {
    for (usize k = reinterpret_cast<usize>(n); k > 0; --k) {
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setstacksize(&attr, worker_stack);
        pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
        pthread_t t;
        bool made = pthread_create(&t, &attr, pool_worker, nullptr) == 0;
        pthread_attr_destroy(&attr);
        if (!made) break;
    }
    return nullptr;
}
int front_group = 0;
usize group_threads = 0;
CpuMask allowed_cpus{};
void place_threads(Pool& p, const CpuMask& m) {
    p.place = m, ++p.placed;
    pin_thread(m);
}
#if defined(__linux__)
bool place_front_end(Pool& p) {
    char path[96], text[256] = {};
    int cpu = sched_getcpu();
    std::snprintf(path, sizeof path, "/sys/devices/system/cpu/cpu%d/cache/index3/shared_cpu_list", cpu);
    if (sched_getaffinity(0, sizeof allowed_cpus, reinterpret_cast<cpu_set_t*>(allowed_cpus.data())) != 0) return false;
    if (std::FILE* f = std::fopen(path, "r")) {
        if (!std::fgets(text, sizeof text, f)) text[0] = 0;
        std::fclose(f);
    }
    CpuMask g = cache_group(allowed_cpus, cpu, text, jobs());
    group_threads = 0;
    for (u64 w : g) group_threads += usize(std::popcount(w));
    if (group_threads) place_threads(p, g);
    return group_threads > 0;
}
#else
bool place_front_end(Pool&) { return false; }
#endif
}

void front_end_cache_group(bool on) {
    if (front_group != 2) front_group = on;
    else if (!on) {
        Guard lock(pool().mu);
        place_threads(pool(), allowed_cpus);
        front_group = 0;
    }
}
bool in_parallel_job() { return in_job; }
thread_local jmp_buf* worker_fatal_jmp = nullptr;
template <class F>
static void catch_worker_fatal(F&& fn) {
    if (worker_fatal_jmp) return fn();
    jmp_buf here;
    u32 n_undo = this_thread().undo_log.n;
    if (!setjmp(here)) {
        worker_fatal_jmp = &here;
        fn();
    } else this_thread().undo_log.replay(n_undo);
    worker_fatal_jmp = nullptr;
}
void run_on_workers(usize extra, const Function<void()>& job) {
    if (in_job) return job();
    Pool& p = pool();
    bool everyone;
    {
        Guard lock(p.mu);
        if (front_group == 1 && extra >= 2) front_group = place_front_end(p) ? 2 : 0;
        if (front_group == 2) extra = min(extra, group_threads - 1);
        if (p.started < extra) {
            void* n = reinterpret_cast<void*>(extra - p.started);
            pthread_t t;
            if (pthread_create(&t, nullptr, create_workers, n) == 0) pthread_detach(t);
            else create_workers(n);
            p.started = extra;
        }
        p.job = &job;
        p.slots = p.running = extra;
        everyone = extra == p.started;
    }
    if (everyone) p.start.notify_all();
    else
        for (usize k = 0; k < extra; ++k) p.start.notify_one();
    in_job = true;
    job();
    in_job = false;
    std::unique_lock<Mutex> lock(p.mu);
    p.running -= p.slots;
    p.slots = 0;
    p.done.wait(lock, [&] { return p.running == 0; });
}

DeferredTask* TaskQueue::defer(Function<void()> fn) {
    if (!threads_) {
        fn();
        return nullptr;
    }
    std::unique_lock<Mutex> lock(mu_);
    usize i = published_.load(std::memory_order_relaxed);
    if (i / block >= max_blocks) {
        lock.unlock();
        fn();
        return nullptr;
    }
    if (!blocks_[i / block]) blocks_[i / block].reset(new DeferredTask[block]);
    DeferredTask* t = &blocks_[i / block][i % block];
    t->fn = std::move(fn);
    pending_.fetch_add(1, std::memory_order_seq_cst);
    published_.store(i + 1, std::memory_order_seq_cst);
    if (!spinning_.load(std::memory_order_seq_cst) && sleeping_.load(std::memory_order_seq_cst)) queued_.notify_one();
    return t;
}
void TaskQueue::run(DeferredTask& t) {
    jmp_buf* outer = worker_fatal_jmp;
    jmp_buf here;
    volatile bool failed = false;
    u32 n_undo = this_thread().undo_log.n;
    if (setjmp(here)) failed = true, this_thread().undo_log.replay(n_undo);
    else {
        worker_fatal_jmp = &here;
        t.fn();
    }
    worker_fatal_jmp = outer;
    t.state.store(2, std::memory_order_seq_cst);
    if (waiting_.load(std::memory_order_seq_cst)) {
        Guard lock(mu_);
        done_.notify_all();
    }
    item_done();
    if (failed && outer) longjmp(*outer, 1);
}
void TaskQueue::wait(DeferredTask* t) {
    if (!t || t->state.load(std::memory_order_acquire) == 2) return;
    u8 queued = 0;
    if (t->state.compare_exchange_strong(queued, 1, std::memory_order_acquire)) return run(*t);
    for (int k = 0; k < 2000; ++k) {
        if (t->state.load(std::memory_order_acquire) == 2) return;
#if defined(__aarch64__) && !defined(__FTLC__)
        __asm__ __volatile__("yield" ::: "memory");
#else
        __builtin_ia32_pause();
#endif
    }
    std::unique_lock<Mutex> lock(mu_);
    waiting_.fetch_add(1, std::memory_order_seq_cst);
    done_.wait(lock, [&] { return t->state.load(std::memory_order_seq_cst) == 2; });
    waiting_.fetch_sub(1, std::memory_order_relaxed);
}
void TaskQueue::item_done() {
    if (pending_.fetch_sub(1, std::memory_order_seq_cst) == 1 && sleeping_.load(std::memory_order_seq_cst)) {
        Guard lock(mu_);
        queued_.notify_all();
    }
}
bool TaskQueue::take() {
    usize i = next_.load(std::memory_order_acquire);
    if (i >= published_.load(std::memory_order_acquire)) return false;
    if (!next_.compare_exchange_weak(i, i + 1, std::memory_order_acq_rel)) return true;
    if (i + 1 < published_.load(std::memory_order_acquire) && sleeping_.load(std::memory_order_acquire))
        queued_.notify_one();
    DeferredTask& t = blocks_[i / block][i % block];
    u8 queued = 0;
    if (t.state.compare_exchange_strong(queued, 1, std::memory_order_acquire)) run(t);
    return true;
}
void TaskQueue::wake() {
    if (!spinning_.load(std::memory_order_seq_cst) && sleeping_.load(std::memory_order_seq_cst)) {
        Guard lock(mu_);
        queued_.notify_one();
    }
}
void TaskQueue::help() {
    bool spun = false;
    for (;;) {
        if ((ready.load(std::memory_order_acquire) && run_ready()) || take()) {
            spun = false;
            continue;
        }
        if (pending_.load(std::memory_order_acquire) == 0) return;
        if (!spun && spinning_.fetch_add(1, std::memory_order_acq_rel) < 2) {
            spun = true;
            for (int k = 0;
                 k < 4000 && next_.load(std::memory_order_acquire) >= published_.load(std::memory_order_acquire)
                 && !ready.load(std::memory_order_relaxed) && pending_.load(std::memory_order_acquire) != 0;
                 ++k) {
#if defined(__aarch64__) && !defined(__FTLC__)
                __asm__ __volatile__("yield" ::: "memory");
#else
                __builtin_ia32_pause();
#endif
            }
            spinning_.fetch_sub(1, std::memory_order_acq_rel);
            continue;
        }
        if (!spun) spinning_.fetch_sub(1, std::memory_order_acq_rel);
        std::unique_lock<Mutex> lock(mu_);
        sleeping_.fetch_add(1, std::memory_order_seq_cst);
        queued_.wait(lock, [&] {
            return next_.load(std::memory_order_seq_cst) < published_.load(std::memory_order_seq_cst)
                || ready.load(std::memory_order_seq_cst) || pending_.load(std::memory_order_seq_cst) == 0;
        });
        sleeping_.fetch_sub(1, std::memory_order_relaxed);
    }
}

static int cgroup_cpus() {
    char line[4096];
    String path;
    if (std::FILE* f = std::fopen("/proc/self/cgroup", "r")) {
        while (std::fgets(line, sizeof line, f))
            if (std::strncmp(line, "0::", 3) == 0) path = String(line + 3, std::strcspn(line + 3, "\n"));
        std::fclose(f);
    }
    if (path.empty() || path[0] != '/') return 0;
    int best = 0;
    for (;;) {
        if (std::FILE* f = std::fopen(("/sys/fs/cgroup" + path + "/cpu.max").c_str(), "r")) {
            long long quota = 0, period = 0;
            if (std::fgets(line, sizeof line, f) && std::sscanf(line, "%lld %lld", &quota, &period) == 2 && quota > 0
                && period > 0) {
                int n = int(max<long long>(1, (quota + period - 1) / period));
                best = best ? min(best, n) : n;
            }
            std::fclose(f);
        }
        if (path == "/") return best;
        usize slash = path.rfind('/');
        path.resize(slash ? slash : 1);
    }
}

void set_jobs(int n) { job_request = std::clamp(n, 1, 256), job_count = 0; }
void use_one_job() { job_count = 1; }
void use_all_jobs() { job_count = 0; }
static int address_space_jobs() {
    rlimit rl{};
    if (getrlimit(RLIMIT_AS, &rl) != 0 || rl.rlim_cur == RLIM_INFINITY) return 256;
    return int(min<u64>(1 + rl.rlim_cur / 2 / worker_stack, 256));
}
int jobs() {
    if (!job_count && job_request) job_count = min(job_request, address_space_jobs());
    if (!job_count) {
        CpuMask m{};
        int cpus = 0, cores = 0;
        if (sched_getaffinity(0, sizeof m, reinterpret_cast<cpu_set_t*>(m.data())) == 0) {
            int first = -1;
            for (usize w = 0; w < m.size(); ++w) {
                if (first < 0 && m[w]) first = int(w * 64) + std::countr_zero(m[w]);
                cpus += std::popcount(m[w]);
            }
            char path[96], text[256] = {};
            std::snprintf(path, sizeof path, "/sys/devices/system/cpu/cpu%d/topology/thread_siblings_list", first);
            if (std::FILE* f = first >= 0 ? std::fopen(path, "r") : nullptr) {
                if (!std::fgets(text, sizeof text, f)) text[0] = 0;
                std::fclose(f);
            }
            int per_core = 0;
            CpuMask s = cpu_list(text);
            for (usize w = 0; w < m.size(); ++w) per_core += std::popcount(s[w] & m[w]);
            cores = per_core > 1 ? (cpus + per_core - 1) / per_core : cpus;
        }
        if (cpus <= 0) cores = cpus = int(std::thread::hardware_concurrency());
        if (int q = cgroup_cpus(); q > 0 && (cpus <= 0 || q < cpus)) cpus = q, cores = min(cores, q);
        const char* e = std::getenv("FTLC_JOBS");
        int n = e && *e ? std::atoi(e) : cores;
        job_count = std::clamp(cpus > 0 ? min(n, cpus) : n, 1, address_space_jobs());
    }
    return job_count;
}
static const char* min_parallel_work_env() {
    static const char* e = [] {
        const char* v = std::getenv("FTLC_MIN_PARALLEL_WORK");
        return v && *v ? v : nullptr;
    }();
    return e;
}
static Atomic<u64> stated_work{0};
static bool small_program = false;
void state_program(u64 work) { small_program = work < small_program_work && !min_parallel_work_env(); }
bool small_unit_rule(u64 work) {
    return !min_parallel_work_env() && !small_program
        && stated_work.fetch_add(work, std::memory_order_relaxed) + work < thread_cutoff;
}
u64 min_parallel_work() {
    static u64 w = min_parallel_work_env() ? std::strtoull(min_parallel_work_env(), nullptr, 10) : 500 * work_ns;
    return small_program ? ~u64{0} : w;
}

bool loop_stats_on = false;
static Mutex loop_stats_mu;
static LoopStats loop_stats_now;
LoopStats loop_stats() {
    Guard lock(loop_stats_mu);
    return loop_stats_now;
}
u64 loop_clock() {
    return u64(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                std::chrono::steady_clock::now().time_since_epoch()).count());
}
void note_loop(u64 work, usize threads, u64 start) {
    if (in_parallel_job()) return;
    u64 took = loop_clock() - start;
    Guard lock(loop_stats_mu);
    LoopStats& s = loop_stats_now;
    ++s.loops, s.threaded += threads > 1, s.work += work, s.took += took;
}

void parallel_for_erased(const Vec<u32>& order, u64 work, void (*fn)(void*, u32), void* ctx) {
    usize n = order.size(), t = thread_count(n, work);
    u64 start = loop_stats_on ? loop_clock() : 0;
    if (t <= 1) {
        for (usize k = 0; k < n; ++k) fn(ctx, order[k]);
    } else {
        Atomic<usize> next{0};
        run_on_workers(t - 1, [&] {
            for (usize k; (k = next.fetch_add(1, std::memory_order_relaxed)) < n;)
                catch_worker_fatal([&] { fn(ctx, order[k]); });
        });
        report_worker_fatal();
    }
    if (loop_stats_on) note_loop(work, t, start);
}
void parallel_team_erased(usize threads, u64 work, void (*fn)(void*), void* ctx) {
    u64 start = loop_stats_on ? loop_clock() : 0;
    if (threads <= 1) {
        fn(ctx);
    } else {
        run_on_workers(threads - 1, [&] { catch_worker_fatal([&] { fn(ctx); }); });
        report_worker_fatal();
    }
    if (loop_stats_on) note_loop(work, threads, start);
}
Vec<u32> by_cost(Vec<u64>& c, u64& total) {
    total = 0;
    auto bucket = [](u64 x) -> u32 {
        if (x < 4) return 255 - u32(x);
        u32 w = 63 - u32(__builtin_clzll(x));
        return 255 - (w * 4 + u32(x >> (w - 2) & 3));
    };
    u32 start[257] = {};
    for (u64& x : c) total += x, x = bucket(x), ++start[x + 1];
    for (u32 k = 0; k < 256; ++k) start[k + 1] += start[k];
    Vec<u32> order(c.size());
    for (usize i = 0; i < c.size(); ++i) order[start[c[i]]++] = u32(i);
    return order;
}

#if defined(__linux__)
SmallPages::SmallPages(bool on) : on_(on && prctl(PR_GET_THP_DISABLE, 0, 0, 0, 0) == 0) {
    if (on_) prctl(PR_SET_THP_DISABLE, 1, 0, 0, 0);
}
SmallPages::~SmallPages() {
    if (on_) prctl(PR_SET_THP_DISABLE, 0, 0, 0, 0);
}
void SmallPages::keep(void* p, usize bytes) const {
    uptr at = (reinterpret_cast<uptr>(p) + 4095) & ~uptr{4095};
    if (on_ && bytes > 8192) madvise(reinterpret_cast<void*>(at), (bytes - 4096) & ~usize{4095}, MADV_NOHUGEPAGE);
}
#else
SmallPages::SmallPages(bool) : on_(false) {}
SmallPages::~SmallPages() {}
void SmallPages::keep(void*, usize) const {}
#endif

void prefault(void* p, usize bytes) {
    constexpr usize block = usize{2} << 20;
    if (bytes < 2 * block || jobs() <= 1) return;
    char* c = static_cast<char*>(p);
    usize skew = reinterpret_cast<uptr>(p) & (block - 1), n = (skew + bytes + block - 1) / block;
    Vec<u32> order = iota_order(n);
    parallel_for(order, bytes / 64 * work_ns, [&](u32 k) {
        for (usize o = k ? usize{k} * block - skew : 0, e = min(bytes, (usize{k} + 1) * block - skew); o < e; o += 4096)
            c[o] = 0;
    });
}

void set_stack_floor(usize stack_size) {
    char probe = 0;
    usize reserve = min(usize{4} << 20, stack_size / 2);
    uptr at = reinterpret_cast<uptr>(&probe);
    this_thread().stack_floor = stack_size > reserve && at > stack_size ? at - (stack_size - reserve) : 0;
}
void stack_overflow(SrcLoc loc) {
    this_thread().stack_floor = 0;
    this_thread().soft_depth = 0;
    recover_jmp = nullptr;
    fatal(loc, "expressions or statements nested too deeply in this function (they exceed the compiler's stack)");
}
namespace {
struct LargeStackCall {
    int (*fn)(void*);
    void* arg;
    usize bytes;
    int result;
};
void* large_stack_entry(void* p) {
    LargeStackCall* c = static_cast<LargeStackCall*>(p);
    set_stack_floor(c->bytes);
    c->result = c->fn(c->arg);
    if (resumed) {
        // This is the only thread that came along when the process forked.
        if (at_resumed_end) at_resumed_end(c->result);
        std::fflush(nullptr);
        _exit(c->result);
    }
    end_help_with_pages();
    return nullptr;
}
}
void alternate_signal_stack() {
    stack_t ss{};
    ss.ss_size = usize{64} << 10;
#if !defined(__wasi__)
    if ((ss.ss_sp = std::malloc(ss.ss_size))) sigaltstack(&ss, nullptr);
#else
    static_cast<void>(ss);
#endif
}
int run_with_large_stack(usize bytes, int (*fn)(void*), void* arg) {
    LargeStackCall c{fn, arg, bytes, 0};
#if defined(__APPLE__) && !defined(__FTLC__)
    memory_helper().first = !memory_helper().started;
#endif
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, bytes);
    pthread_t t;
    bool made = pthread_create(&t, &attr, large_stack_entry, &c) == 0;
    pthread_attr_destroy(&attr);
    if (!made) {
        forget_page_helpers();
        rlimit rl{};
        bool limited = getrlimit(RLIMIT_STACK, &rl) == 0 && rl.rlim_cur != RLIM_INFINITY;
        set_stack_floor(limited ? usize(rl.rlim_cur) : usize{8} << 20);
        return fn(arg);
    }
    help_with_pages();
    pthread_join(t, nullptr);
    return c.result;
}

Interner global_interner;
u32 Interner::add_trial(StringView s, u64 h) {
    TrialNames& t = *this_thread().trial_names;
    for (usize k = t.names.size(); k-- > 0;)
        if (t.names[k].second == h && t.names[k].first == s) return t.base + u32(k);
    if (t.names.size() == t.room) end_trial();
    char* copy = static_cast<char*>(arena().alloc(s.size() + 1, 1));
    std::memcpy(copy, s.data(), s.size());
    copy[s.size()] = 0;
    u32 id = t.base + u32(t.names.size());
    t.names.push_back({StringView(copy, s.size()), h});
    names_.data()[id - nbase_] = t.names.back().first;
    return id;
}

void UndoLog::grow() {
    cap = cap ? cap * 2 : 64;
    at = static_cast<Entry*>(std::realloc(at, cap * sizeof(Entry)));
    if (!at) fatal("out of memory");
}

void append_shown_name(String& out, StringView name) {
    auto digit = [](char c) { return c >= '0' && c <= '9'; };
    for (usize at = 0; (at = name.find('@', at)) != StringView::npos;) {
        if (at + 1 >= name.size() || !digit(name[at + 1])) {
            ++at;
            continue;
        }
        out.append(name.substr(0, at));
        for (++at; at < name.size() && digit(name[at]);) ++at;
        name.remove_prefix(at);
        at = 0;
    }
    out.append(name);
}

String* output_copy = nullptr;
String (*before_writing)(InitList<StringView> parts, bool executable) = nullptr;
bool read_regular_file(const String& path, String& out, int open_flags, bool any_kind) {
    int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC | open_flags);
    if (fd < 0) return false;
    bool ok = read_fd(fd, out, any_kind);
    ::close(fd);
    return ok;
}
bool read_fd(int fd, String& out, bool any_kind) {
    struct stat st = {};
    bool ok = ::fstat(fd, &st) == 0 && (any_kind || S_ISREG(st.st_mode)) && !S_ISDIR(st.st_mode);
    if (!ok && st.st_mode) errno = S_ISDIR(st.st_mode) ? EISDIR : EINVAL;
    out.clear();
    if (ok)
        out.resize_and_overwrite(S_ISREG(st.st_mode) ? usize(st.st_size) + 1 : 0, [](char*, usize m) { return m; });
    usize n = 0;
    while (ok) {
        if (n == out.size()) out.resize(n + 16384);
        ssize_t k = ::read(fd, out.data() + n, out.size() - n);
        if (k > 0) n += usize(k);
        else if (k == 0) break;
        else ok = errno == EINTR;
    }
    out.resize(n);
    return ok;
}

int write_all(int fd, StringView bytes) {
    for (usize done = 0; done < bytes.size();) {
        ssize_t n = ::write(fd, bytes.data() + done, bytes.size() - done);
        if (n > 0) done += usize(n);
        else if (n == 0) return ENOSPC;
        else if (errno != EINTR) return errno;
    }
    return 0;
}
String temp_root() {
    const char* t = std::getenv("TMPDIR");
    struct stat st;
    return t && *t && ::stat(t, &st) == 0 && S_ISDIR(st.st_mode) && ::access(t, W_OK | X_OK) == 0 ? String(t) : "/tmp";
}

static int open_temp(const String& base, const char* tag, int mode, String& tmp) {
    for (int n = 0;; ++n) {
        char name[48];
        std::snprintf(name, sizeof name, "%s.%d.%d", tag, int(::getpid()), n);
        tmp = base + name;
        int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, mode);
        if (fd >= 0 || errno != EEXIST || n == 99) return fd;
    }
}
int write_file_atomically(const String& path, StringView bytes, bool make_dirs) {
    usize slash = path.rfind('/');
    String tmp, dir = path.substr(0, slash + 1);
    int fd = open_temp(dir, ".ftlc-tmp", 0666, tmp);
    if (fd < 0 && errno == ENOENT && make_dirs && slash != String::npos) {
        for (usize at = 1; at <= slash; ++at)
            if (at == slash || path[at] == '/') ::mkdir(path.substr(0, at).c_str(), 0777);
        fd = open_temp(dir, ".ftlc-tmp", 0666, tmp);
    }
    if (fd < 0) return errno;
    int err = write_all(fd, bytes);
    if (::close(fd) != 0 && !err) err = errno;
    if (!err && ::rename(tmp.c_str(), path.c_str()) != 0) err = errno;
    if (err) ::unlink(tmp.c_str());
    return err;
}

static int open_file_number(StringView path) {
    if (path == "/dev/stdout") return 1;
    if (path == "/dev/stderr") return 2;
    for (StringView dir : {StringView("/dev/fd/"), StringView("/proc/self/fd/")})
        if (path.starts_with(dir) && path.size() > dir.size() && path.size() < dir.size() + 8
            && path.find_first_not_of("0123456789", dir.size()) == StringView::npos)
            return std::atoi(path.data() + dir.size());
    return -1;
}
void write_output_file(const char* path, InitList<StringView> parts, bool executable) {
    const String made = before_writing ? before_writing(parts, executable) : String();
    if (output_copy)
        for (StringView p : parts) output_copy->append(p);
    // An ordinary compile says it, or may write there.
    auto failed = [&](const char* what, int e) {
        if (resumed) _exit(not_now);
        fatal("cannot {} output file '{}': {}", what, path, std::strerror(e));
    };
    auto put_all = [&](int fd) {
        for (StringView p : parts)
            if (int e = write_all(fd, p)) return e;
        return 0;
    };
    struct stat st;
    bool exists = ::stat(path, &st) == 0;
    int own = open_file_number(path);
    if (!made.empty()) {
        if (own < 0 && (!exists || S_ISREG(st.st_mode)) && ::rename(made.c_str(), path) == 0) return;
        ::unlink(made.c_str());
    }
    if (own >= 0 || (exists && !S_ISREG(st.st_mode))) {
        std::fflush(nullptr);
        int fd = own >= 0 ? own : ::open(path, O_WRONLY | O_TRUNC | O_CLOEXEC);
        int err = fd < 0 ? errno : put_all(fd);
        if (own < 0 && fd >= 0 && ::close(fd) != 0 && !err) err = errno;
        if (err) failed("write", err);
        return;
    }
    String tmp, dir(path, StringView(path).rfind('/') + 1);
    int fd = open_temp(dir, ".ftlc-out", executable ? 0777 : 0666, tmp);
    if (fd < 0) failed("open", errno);
    int err = put_all(fd);
    if (::close(fd) != 0 && !err) err = errno;
#if defined(__linux__)
#if defined(__aarch64__) || defined(__riscv)
    constexpr long sys_renameat2 = 276;
#else
    constexpr long sys_renameat2 = 316;
#endif
    if (!err && exists && ::syscall(sys_renameat2, AT_FDCWD, tmp.c_str(), AT_FDCWD, path, 2 ) == 0) {
        ::unlink(tmp.c_str());
        return;
    }
#else
    static_cast<void>(exists);
#endif
    if (err || ::rename(tmp.c_str(), path) != 0) {
        int e = err ? err : errno;
        ::unlink(tmp.c_str());
        failed("write", e);
    }
}

String current_dir() {
    char b[4096];
    return getcwd(b, sizeof b) ? String(b) : String();
}

}

#include "support/diag_options.cpp"
#include "support/diag_render.cpp"
#include "support/diag.cpp"
#include "support/fixit.cpp"

#if defined(__SANITIZE_ADDRESS__)
#define FTLC_SYSTEM_MALLOC 1
#endif
#if defined(__GNUC__) && !defined(__FTLC__) && !defined(FTLC_SYSTEM_MALLOC)
#include <new>
#ifdef FTLC_POISON_FREE
#include <malloc.h>
#endif
namespace {
using Ftl::ThreadHeap;
using FreeBlock = ThreadHeap::FreeBlock;
constexpr usize small_max = ThreadHeap::small_max, small_classes = ThreadHeap::small_classes;
constexpr usize medium_max = ThreadHeap::medium_max;

// A block of `cls` that takes `size` bytes with its header, or null if that would give up much of the present chunk.
inline void* take_block(usize cls, usize size) {
    ThreadHeap& t = Ftl::this_thread().heap;
    if (FreeBlock* b = t.free_list[cls]) {
        t.free_list[cls] = b->next;
        return b;
    }
    if (usize(t.end - t.at) < size) {
        constexpr usize chunk = Ftl::arena_chunk_size;
        if (cls > small_classes && usize(t.end - t.at) > chunk / 8) return nullptr;
        t.at = static_cast<char*>(Ftl::new_arena_chunk());
        t.end = t.at + chunk;
    }
    char* h = t.at;
    t.at += size;
    *reinterpret_cast<usize*>(h) = cls;
    return h + 16;
}
[[gnu::noinline]] void* allocate_large(usize n) {
    if (n <= medium_max) {
        const usize power = usize(std::bit_width(n - 1)), quarter = usize{1} << (power - 3);
        const usize quarters = (n + quarter - 1) / quarter;
        const usize cls = small_classes + 4 * (power - usize(std::bit_width(small_max))) + quarters - 4;
        if (void* p = take_block(cls, quarters * quarter + 16)) return p;
    }
    char* h = n + 16 < n ? nullptr : static_cast<char*>(std::malloc(n + 16));
    if (!h) throw std::bad_alloc();
    *reinterpret_cast<usize*>(h) = 0;
    return h + 16;
}
inline void* ftl_allocate(usize n) {
    if (n == 0) n = 1;
    if (n > small_max) return allocate_large(n);
    const usize cls = (n + 15) >> 4;
    return take_block(cls, (cls << 4) + 16);
}
#if defined(__GNUC__) && !defined(__clang__) && !defined(__FTLC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif
inline void ftl_release(void* p) {
    if (!p) return;
#if defined(__clang__)
    // Clang knows what operator new gives and that nothing is in front of it: where only this function is inlined, it would
    // take the header for undefined.
    __asm__("" : "+r"(p));
#endif
    char* h = static_cast<char*>(p) - 16;
    usize cls = *reinterpret_cast<usize*>(h);
#ifdef FTLC_POISON_FREE
    std::memset(p, 0xA5, !cls ? malloc_usable_size(h) - 16 : cls <= small_classes ? cls << 4 : small_max);
#endif
    if (cls == 0) {
        std::free(h);
        return;
    }
    FreeBlock* b = static_cast<FreeBlock*>(p);
    FreeBlock*& list = Ftl::this_thread().heap.free_list[cls];
    b->next = list;
    list = b;
}
}
void* operator new(usize n) { return ftl_allocate(n); }
void* operator new[](usize n) { return ftl_allocate(n); }
void* operator new(usize n, const std::nothrow_t&) noexcept {
    try { return ftl_allocate(n); } catch (...) { return nullptr; }
}
void* operator new[](usize n, const std::nothrow_t&) noexcept {
    try { return ftl_allocate(n); } catch (...) { return nullptr; }
}
void operator delete(void* p) noexcept { ftl_release(p); }
void operator delete[](void* p) noexcept { ftl_release(p); }
void operator delete(void* p, usize) noexcept { ftl_release(p); }
void operator delete[](void* p, usize) noexcept { ftl_release(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { ftl_release(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { ftl_release(p); }
#if defined(__GNUC__) && !defined(__clang__) && !defined(__FTLC__)
#pragma GCC diagnostic pop
#endif
#endif
