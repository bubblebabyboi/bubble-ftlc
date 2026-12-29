// _Float128, which is done with integers. Clang has it on no Mac; GCC prints the same as expected.txt.
#include <cfenv>
#include <cstdio>
#include <cstring>
#include <initializer_list>

using F = _Float128;
[[gnu::noinline]] void show(F v) { unsigned long part[2]; std::memcpy(part, &v, 16); std::printf("%016lx%016lx ", part[1], part[0]); }
static volatile F values[] = {F(-7.5), F(7.5), F(-0.5), F(1) / 3, F(-1e18) - F(0.75), F(6.5), F(0), F(2147483648.5), F(1e30)};

int main() {
    for (int mode : {FE_TONEAREST, FE_TOWARDZERO, FE_DOWNWARD, FE_UPWARD}) {
        std::fesetround(mode);
        for (int k = 0; k < 9; ++k) {
            const F v = values[k], w = values[(k + 4) % 9];
            show(v + w / 3), show(v * w - F(0.1f)), show(v / (w + 5));
            std::printf("%.17g %.9g %d %d %d\n", double(v / 3), double(float(v / 7)), v < w, v == w, v >= w);
            if (k < 8) std::printf("%ld %lu %d ", long(v), (unsigned long)(v < 0 ? -v : v), int(short(long(v))));
            if (v > -2000000000 && v < 2000000000) std::printf("%d ", int(v));
        }
        std::puts("");
    }
}
