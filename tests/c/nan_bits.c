// A float that is only moved keeps its bits, also those of a NaN: they may be an int that lies beside floats.
#include "say.h"
#include <string.h>

typedef union { float f; i32 i; } Either;
typedef struct { float x, y; i32 id; } Point;
typedef struct { i32 kind; float v[3]; } Shape;
typedef struct { Either e[4]; } Row;
typedef struct { double x; i32 a, b; } Wide;

static float real(i32 i) { float f; memcpy(&f, &i, 4); return f; }
static i32 whole(float f) { i32 i; memcpy(&i, &f, 4); return i; }
static float some[8], global;
static volatile int one = 1;

// All of it for an int V that the compiler knows.
#define KNOWN(n, V) \
    static const Point fixed##n = {1.5f, 2.5f, V}; \
    APART void point##n(Point* p, float x) { Point a = (Point){1.5f, 2.5f, V}; a.x = x; *p = a; } \
    APART void copied##n(Point* p, float x) { Point a = fixed##n; a.y = x; *p = a; } \
    APART void shape##n(Shape* p, float x) { Shape s = {V, {1, real(V), 3}}; s.v[0] = x; *p = s; } \
    APART void row##n(Row* p, float x) { Row r = {{{.i = V}, {.f = 1}, {.i = V}, {.f = 2}}}; r.e[1].f = x; *p = r; } \
    APART void wide##n(Wide* p, double x) { Wide w = {1, V, V}; w.x = x; *p = w; } \
    APART void fill##n(float* p, int count) { float k = real(V); for (int i = 0; i < count; ++i) p[i] = k; } \
    APART void through##n(i32* p, i32 x) { i32 t[4] = {V, V, 3, V}; float u[4]; memcpy(u, t, 16), u[2] = x, memcpy(p, u, 16); } \
    APART float result##n(void) { return real(V); } \
    APART float last##n(int count, const float* q) { float x = real(V); for (int i = 0; i < count; ++i) x = q[i]; return x; } \
    APART void set##n(int c) { if (c) global = real(V); else global = 4; } \
    APART void known##n(void) { \
        Point p; Shape s; Row r; Wide w; i32 t[4]; \
        point##n(&p, 7), take(p.id), take(p.x == 7), copied##n(&p, 7), take(p.id), take(p.y == 7), shape##n(&s, 7), take(s.kind), take(whole(s.v[1])); \
        row##n(&r, 7), take(r.e[0].i), take(r.e[2].i), take(r.e[1].f == 7), wide##n(&w, 7), take(w.a), take(w.b), fill##n(some, 7), take(whole(some[0])), take(whole(some[6])); \
        through##n(t, 9), take(t[0]), take(t[1]), take(t[2]), take(t[3]), take(whole(result##n())), take(whole(-result##n())), take(whole(last##n(one - 1, some))), set##n(one), take(whole(global)); \
    }
KNOWN(1, -5)
KNOWN(2, -1)
KNOWN(3, 0x7FFFFFFF)
KNOWN(4, 0x7FC12345)
KNOWN(5, 0x7F800001)
KNOWN(6, -8388607)
KNOWN(7, 0x7FF80000)
APART float choose(int c, float x) { return c ? real(-5) : x; }

// And for one that it does not know.
APART float either(int c, float x, float y) { return c ? x : y; }
APART float loaded(int c, const float* x, const float* y) { return c ? *x : *y; }
APART Shape turned(Shape s) { return (Shape){whole(s.v[2]), {s.v[1], s.v[0], real(s.kind)}}; }
APART void reversed(float* p, int n) { for (int i = 0; i < n / 2; ++i) { float t = p[i]; p[i] = p[n - 1 - i], p[n - 1 - i] = t; } }
APART float one_of(int k, float a, float b, float c) { switch (k) { case 0: return a; case 1: return b; case 2: return c; } return 0; }
APART float tenth(float a, float b, float c, float d, float e, float f, float g, float h, float i, float j) { return j; }
APART float even(const float* q, int n) { float r = q[0]; for (int i = 1; i < n; ++i) if (!(i & 1)) r = q[i]; return r; }

int main(void) {
    known1(), known2(), known3(), known4(), known5(), known6(), known7();
    take(whole(choose(one, 2))), take(whole(choose(!one, 2)));
    say("known");
    static volatile i32 bits[] = {-5, -1, 0x7FFFFFFF, 0x7FC00001, -4194304, 3, 0x7F800000};
    for (int k = 0; k < COUNT(bits); ++k) {
        float x = real(bits[k]), y = real(bits[(k + 1) % COUNT(bits)]);
        take(whole(either(one, x, y))), take(whole(either(!one, x, y))), take(whole(loaded(one, &x, &y))), take(whole(loaded(!one, &x, &y)));
        Shape s = turned((Shape){bits[k], {x, y, x}});
        take(s.kind);
        for (int i = 0; i < 3; ++i) take(whole(s.v[i])), some[i] = s.v[i], take(whole(one_of(i, x, y, x)));
        reversed(some, 7);
        for (int i = 0; i < 7; ++i) take(whole(some[i]));
        take(whole(tenth(1, 2, 3, 4, 5, 6, 7, 8, 9, x))), take(whole(even(some, 6)));
    }
    say("not known");
}
