// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

// What templates ask about classes, and when. FTLC gave another answer to each of these once, without a message.
#include <cstdio>
#include <thread>
#include <type_traits>
#include <utility>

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

int main() {
    late_members();
}
