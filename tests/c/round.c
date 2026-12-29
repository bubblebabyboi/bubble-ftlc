#include "say.h"
#include <math.h>
#include <string.h>

static volatile double some[] = {0.0, 0.2, 0.5, 0.7, 1, 1.5, 2.5, 3.49999, 99.5, 126.7, 255.5, 32767.4, 1e6 + 0.5, 2147483646.5, 0x1p31, 0x1p52 + 0.5, 0x1p53, 0x1p62, 1e30, 1e-30, INFINITY, NAN};
APART void see(double v) { u64 w; memcpy(&w, &v, 8); take(v != v ? 1 : w); }

#define EACH X(floor) X(ceil) X(trunc) X(round) X(rint) X(nearbyint)
#define X(name) APART double do_##name(double a) { return name(a); } APART float do_##name##f(float a) { return name##f(a); } \
    APART i32 name##_int(double a) { return name(a); } APART i64 name##_long(float a) { return name##f(a); }
EACH
#undef X
APART i64 to_long(double a) { return lrint(a); }
APART i64 to_long_f(float a) { return lrintf(a); }
APART i64 away(double a) { return lround(a); }
APART float shorter(double a) { return a; }
APART double longer(float a) { return a; }
APART double whole(double a, double* part) { return modf(a, part); }
APART double from_parts(double a, int e) { return ldexp(a, e); }
APART double rest(double a, double b) { return fmod(a, b); }
APART double rest_near(double a, double b) { return remainder(a, b); }

int main(void) {
    for (int i = 0; i < 2 * COUNT(some); ++i) {
        double a = i & 1 ? -some[i / 2] : some[i / 2], part;
        float b = a;
#define X(name) see(do_##name(a)), see(do_##name##f(b)); if (fabs(a) < 2147483647) take(name##_int(a)); if (fabs(a) < 1e18) take(name##_long(b));
        EACH
        if (fabs(a) < 1e18) take(to_long(a)), take(to_long_f(b)), take(away(a));
        see(shorter(a)), see(longer(b)), see(whole(a, &part)), see(part);
        for (int e = -80; e < 80; e += 13) see(from_parts(a, e));
        for (int k = 0; k < COUNT(some); ++k) see(rest(a, some[k])), see(rest_near(a, some[k]));
        if (a == a && !isinf(a)) { int e; see(frexp(a, &e)), take(e); }
        see(cbrt(8.0 * i * i * i)), see(hypot(3.0 * i, 4.0 * i)), see(fdim(a, 2)), see(scalbn(a, 3));
    }
    say("round");
}
