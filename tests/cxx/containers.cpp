// Containers with elements of many sizes, algorithms, ranges, allocators and smart pointers.
#include <algorithm>
#include <array>
#include <bitset>
#include <cstdio>
#include <deque>
#include <forward_list>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <memory_resource>
#include <numeric>
#include <queue>
#include <random>
#include <ranges>
#include <set>
#include <span>
#include <stack>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

using u64 = unsigned long;
template <class T> u64 key(const T& t) { return u64(t); }
template <> u64 key(const std::string& s) { u64 h = s.size(); for (unsigned char c : s) h = h * 131 + c; return h; }
struct Rgb { unsigned char r, g, b; auto operator<=>(const Rgb&) const = default; };
template <> u64 key(const Rgb& c) { return c.r * 65536ul + c.g * 256 + c.b; }
struct [[gnu::packed]] Packed { char c; int i; bool operator<(const Packed& o) const { return i != o.i ? i < o.i : c < o.c; } bool operator==(const Packed& o) const { return i == o.i && c == o.c; } };
template <> u64 key(const Packed& p) { return u64(p.i) * 256 + (unsigned char)p.c; }
template <class T> struct Make { static T from(unsigned n) { return T(n); } };
template <> struct Make<std::string> { static std::string from(unsigned n) { return std::string(n % 40, char('a' + n % 26)) + std::to_string(n); } };
template <> struct Make<Rgb> { static Rgb from(unsigned n) { return {(unsigned char)n, (unsigned char)(n >> 5), (unsigned char)(n >> 11)}; } };
template <> struct Make<Packed> { static Packed from(unsigned n) { return {char(n & 63), int(n >> 3)}; } };
template <class R> [[gnu::noinline]] u64 sum(const R& r) { u64 h = 7; for (const auto& x : r) h = h * 1000003 + key(x); return h; }
struct Counts { static inline long live = 0; };
template <class T> struct Alloc { // counts what is not given back
    using value_type = T;
    Alloc() = default;
    template <class U> Alloc(const Alloc<U>&) {}
    T* allocate(std::size_t n) { Counts::live += long(n); return std::allocator<T>().allocate(n); }
    void deallocate(T* p, std::size_t n) { Counts::live -= long(n); std::allocator<T>().deallocate(p, n); }
    bool operator==(const Alloc&) const { return true; }
};

template <class T> void sequences(const char* what) {
    std::mt19937 random(5);
    auto next = [&] { return Make<T>::from(random() % 5000); };
    std::vector<T, Alloc<T>> v;
    std::deque<T, Alloc<T>> d;
    std::list<T, Alloc<T>> l;
    std::set<T, std::less<T>, Alloc<T>> set;
    for (int k = 0; k < 700; ++k) {
        T x = next();
        v.push_back(x), k % 3 ? d.push_back(x) : d.push_front(x), k % 2 ? l.push_back(x) : l.push_front(x), set.insert(x);
        if (k % 7 == 0) v.insert(v.begin() + long(random() % v.size()), next());
        if (k % 11 == 0) v.erase(v.begin() + long(random() % v.size())), d.pop_front(), set.erase(set.begin());
    }
    std::printf("%s: %lx %lx %lx %lx ", what, sum(v), sum(d), sum(l), sum(set));
    auto copy = v;
    std::sort(copy.begin(), copy.end());
    std::printf("%d %lx ", std::equal_range(copy.begin(), copy.end(), copy[300]).first <= copy.begin() + 300, sum(copy));
    copy.erase(std::unique(copy.begin(), copy.end()), copy.end());
    copy = v, std::stable_sort(copy.begin(), copy.end(), [](const T& a, const T& b) { return key(a) % 16 < key(b) % 16; }), std::printf("%lx ", sum(copy));
    std::nth_element(copy.begin(), copy.begin() + 99, copy.end()), std::printf("%lx ", key(copy[99]));
    std::make_heap(copy.begin(), copy.end()), std::pop_heap(copy.begin(), copy.end()), std::printf("%lx ", key(copy.back()));
    std::rotate(d.begin(), d.begin() + 100, d.end()), std::reverse(d.begin() + 3, d.end() - 4), l.sort(), l.unique(), l.reverse();
    std::vector<T> merged;
    std::set_symmetric_difference(set.begin(), set.end(), l.rbegin(), l.rend(), std::back_inserter(merged));
    std::printf("%lx %lx %zu\n", sum(d), sum(l), merged.size());
}
template <class K, class V> void maps(const char* what) {
    std::mt19937 random(9);
    std::map<K, V> tree;
    std::unordered_map<u64, V> hash;
    std::multimap<K, int> multi;
    for (int k = 0; k < 900; ++k) {
        unsigned n = random() % 300;
        if (k % 5 == 4) tree.erase(Make<K>::from(n)), hash.erase(n);
        else tree[Make<K>::from(n)] = Make<V>::from(k), hash.insert_or_assign(n, Make<V>::from(k)), multi.emplace(Make<K>::from(n % 20), k);
    }
    u64 h = 0, g = 0;
    for (const auto& [k, v] : tree) h = h * 31 + key(k) + key(v) * 7;
    for (const auto& [k, v] : hash) g += k * key(v);
    auto [from, to] = multi.equal_range(Make<K>::from(7));
    for (; from != to; ++from) h = h * 31 + u64(from->second);
    auto node = tree.extract(tree.begin());
    std::printf("%s: %zu %lx %zu %lx %d %zu\n", what, tree.size(), h, hash.size(), g, tree.contains(node.key()), std::size_t(std::distance(tree.lower_bound(Make<K>::from(150)), tree.end())) );
}

int main() {
    sequences<unsigned char>("u8"), sequences<short>("i16"), sequences<int>("int"), sequences<double>("double"), sequences<std::string>("string"), sequences<Rgb>("rgb"), sequences<Packed>("packed");
    maps<int, unsigned char>("int u8"), maps<std::string, std::string>("string string"), maps<short, double>("short double"), maps<Rgb, Packed>("rgb packed");
    std::printf("%ld live\n", Counts::live);

    namespace views = std::views;
    auto squares = views::iota(1, 50) | views::filter([](int n) { return n % 3 == 1; }) | views::transform([](int n) { return n * n; });
    std::printf("%d ", std::ranges::fold_left(squares | views::take(7) | views::drop(2), 0, std::plus()));
    for (auto part : views::iota(0, 10) | views::chunk_by([](int a, int b) { return b % 4; })) std::printf("[%d..%d] ", part.front(), *std::ranges::prev(part.end()));
    std::vector<int> v(20);
    std::iota(v.begin(), v.end(), -5);
    std::ranges::sort(v, std::greater(), [](int n) { return n * n % 17; });
    for (auto [a, b] : views::zip(v, v | views::reverse) | views::take(3)) std::printf("%d/%d ", a, b);
    std::string split;
    for (auto w : views::split(std::string_view("a,bc,,def"), ',')) split += "<" + std::string(w.begin(), w.end()) + ">";
    std::printf("%s %d %d\n", split.c_str(), std::reduce(v.begin(), v.end()), std::ranges::max(v, {}, [](int n) { return -n; }));

    std::priority_queue<std::pair<int, std::string>> queue;
    for (const char* s : {"one", "three", "seventeen", "x"}) queue.emplace(int(std::string(s).size()), s);
    std::printf("%s %zu ", queue.top().second.c_str(), queue.size());
    std::vector<bool> bits(130);
    for (std::size_t k = 0; k < 130; k += 3) bits[k] = !bits[k / 2];
    std::bitset<100> set("1011001");
    set <<= 60, set.flip(3);
    std::printf("%ld %zu %lx ", long(std::count(bits.begin(), bits.end(), true)), set.count(), (set >> 58).to_ulong());
    char room[4000];
    std::pmr::monotonic_buffer_resource pool(room + 1, sizeof room - 1); // from an odd address
    std::pmr::vector<std::pmr::string> texts(&pool);
    std::pmr::map<char, long> letters(&pool);
    for (int k = 0; k < 12; ++k) texts.emplace_back(std::size_t(k * 3), char('a' + k)), letters[char('z' - k)] += k * 1000000007l;
    std::printf("%s %zu %ld\n", texts[11].c_str(), texts[5].size(), letters['r']);
    int plain[] = {5, 1, 4};
    std::span<int> span(plain);
    std::ranges::sort(span.subspan(1)), std::ranges::next_permutation(span);
    std::printf("%d%d%d ", plain[0], plain[1], plain[2]);
    std::forward_list<short> forward{3, 1, 2};
    forward.sort(), forward.insert_after(forward.begin(), 9);
    for (short s : forward) std::printf("%d ", s);
    std::unique_ptr<int[], void (*)(int*)> owned(new int[3]{7, 8, 9}, [](int* p) { std::printf("deleted %d ", p[2]), delete[] p; });
    struct Node : std::enable_shared_from_this<Node> { std::weak_ptr<Node> up; std::shared_ptr<Node> down; char c; Node(char c) : c(c) {} ~Node() { std::printf("~%c ", c); } };
    auto top = std::make_shared<Node>('t');
    top->down = std::allocate_shared<Node>(Alloc<Node>(), 'd'), top->down->up = top->shared_from_this();
    std::shared_ptr<char> part(top, &top->c);
    std::printf("%ld %c ", top.use_count(), top->down->up.lock()->c), top.reset(), std::printf("%c ", *part), part.reset();
    std::array<std::array<short, 3>, 2> grid{{{1, 2, 3}, {4, 5, 6}}}, other = grid;
    std::swap(grid[0], other[1]), std::printf("%d %d ", grid[0][2], other < grid);
    owned.reset(), std::puts("");
}
