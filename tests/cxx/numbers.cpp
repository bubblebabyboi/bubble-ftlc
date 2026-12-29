// Numbers as C++ has them: 128 bits, long double, complex, valarray, <bit>, <numeric>, <random>, compile time against run time.
#include <algorithm>
#include <array>
#include <bit>
#include <climits>
#include <cmath>
#include <compare>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <numbers>
#include <numeric>
#include <random>
#include <ratio>
#include <utility>
#include <valarray>

using i64 = long;
using u64 = unsigned long;
using i128 = __int128;
using u128 = unsigned __int128;
static u64 h;
template <class T> [[gnu::noinline]] void take(T v) {
    if constexpr (sizeof(T) == 16 && std::is_integral_v<T>) h = (h ^ u64(v) ^ u64(v >> 64) * 3) * 0x9E3779B97F4A7C15;
    else if constexpr (std::is_same_v<T, long double>) h = (h ^ std::bit_cast<u64>(double(v))) * 0x9E3779B97F4A7C15;
    else if constexpr (std::is_same_v<T, double>) h = (h ^ std::bit_cast<u64>(v)) * 0x9E3779B97F4A7C15;
    else if constexpr (std::is_same_v<T, float>) h = (h ^ std::bit_cast<unsigned>(v)) * 0x9E3779B97F4A7C15;
    else h = (h ^ u64(v)) * 0x9E3779B97F4A7C15;
    h ^= h >> 31;
}
static void say(const char* what) { std::printf("%s %016lx\n", what, h), h = 0; }

template <class T> constexpr T edges[] = {T(0), T(1), T(2), T(7), T(100), T(std::numeric_limits<T>::max()), T(std::numeric_limits<T>::max() - 1), T(std::numeric_limits<T>::max() / 3), T(std::numeric_limits<T>::min()), T(-1), T(-2)};
// The same function by the compiler and by the program.
template <class T> constexpr u64 work(T a, T b) {
    using U = std::make_unsigned_t<T>;
    U x = U(a), y = U(b);
    u64 r = u64(U(x + y)) * 3 + u64(U(x - y)) * 5 + u64(U(u64(x) * u64(y))) * 7;
    if (b != 0 && !(b == T(-1) && a == std::numeric_limits<T>::min())) r += u64(a / b) * 11 + u64(a % b) * 13;
    int n = int(y % (sizeof(T) * CHAR_BIT));
    r += u64(U(x << n)) * 17 + u64(a >> n) * 19 + u64(std::rotl(x, n)) * 23 + u64(std::rotr(x, n)) * 29;
    r += u64(std::popcount(x)) * 31 + u64(std::countl_zero(x)) * 37 + u64(std::countr_zero(x)) * 41 + u64(std::countl_one(x)) * 43 + u64(std::bit_width(x)) * 47 + u64(std::has_single_bit(x)) * 53 + u64(std::byteswap(x)) * 59;
    r += u64(std::min(a, b)) * 61 + u64(std::max(a, b)) * 67 + u64(a < b) * 71 + u64(std::cmp_less(a, 5u)) * 73 + u64(std::midpoint(a, b)) * 79 + u64((a <=> b) == std::strong_ordering::greater) * 83;
    return r + u64(std::gcd(x, y)) * 89;
}
template <class T> constexpr u64 all() { u64 r = 0; for (T a : edges<T>) for (T b : edges<T>) r = r * 31 + work(a, b); return r; }
template <class T> void check(const char* what) {
    constexpr u64 before = all<T>();
    volatile int more = 0;
    u64 now = 0;
    for (T a : edges<T>) for (T b : edges<T>) now = now * 31 + work(T(a + more), T(b + more));
    std::printf("%s %016lx %d\n", what, now, now == before);
}

template <class F> [[gnu::noinline]] void reals(F x, F y) {
    take(x + y), take(x * y), take(x / y), take(std::sqrt(std::abs(x))), take(std::fma(x, y, F(0.5))), take(std::floor(x)), take(std::ceil(y)), take(std::trunc(x)), take(std::round(y)), take(std::nearbyint(x));
    take(std::copysign(x, y)), take(std::max(x, y)), take(std::fmin(x, y)), take(x < y), take(x == y), take(x != y), take(!(x >= y)), take((x <=> y) == std::partial_ordering::unordered), take(std::isnan(x * 0)), take(std::signbit(y));
    if (std::abs(x) < 1e6) take(i64(x * 100)), take(int(x)), take(short(int(x))), take(float(x)), take((long double)x + y), take(F(i64(x) * 3));
    take(std::hypot(x / 1024, y / 1024) > 0), take(std::lerp(x, y, F(0.25))), take(std::ilogb(x)), take(std::ldexp(x, 3)), take(std::fmod(x, y));
}

// Plain char is no number for <bit>, also where it is unsigned.
template <class T> constexpr bool counts = requires(T v) { std::popcount(v); };
static_assert(counts<unsigned char> && !counts<char> && !counts<signed char> && !counts<bool> && !counts<wchar_t>);

int main() {
    check<signed char>("i8"), check<unsigned char>("u8"), check<short>("i16"), check<unsigned short>("u16"), check<int>("i32"), check<unsigned>("u32"), check<i64>("i64"), check<u64>("u64");

    u128 a = u128(0x0123456789abcdef) << 64 | 0xfedcba9876543210, b = 0x1000000000000003;
    for (int k = 0; k < 130; ++k) {
        i128 s = i128(a);
        take(a + b), take(a - b), take(a * b), take(a / b), take(a % b), take(s / -i128(b)), take(s % 1000003), take(s >> (k & 127)), take(a << (k & 127)), take(a >> (k * 7 & 127));
        take(a < b), take(s < i128(b)), take(double(a)), take(float(s)), take(u64(double(b >> 70) * 3)), take(~a ^ b), take(-s);
        a = a * 0x5851f42d4c957f2d + (u128(1) << 100) + 14057117831776649, b = b * 3 + (a >> 90) + 1;
    }
    say("128");
    for (double x : {0.75, -2.5, 1e5 + 0.3, 3e-5, -1234.5678}) for (double y : {1.0, -0.3, 7e4, -6.0}) reals<double>(x, y);
    say("double");
    for (float x : {0.75f, -2.5f, 1e5f + 0.3f, 3e-5f, -1234.5678f}) for (float y : {1.f, -0.3f, 7e4f, -6.f}) reals<float>(x, y);
    for (float x : {std::bit_cast<float>(0xFFC00000), std::bit_cast<float>(0x7FC00000), -0.0f, -1.0f, 2.0f}) take(std::signbit(x)), take(__builtin_signbit(x) != 0), take(std::copysign(3.0f, x));
    say("float");
    long double wide = 1;
    for (int k = 1; k < 30; ++k) wide = wide * k / 3 + 0.25L, take(wide > 1e10L), take(i64(std::fmod(wide, 1000.0L)));
    take(double(wide)), take(double(std::sqrt(2.0L))), say("long double");

    using C = std::complex<double>;
    C z(1, -2), w = std::polar(2.0, std::numbers::pi / 6);
    std::printf("%.10g %.10g %.10g ", (z * w).real(), (z / w).imag(), std::norm(z + conj(w)));
    for (C c : {std::exp(z), std::log(w), std::sqrt(z), std::pow(z, w), std::sin(z), std::tanh(w)}) std::printf("%.8g,%.8g ", c.real(), c.imag());
    std::complex<float> f(3, 4);
    f *= f, f += 1.f, std::printf("%g %g\n", f.real(), f.imag());

    std::valarray<int> v{1, 2, 3, 4, 5, 6, 7, 8};
    std::valarray<int> even = v[std::slice(1, 4, 2)], big = v[v > 4];
    v[std::slice(0, 4, 2)] *= std::valarray<int>(10, 4);
    std::printf("%d %d %d %d ", (even * even + 1).sum(), big.max(), v.sum(), int(v.shift(2)[0]));
    std::printf("%.8g\n", std::sqrt(std::valarray<double>{1, 2, 3}).sum());

    std::mt19937 m(1);
    std::mt19937_64 n(2);
    std::minstd_rand s(3);
    std::ranlux24_base r(4);
    for (int k = 0; k < 1000; ++k) take(m()), take(n()), take(s()), take(r());
    say("random");
    using std::ratio;
    constexpr auto third = std::ratio_add<ratio<1, 6>, ratio<1, 6>>();
    std::printf("%ld/%ld %d %.12g %.12g ", long(third.num), long(third.den), std::accumulate(edges<signed char>, edges<signed char> + 11, 0), std::tgamma(5.5), std::erf(0.5));
    std::printf("%ld %d\n", std::lcm(21l, 6l), int(std::cmp_greater(-1, 1u)));
}
