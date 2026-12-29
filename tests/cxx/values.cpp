// Class values of all sizes as arguments and results, templates with packs, lambdas, std::function, tuple, variant, any, optional.
#include <any>
#include <array>
#include <complex>
#include <cstdio>
#include <expected>
#include <functional>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#define APART [[gnu::noinline]]
template <class T, int N> struct Row { T v[N]; };
template <class A, class B> struct Two { A a; B b; };
struct Owner { // cannot go in a register: it has a destructor
    static inline int alive = 0;
    int n;
    Owner(int n) : n(n) { ++alive; }
    Owner(const Owner& o) : n(o.n + 1) { ++alive; }
    Owner(Owner&& o) noexcept : n(std::exchange(o.n, -1)) { ++alive; }
    Owner& operator=(Owner o) { return std::swap(n, o.n), *this; }
    ~Owner() { --alive; }
};
struct Empty {};

template <class T> struct Make {
    static T with(long k) { return T(k); }
    static double sum(const T& t) { return double(t); }
};
template <class T, int N> struct Make<Row<T, N>> {
    static Row<T, N> with(long k) { Row<T, N> r; for (T& x : r.v) x = T(k++); return r; }
    static double sum(const Row<T, N>& r) { double s = 0; for (T x : r.v) s = s * 2 + double(x); return s; }
};
template <class A, class B> struct Make<Two<A, B>> {
    static Two<A, B> with(long k) { return {Make<A>::with(k), Make<B>::with(k + 1)}; }
    static double sum(const Two<A, B>& t) { return Make<A>::sum(t.a) * 3 + Make<B>::sum(t.b); }
};
template <> struct Make<Owner> {
    static Owner with(long k) { return Owner(int(k)); }
    static double sum(const Owner& o) { return o.n; }
};

// A value goes through a call as the first argument, between others, and on the stack, and comes back; also through a pointer.
template <class T> APART T pass(T first, int a, T second, double b, long c, float d, T third, short e, T fourth, char f, T fifth) {
    double s = Make<T>::sum(first) + a * Make<T>::sum(second) + b * Make<T>::sum(third) + double(c) * Make<T>::sum(fourth) + d + e + f;
    return Make<T>::with(long(s + Make<T>::sum(fifth)) % 100);
}
template <class T> APART double call(T (*f)(T, int, T, double, long, float, T, short, T, char, T), int k) {
    T r = f(Make<T>::with(k), 2, Make<T>::with(k + 1), 1.5, 3, 0.5f, Make<T>::with(k + 2), -4, Make<T>::with(k + 3), 'a', Make<T>::with(k + 4));
    return Make<T>::sum(r);
}
template <class... T> void check(const char* what) { std::printf("%s:", what), (std::printf(" %g", call<T>(pass<T>, 5)), ...), std::puts(""); }

template <class F, class... A> APART auto forward(F&& f, A&&... a) { return std::forward<F>(f)(std::forward<A>(a)...); }
template <class... A> APART long fold(A... a) { long n = 0; return ((n = n * 10 + long(a)), ...), n; }
template <class T, class... Rest> APART T last(T first, Rest... rest) { if constexpr (sizeof...(rest) == 0) return first; else return T(last(rest...)); }
APART int total(std::initializer_list<int> list) { int s = 0; for (int n : list) s = s * 7 + n; return s; }
APART Owner through(Owner o) { return o; }
APART std::function<int(int)> adder(int n) { return [n, big = std::array<long, 6>{1, 2, 3, 4, 5, 6}](int k) { return n + k + int(big[std::size_t(k) % 6]); }; }
APART std::expected<int, std::string> parse(int n) { if (n < 0) return std::unexpected("negative " + std::to_string(n)); return n * 2; }
using Var = std::variant<int, double, std::string, std::array<char, 3>, Owner>;
APART std::string show(const Var& v) {
    return std::visit([](const auto& x) -> std::string {
        using T = std::decay_t<decltype(x)>;
        if constexpr (std::is_same_v<T, std::string>) return "'" + x + "'";
        else if constexpr (std::is_same_v<T, Owner>) return "owner " + std::to_string(x.n);
        else if constexpr (std::is_arithmetic_v<T>) return std::to_string(x);
        else return std::string(x.begin(), x.end());
    }, v);
}

int main() {
    check<signed char, short, int, long, unsigned char, unsigned, float, double, bool>("plain");
    check<Row<signed char, 1>, Row<char, 3>, Row<char, 8>, Row<char, 9>, Row<char, 16>, Row<char, 17>, Row<short, 5>, Row<int, 3>, Row<int, 4>, Row<int, 5>, Row<long, 2>, Row<long, 9>>("integers");
    check<Row<float, 1>, Row<float, 2>, Row<float, 3>, Row<float, 4>, Row<float, 5>, Row<double, 1>, Row<double, 2>, Row<double, 3>, Row<double, 4>, Row<double, 5>>("floats");
    check<Two<float, int>, Two<int, float>, Two<double, char>, Two<char, double>, Two<long, double>, Two<float, double>, Two<short, float>, Two<Row<float, 1>, long>>("mixed");
    check<Two<Row<char, 3>, float>, Two<double, Row<int, 2>>, Two<Two<float, float>, float>, Two<Two<char, short>, double>, Owner, Two<Owner, double>, Two<char, Owner>>("nested");
    std::printf("%d alive\n", Owner::alive);

    int seen = 3;
    auto change = [&seen, more = std::make_unique<int>(4)](auto x, auto&&... rest) mutable { seen += *more, ++*more; return x + seen + int(sizeof...(rest)); };
    std::printf("%d %g %d ", forward(change, 1), forward(change, 0.5, 'a', 2), seen);
    std::printf("%ld %ld %g %d\n", fold(1, 2l, 3.7, '\4', 5u, short(6), 7, 8, 9, true), fold(1.f, 2., 3.f, 4., 5.f, 6., 7.f, 8., 9.f, 1.), double(last(1, 2.5f, 'c', 3.25)), total({1, 2, 3, 4, 5}));
    std::printf("%d %d ", adder(100)(5), std::function<int(int)>(adder(7))(2));
    std::function<Owner(Owner)> f = through;
    std::printf("%d ", f(Owner(6)).n);
    std::printf("%d %g\n", std::bind(fold<int, int>, std::placeholders::_2, 4)(1, 2), std::invoke(&Two<int, double>::b, Two<int, double>{1, 2.5}));

    std::vector<Var> vars{1, 2.5, "text", std::array{'a', 'b', 'c'}, Owner(8)};
    vars.push_back(vars[2]), vars[0] = vars[4], vars[1].emplace<std::string>(30, 'x'), std::swap(vars[2], vars[3]);
    for (const Var& v : vars) std::printf("%zu %s, ", v.index(), show(v).c_str());
    try { (void)std::get<int>(vars[1]); } catch (const std::bad_variant_access&) { std::puts("bad access"); }
    std::any any = 5;
    std::printf("%d ", std::any_cast<int>(any)), any = std::string(40, 'y');
    std::printf("%zu %d ", std::any_cast<const std::string&>(any).size(), std::any_cast<int>(&any) == nullptr);
    std::optional<Owner> maybe;
    std::printf("%d ", maybe.has_value()), maybe = Owner(3), std::printf("%d ", maybe->n), maybe.emplace(4);
    std::printf("%d %d\n", maybe.transform([](const Owner& o) { return o.n * 2; }).value_or(0), std::optional<int>().or_else([] { return std::optional(7); }).value());
    for (int n : {4, -4}) { auto r = parse(n).and_then([](int k) { return parse(k - 5); }); std::printf("%s ", r ? std::to_string(*r).c_str() : r.error().c_str()); }
    auto [a, b, c] = std::tuple_cat(std::tuple(1, 2.5), std::tuple(std::string("three")));
    std::printf("%d %g %s %d ", a, b, c.c_str(), std::apply([](auto... x) { return (int(x) + ...); }, std::tuple(1, 2.5, 'a')));
    std::printf("%d %d\n", std::tuple(1, 2.0, 'c') < std::tuple(1, 2.0, 'd'), sizeof(std::tuple<Empty, int>) <= 8);
    std::complex<double> z = std::pow(std::complex<double>(1, 2), 3) / std::complex<double>(0, 1);
    std::printf("%.6f %.6f %.6f\n", z.real(), z.imag(), std::abs(std::complex<float>(3, 4)));
    vars.clear(), maybe.reset(), f = nullptr;
    std::printf("%d alive\n", Owner::alive);
}
