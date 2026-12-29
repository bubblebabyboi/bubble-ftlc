// Exceptions: what is caught where, what is destroyed on the way, and that values in registers and frames survive.
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <functional>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

#define APART [[gnu::noinline]]
struct Say {
    int n;
    explicit Say(int n) : n(n) { std::printf("+%d ", n); }
    Say(const Say& o) : n(o.n + 100) { std::printf("+%d ", n); }
    ~Say() { std::printf("-%d ", n); }
};
struct Base { virtual ~Base() = default; virtual int code() const { return 1; } };
struct Other { int padding = 9; virtual ~Other() = default; virtual int more() const { return 5; } };
struct Derived : Other, Base { int c; Derived(int c) : c(c) {} int code() const override { return c; } };
struct Big { double d[20]; char tail; Big(double v) : tail('t') { for (double& x : d) x = v++; } };

APART void toss(int what) {
    Say here(what);
    switch (what) {
        case 0: throw 42;
        case 1: throw 2.5;
        case 2: throw Derived(77);
        case 3: throw std::out_of_range("range");
        case 4: throw "text";
        case 5: throw Big(1);
        case 6: throw std::make_unique<int>(66);
        case 7: throw static_cast<const Base*>(new Derived(8));
        case 8: throw 1234567890123ll;
        case 9: throw 'c';
        case 10: throw std::system_error(std::make_error_code(std::errc::timed_out), "sys");
        case 11: throw nullptr;
    }
}
APART void take(int what) {
    try {
        Say outside(50);
        toss(what);
        std::printf("nothing");
    } catch (int n) { std::printf("int %d", n);
    } catch (const double& d) { std::printf("double %g", d);
    } catch (Base& b) { std::printf("base %d", b.code());
    } catch (const std::exception& e) { std::printf("exception %.5s", e.what());
    } catch (const char* s) { std::printf("%s", s ? s : "null");
    } catch (const Big& b) { std::printf("big %g %g %c", b.d[0], b.d[19], b.tail);
    } catch (std::unique_ptr<int>& p) { std::printf("pointer %d", *p);
    } catch (const Base* b) { std::printf("base pointer %d", b->code()); delete b;
    } catch (void* p) { std::printf("null %d", p == nullptr);
    } catch (...) { std::printf("something"); }
    std::puts("");
}

APART int maybe(int n) { if (n % 3 == 2) throw n; return n * 2; }
// Values stay alive across calls that throw, in registers that the callee also uses.
APART double alive(long a, long b, double x, float y, int n) {
    long c = a * 3, d = b - a;
    double z = x * y;
    for (int k = 0; k < n; ++k) {
        try { c += maybe(k), z += 0.5; } catch (int e) { d += e * a, z *= 2, x += y; }
    }
    return double(c + d) + z + x + y;
}
APART int large(int n) { // a frame that a 12-bit offset cannot reach across
    volatile int room[3000];
    for (int k = 0; k < 3000; ++k) room[k] = k;
    Say s(n);
    try { return room[n] + maybe(n); } catch (int e) { return room[2999] - e; }
}
APART int many(int n, ...) {
    va_list list;
    va_start(list, n);
    int sum = 0;
    try { while (n--) sum += maybe(va_arg(list, int)); } catch (int e) { sum += 1000 * e + va_arg(list, int); }
    va_end(list);
    return sum;
}
APART int finally(int k) {
    for (int round = 0;; ++round) {
        Say s(round);
        try { if (round == k) return maybe(round); maybe(round); } catch (int) { if (round > 4) break; continue; }
    }
    return -1;
}

struct Holder {
    Say first, second;
    std::string text;
    Holder(int n) try : first(1), second(maybe(n)), text("long enough to be on the heap, I think") { maybe(n + 1); }
    catch (int e) { std::printf("in constructor %d ", e); throw std::string("from a constructor"); }
};
struct Late { ~Late() noexcept(false) { if (!std::uncaught_exceptions()) throw 5; std::printf("quiet "); } };

APART void nest(int depth) {
    try { if (!depth) throw std::runtime_error("inner"); nest(depth - 1); }
    catch (...) { std::throw_with_nested(std::runtime_error("level " + std::to_string(depth))); }
}
APART void unnest(const std::exception& e) {
    std::printf("%s; ", e.what());
    try { std::rethrow_if_nested(e); } catch (const std::exception& in) { unnest(in); }
}

int main() {
    for (int what = 0; what < 13; ++what) take(what);
    std::printf("%g %g\n", alive(1, 2, 0.5, 0.25f, 9), alive(-7, 1l << 40, 1e10, 3, 20));
    std::printf("%d ", large(4)), std::printf("%d\n", large(5));
    std::printf("%d %d\n", many(3, 0, 1, 3), many(9, 0, 1, 3, 5, 7, 6, 6, 6, 6));
    for (int k : {0, 3, 9}) std::printf("= %d\n", finally(k));
    for (int k : {0, 1, 2}) try { Holder h(k); std::printf("%s", h.text.c_str()); } catch (const std::string& s) { std::puts(s.c_str()); }
    try { Late l; } catch (int e) { std::printf("%d ", e); }
    try { Late l; throw 6; } catch (int e) { std::printf("%d\n", e); }
    try { nest(3); } catch (const std::exception& e) { unnest(e); }
    std::puts("");

    std::exception_ptr kept[4];
    for (int k = 0; k < 4; ++k) try { toss(k); } catch (...) { kept[k] = std::current_exception(); }
    for (auto& p : kept) try { std::rethrow_exception(p); } catch (const std::exception& e) { std::printf("%s ", e.what()); } catch (Base& b) { std::printf("%d ", b.code()); } catch (...) { std::printf("? "); }
    std::puts("");
    try { try { toss(2); } catch (Base& b) { static_cast<Derived&>(b).c = 78; throw; } } catch (Derived& d) { std::printf("%d %d\n", d.c, d.more()); }
    try { std::vector<Say> v; v.reserve(3); for (int k = 1;; ++k) v.emplace_back(maybe(k)); } catch (int e) { std::printf("%d\n", e); }
    try { std::vector<int>().at(3); } catch (const std::out_of_range&) { std::printf("at "); }
    try { (void)std::stoi("x"); } catch (const std::invalid_argument&) { std::printf("stoi "); }
    try { std::function<int()>()(); } catch (const std::bad_function_call&) { std::printf("function "); }
    try { volatile std::size_t n = ~std::size_t{0} / 2; delete[] new char[n]; std::printf("? "); } catch (const std::bad_alloc&) { std::printf("new\n"); }
    long sum = 0;
    for (int k = 0; k < 30000; ++k) try { sum += maybe(k); } catch (int e) { sum -= e; }
    std::printf("%ld\n", sum);
    std::set_terminate([] { std::puts("terminate"); std::fflush(stdout); std::_Exit(3); });
    [] () noexcept { toss(0); }();
}
