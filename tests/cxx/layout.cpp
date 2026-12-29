// Where classes keep their members, and that no access is wider or more aligned than its object: packed classes, bases that
// share their padding, empty members, objects at odd addresses, over-aligned ones, unions, bit-fields, bit_cast.
#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#define APART [[gnu::noinline]]
using u8 = unsigned char;
using u64 = unsigned long;

struct [[gnu::packed]] Odd {
    u8 a; int b; double c; short d; float e; u64 f; u8 g[3]; long long h;
    APART u64 sum() const { return a + u64(b) + u64(long(c * 2)) + u64(d) + u64(long(e * 4)) + f + g[0] + g[2] + u64(h); }
    APART void step(int k) { a += k, b -= k, c += k, d *= 3, e = float(b), f ^= u64(k) << 40, g[1] = a, h = h * 3 + k; }
};
struct Inner { int x, y; void swap() { std::swap(x, y); } };
#pragma pack(push, 2)
struct Two { char c; int i; double d; Inner in; };
#pragma pack(pop)
struct [[gnu::packed]] Outer { u8 tag; Odd odd; Two two; u8 end; };

struct Head { long l; char c; Head(long l, char c) : l(l), c(c) {} Head(const Head&) = default; Head& operator=(const Head&) = default; ~Head() {} };
struct Tail : Head { char d, e; short f; Tail(long l) : Head(l, char(l + 1)), d(char(l + 2)), e(char(l + 3)), f(short(l + 4)) {} }; // d to f lie in Head's padding
APART void assign(Head& to, const Head& from) { to = from; }
struct Empty {};
struct Empty2 {};
struct Small { [[no_unique_address]] Empty e; [[no_unique_address]] Empty2 e2; [[no_unique_address]] Head h; char last; };
struct alignas(32) Over { u8 c; double d; };
struct Has { char c; Over o; char e; };
union Any { char c[12]; int i[3]; struct { short s; int late; } p; float f; };
struct Bits { unsigned a : 3; int b : 9; u64 c : 37; bool d : 1; signed char e : 5; u64 : 0; short f : 11; };
enum class Color : u8 { red, green = 200 };
struct Mixed { Color c; bool b; char16_t w; std::optional<int> o; std::array<short, 3> s; };

APART u64 mix(const u8* p, std::size_t n) { u64 h = 7; while (n--) h = h * 31 + *p++; return h; }
template <class T> APART T get(const u8* p) { T t; std::memcpy(&t, p, sizeof t); return t; }
template <class T> APART void put(u8* p, const T& t) { std::memcpy(p, &t, sizeof t); }
template <class T> APART T get_builtin(const T* p) { T t; __builtin_memcpy(&t, reinterpret_cast<const char*>(p), sizeof t); return t; }

APART u64 both_halves(const u8* p) { u64 r = 0; for (int k = 0; k < 8; ++k) r |= u64(p[k]) << 8 * k; return r; }
APART void zero(Two* t, int n) { for (int k = 0; k < n; ++k) t[k] = {}; }
APART void clear(Odd& o) { o = Odd{}; }
APART bool equal(const std::array<u8, 16>& a, const std::array<u8, 16>& b) { return a == b; }
APART bool same_text(const char* p) { return !std::memcmp(p, "eleven char", 11); }

int main() {
    std::printf("%zu %zu %zu %zu %zu %zu %zu %zu %zu\n", sizeof(Odd), sizeof(Two), sizeof(Outer), sizeof(Head), sizeof(Tail), sizeof(Small), sizeof(Has), sizeof(Any), sizeof(Bits));
    alignas(16) u8 room[256];
    for (int k = 0; k < 256; ++k) room[k] = u8(k * 37 + 11);
    std::printf("%x %lx %lx ", get<int>(room + 1), get<u64>(room + 3), both_halves(room + 5));
    std::printf("%x %d\n", get<unsigned short>(room + 7), get<Inner>(room + 9).y);
    put(room + 1, 1.5), put(room + 10, 77), put(room + 15, u64(1) << 50), put(room + 25, Inner{4, 5}), put(room + 33, std::pair<short, char>(6, 'x'));
    std::printf("%g %d %lx %d %d %lx\n", get<double>(room + 1), get<int>(room + 10), get<u64>(room + 15), get<Inner>(room + 25).x, get<std::pair<short, char>>(room + 33).first, mix(room, 33));

    for (int at = 0; at < 9; ++at) { // packed objects may lie anywhere
        Outer* o = new (room + at) Outer{1, {2, 3, 4.5, 5, 6.5f, 7, {8, 9, 10}, 11}, {'c', 12, 13.5, {14, 15}}, 16};
        for (int k = 0; k < 5; ++k) o->odd.step(k + at);
        Odd copy = o->odd;
        copy.step(1);
        std::swap(copy, o->odd);
        Inner in = o->two.in;
        in.swap(), o->two.in = in;
        o->two.d += o->two.i;
        std::printf("%lx %lx %g %d %d %lx ", copy.sum(), o->odd.sum(), o->two.d, o->two.in.x, o->end, mix(room + at, 1 + sizeof(Odd)));
        clear(o->odd);
        std::printf("%lx %d %d\n", mix(room + at, 1 + sizeof(Odd)), o->two.c, o->two.i);
    }
    Two twos[5];
    zero(twos, 5), twos[1].i = 5, twos[3].d = 2;
    std::printf("%d %g %d\n", twos[1].i, twos[3].d, twos[4].in.y);

    Tail x(10), y(20);
    assign(x, y);
    std::printf("%ld %d %d %d %d ", x.l, x.c, x.d, x.e, x.f);
    Tail z = y;
    assign(z, Head(5, 6));
    std::printf("%ld %d %d %d %d ", z.l, z.c, z.d, z.e, z.f);
    Small s{{}, {}, {7, 8}, 9}, t{{}, {}, {17, 18}, 19};
    s.h = t.h;
    std::printf("%ld %d %d\n", s.h.l, s.h.c, s.last);

    Has has[3]{};
    std::unique_ptr<Has[]> heap(new Has[3]{});
    std::vector<Over> grown(1);
    for (int k = 0; k < 20; ++k) grown.push_back({u8(k), k * 0.5});
    std::printf("%d %d %d %g ", int(u64(&has[1].o) % 32), int(u64(&heap[2].o) % 32), int(u64(&grown[7]) % 32), grown[20].d);
    [](Over by_value, char, Over again) { std::printf("%d %d %g\n", int(u64(&by_value) % 32), int(u64(&again) % 32), by_value.d + again.d); }(grown[3], 'c', grown[9]);
    Any any{};
    any.f = 1.0f, any.p.late = 9;
    std::printf("%d %d %d ", any.c[3], any.i[1], any.p.s);
    Bits b{5, -200, 0x1234567890, true, -7, 900};
    b.b += 13, b.c *= 3, b.e -= 2, b.f = short(b.f + b.a);
    std::printf("%d %d %lx %d %d %d ", b.a, b.b, u64(b.c), b.d, b.e, b.f);
    Bits c = b;
    c.d = false, c.a = 1;
    std::printf("%d %d %d\n", c.a + c.d, c.b == b.b, c.f == b.f);
    Mixed m{Color::green, true, u'\u20ac', 5, {1, 2, 3}}, n = m;
    n.o.reset(), std::swap(m, n);
    std::printf("%d %d %x %d %d %d\n", int(m.c), m.b, m.w, m.o.has_value(), n.o.value_or(0), n.s[2]);
    std::printf("%lx %x %g ", std::bit_cast<u64>(1.5), std::bit_cast<unsigned>(std::array<short, 2>{1, -1}), std::bit_cast<double>(std::array<int, 2>{0, 0x40080000}));
    std::array<u8, 16> p{1, 2, 3}, q = p;
    std::printf("%d ", equal(p, q)), q[15] = 1, std::printf("%d ", equal(p, q));
    char text[] = "?eleven characters";
    std::printf("%d %d\n", same_text(text + 1), same_text(text));
    std::vector<std::tuple<char, short, char>> row;
    for (int k = 0; k < 40; ++k) row.emplace_back(char(k * 7 % 50), short(k), char(k));
    std::sort(row.begin(), row.end());
    unsigned sum = 0;
    for (int k = 0; k < 40; ++k) sum = sum * 3 + std::get<1>(row[k]);
    std::printf("%u\n", sum);
}
