// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

// What templates ask about classes, and when. FTLC gave another answer to each of these once, without a message.
#include <algorithm>
#include <cstdio>
#include <functional>
#include <thread>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

template <class T, class = void> struct has_size : std::false_type {};
template <class T> struct has_size<T, std::void_t<decltype(std::declval<const T&>().size())>> : std::true_type {};

// The initializer of an inline static member is read when something uses it: here the derived class is finished by then.
template <class D> struct Base {
    static constexpr bool sized = has_size<D>::value;
    static constexpr int bytes[] = {sizeof(D), 1};
    inline static const char* text = has_size<D>::value ? "sized" : "not sized";
    struct Inner { static constexpr bool sized = has_size<D>::value; };
    template <class T> struct Other { static constexpr bool both = has_size<D>::value && has_size<T>::value; };
};
template <class T> struct Vec : Base<Vec<T>> { int size() const { return 3; } T data[3]; };
template <class R> int count(const R& r) {
    if constexpr (has_size<R>::value) return r.size();
    else return -1;
}

// One that would be an error, and that nothing uses.
template <class T> struct Unused { static constexpr int bad = T::none; static constexpr int good = 5; };
template <class T, class = void> struct names_bad : std::false_type {};
template <class T> struct names_bad<T, std::void_t<decltype(T::bad)>> : std::true_type {};

// Given another value after the class was made.
template <class T> struct Given { static constexpr int value = 1; };
Given<char> made;
template <> constexpr int Given<char>::value = 7;

// Done once when the program starts, not again for each thread.
static int steps;
template <class T> struct Counted { inline static int at = ++steps; };
thread_local int seen = Counted<long>::at + 10;
// Registered by a function that nothing calls.
template <class D> struct Registered { inline static bool done = D::enter(); };
struct Plugin : Registered<Plugin> {
    static bool enter() { return std::puts("plugin"), true; }
    void unused() { (void)done; }
};

static void late_members() {
    Vec<int> v;
    std::printf("%d %d %d %s %d %d\n", Vec<int>::sized, count(v), v.bytes[0], v.text, Vec<int>::Inner::sized,
                Base<Vec<char>>::Other<Vec<int>>::both);
    std::printf("%d %d %d\n", Unused<int>::good, names_bad<Unused<int>>::value, Given<char>::value);
    int there = 0;
    std::thread([&] { there = seen; }).join();
    std::printf("%d %d %d\n", seen, there, Counted<long>::at);
}

// Whether a private member can be used does not depend on who asks first: only on the template itself and its class.
template <class T, class = void> struct has_impl : std::false_type {};
template <class T> struct has_impl<T, std::void_t<decltype(std::declval<T&>().impl())>> : std::true_type {};
template <class T, class = void> constexpr bool impl_var = false;
template <class T> constexpr bool impl_var<T, std::void_t<decltype(std::declval<T&>().impl())>> = true;
template <class T> concept Impl = requires(T& t) { t.impl(); };
template <class T, class = decltype(std::declval<T&>().impl())> int impl_default(int) { return 1; }
template <class T> int impl_default(...) { return 0; }
template <class T> requires requires(T& t) { t.impl(); } int impl_clause(int) { return 1; }
template <class T> int impl_clause(...) { return 0; }
template <class T, class = void> struct befriended : std::false_type {};
template <class T> struct befriended<T, std::void_t<decltype(std::declval<T&>().impl())>> : std::true_type {};
template <class T> int answers() {
    return has_impl<T>::value + impl_var<T> * 10 + Impl<T> * 100 + impl_default<T>(0) * 1000 + impl_clause<T>(0) * 10000;
}
template <int> class Private {
    int impl() { return 1; }
    template <class T> friend int answers_friend();
    template <class, class> friend struct befriended;
    template <class T, class = void> struct inside : std::false_type {};
    template <class T> struct inside<T, std::void_t<decltype(std::declval<T&>().impl())>> : std::true_type {};

public:
    int answers_member() {
        return has_impl<Private>::value + impl_var<Private> * 10 + Impl<Private> * 100 + impl_default<Private>(0) * 1000
            + impl_clause<Private>(0) * 10000;
    }
    friend int answers_inside(Private p) { return Impl<Private> + p.impl() * 10; }
    static int own() { return inside<Private>::value; }
};
template <class T> int answers_friend() {
    return has_impl<T>::value + impl_var<T> * 10 + Impl<T> * 100 + impl_default<T>(0) * 1000 + impl_clause<T>(0) * 10000;
}

static void private_members() {
    std::printf("%d %d %d\n", answers_friend<Private<1>>(), answers<Private<1>>(), Private<1>().answers_member());
    std::printf("%d %d\n", Private<2>().answers_member(), answers<Private<2>>());
    std::printf("%d %d\n", answers<Private<3>>(), answers_friend<Private<3>>());
    std::printf("%d %d %d\n", answers_inside(Private<4>()), Private<4>::own(), befriended<Private<4>>::value);
}

// noexcept and the initializers of members are for the finished class. So are member classes of a base class template.
template <class T> concept HasRun = requires(T t) { t.run(); };
struct Early {
    void before() noexcept(HasRun<Early>) {}
    struct In {
        int member = HasRun<Early> + has_size<Early>::value;
        void f() noexcept(has_size<Early>::value) {}
        void g(int a = HasRun<Early>) { std::printf("%d ", a); }
    };
    void run() {}
    int size() const { return 1; }
};
template <class D> struct Runs {
    int member = HasRun<D> + has_size<D>::value;
    Runs() noexcept(HasRun<D>) {}
    void declared() noexcept(has_size<D>::value);
    struct In {
        enum { runs = HasRun<D>, bytes = sizeof(D) };
        int get() const;
    };
    using Alias = In;
};
template <class D> int Runs<D>::In::get() const { return runs + 10; }
struct Runner : Runs<Runner> {
    void run() {}
    int size() const { return 1; }
    int more[3];
};

struct Never;  // is not defined anywhere, so nothing waits for it
template <class Tag> struct Tagged {
    void yes() noexcept(std::is_same_v<Tag, Never>) {}
    void no() noexcept(std::is_same_v<Tag, int>) {}
};

static void unfinished_classes() {
    std::printf("%d %d\n", noexcept(Tagged<Never>().yes()), noexcept(Tagged<Never>().no()));
    Early::In().g();
    std::printf("%d %d %d %d\n", Early::In().member, noexcept(Early().before()), noexcept(std::declval<Early::In&>().f()),
                HasRun<Early>);
    std::printf("%d %d %d\n", Runner().member, std::is_nothrow_default_constructible_v<Runner>,
                noexcept(std::declval<Runner&>().declared()));
    std::printf("%d %d %d\n", int(Runner::In::runs), Runner::In::bytes == sizeof(Runner), Runner::Alias().get());
}

// A function that is declared after the template is found through its arguments only.
template <class T> constexpr bool can_later = requires(T t) { later(t); };
template <class T> int calls_later(T t) {
    if constexpr (requires { later(t); }) return later(t);
    return 0;
}
int later(int) { return 1; }
int later(Runner) { return 2; }

static void later_functions() {
    std::printf("%d %d %d %d\n", can_later<int>, can_later<Runner>, calls_later(1), calls_later(Runner()));
}

// Algorithms of std::ranges by their short names, with {} and members as arguments.
namespace short_names { using std::ranges::max_element; using std::ranges::stable_sort; }
using short_names::stable_sort;
struct Item { int rank, id; };

static void short_range_names() {
    using std::ranges::find;
    std::vector<Item> items{{2, 0}, {1, 1}, {2, 2}, {0, 3}};
    stable_sort(items, {}, &Item::rank);
    for (const Item& i : items) std::printf("%d ", i.id);
    stable_sort(items.begin(), items.end(), std::greater{}, &Item::id);
    auto sorted = [&](auto sort) { return sort(items), items[0].id; };
    std::printf("%d %d %d\n", items[0].id, find(items, 1, &Item::rank)->id, short_names::max_element(items, {}, &Item::rank)->id);
    std::printf("%d\n", sorted([](auto& v) { std::ranges::sort(v, {}, &Item::rank); }));
}

// std::tuple_size of a class that is only declared so far, which has it later through a concept.
struct Swapped;
using SwappedSize = std::tuple_size<Swapped>;
template <class T> concept Tupled = requires { typename T::tupled; };
template <Tupled T> struct std::tuple_size<T> : std::integral_constant<std::size_t, 2> {};
template <std::size_t I, Tupled T> struct std::tuple_element<I, T> { using type = int; };
struct Swapped {
    using tupled = void;
    int a, b;
    template <std::size_t I> int get() const { return I ? a : b; }
};

static void tuple_sizes() {
    auto [x, y] = Swapped{1, 2};
    std::printf("%d %d %d\n", x, y, int(SwappedSize::value));
}

// The private members of Vault<char> are not for Vault<int>.
template <class T> class Vault {
    int secret() { return 1; }

public:
    template <class U> static constexpr bool opens = requires(Vault<U> v) { v.secret(); };
    template <class U> static bool tries(Vault<U>& v) { return requires { v.secret(); }; }
};

static void other_instances() {
    Vault<char> other;
    std::printf("%d %d %d\n", Vault<int>::opens<int>, Vault<int>::opens<char>, Vault<int>::tries(other));
}

// The definition outside says how many elements there are.
template <class D> struct Listed {
    static const int list[];
};
template <class D> const int Listed<D>::list[] = {D::first, 2, 3};
struct List : Listed<List> { static constexpr int first = 1; };

static void array_bounds() { std::printf("%d %d\n", int(sizeof(List::list) / sizeof(int)), List::list[0]); }

int main() {
    late_members();
    private_members();
    unfinished_classes();
    later_functions();
    short_range_names();
    tuple_sizes();
    other_instances();
    array_bounds();
}
