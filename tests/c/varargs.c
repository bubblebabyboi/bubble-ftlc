#include "say.h"
#include <stdarg.h>

struct Pair { i64 a, b; };
struct Big { i64 a[4]; };
struct Two { double a, b; };
struct Tiny { char a, b; };

// The format has one letter for each argument.
APART void each(const char* format, va_list list) {
    for (; *format; ++format) switch (*format) {
        case 'i': take(va_arg(list, int)); break;
        case 'u': take(va_arg(list, unsigned)); break;
        case 'l': take(va_arg(list, i64)); break;
        case 'd': take((i64)(va_arg(list, double) * 4)); break;
        case 'p': take(*va_arg(list, const int*)); break;
        case 'P': { struct Pair p = va_arg(list, struct Pair); take(p.a), take(p.b); break; }
        case 'B': { struct Big b = va_arg(list, struct Big); take(b.a[0]), take(b.a[3]); break; }
        case 'T': { struct Two t = va_arg(list, struct Two); take((i64)t.a), take((i64)t.b); break; }
        case 't': { struct Tiny t = va_arg(list, struct Tiny); take(t.a), take(t.b); break; }
        case 'f': take(va_arg(list, int (*)(int))(5)); break;
    }
}
APART void some(const char* format, ...) {
    va_list list, again;
    va_start(list, format);
    va_copy(again, list);
    each(format, list), each(format, again);
    va_end(list), va_end(again);
}
APART i64 sum(int n, ...) {
    va_list list;
    va_start(list, n);
    i64 s = 0;
    while (n--) s = s * 3 + va_arg(list, int);
    va_end(list);
    return s;
}
APART double after_many(int a, double b, int c, double d, i64 e, i64 f, i64 g, i64 h, i64 i, i64 j, double k, ...) {
    va_list list;
    va_start(list, k);
    double r = va_arg(list, double) + va_arg(list, int);
    va_end(list);
    return r + a + b + c + d + e + f + g + h + i + j + k;
}
APART int none(int a, ...) { return a + 1; }
APART int twice(int a) { return 2 * a; }

int main(void) {
    int seven = 7;
    struct Pair p = {100, -200};
    struct Big b = {{1, 2, 3, 4}};
    struct Two t = {8.5, -9.5};
    struct Tiny y = {'x', 'y'};
    some(""), some("i", -1), some("iul", -1, 4000000000u, (i64)1 << 40), some("d", 1.25), some("idid", 1, 2.5, 3, 4.75);
    some("iiiiiiiiiiii", 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12), some("dddddddddddd", 1., 2., 3., 4., 5., 6., 7., 8., 9., 10., 11., 12.);
    some("PiPiP", p, 1, p, 2, p), some("iPPPP", 1, p, p, p, p), some("BiB", b, 5, b), some("TTiTTT", t, t, 1, t, t, t), some("titlt", y, 1, y, (i64)-2, y);
    some("pfplf", &seven, twice, &seven, (i64)3, twice), some("ic", 1.0 > 0, 'c');
    some("iididudlPdPiBfT", 1, 2, 3.0, 4, 5.0, 6u, 7.0, (i64)8, p, 9.0, p, 10, b, twice, t);
    take(sum(0)), take(sum(1, 5)), take(sum(10, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10)), take(none(3)), take(none(3, 4, 5.0));
    take(after_many(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12.5, 13));
    i64 (*volatile f)(int, ...) = sum;
    take(f(3, 9, 8, 7));
    say("varargs");
}
