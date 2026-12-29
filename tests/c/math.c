#include <complex.h>
#include <float.h>
#include <math.h>
#include <stdio.h>

// Ten digits: the last ones differ between math libraries.
#define EACH X(sin) X(cos) X(tan) X(asin) X(acos) X(atan) X(sinh) X(cosh) X(tanh) X(asinh) X(acosh) X(atanh) X(exp) X(exp2) X(expm1) X(log) X(log2) X(log10) X(log1p) X(sqrt) X(cbrt) X(erf) X(erfc) X(tgamma) X(lgamma) X(logb)
static volatile double some[] = {0.1, 0.5, 0.9, 1, 1.25, 2, 3.7, 10, 100.5};

int main(void) {
    for (int i = 0; i < 9; ++i) {
        double a = some[i];
        printf("%g:", a);
#define X(name) { double r = name(a); float s = name##f(a); if (r == r) printf(" %.10g %.5g", r, s); else printf(" -"); }
        EACH
        puts("");
        for (int j = 0; j < 9; ++j) printf("%.10g %.10g %.10g %.5g ", pow(a, some[j]), atan2(a, some[j]), hypot(a, some[j]), powf(a, some[j]));
        puts("");
    }
    printf("%.10g %.10g %.10g %.10g\n", sin(1e6), cos(1e15), exp(-700), log(5e-324));
    double complex z = (some[3] + 2 * I) * (some[5] - 3 * I), w = z / (some[5] + some[3] * I);
    printf("%g %g %g %g %g %g\n", creal(z), cimag(z), creal(w), cimag(w), cabs(3 + 4 * I), creal(conj(z) * z));
    int e = 0;
    printf("%d %d %g %g %g\n", ilogb(1000), fpclassify(0.0) == FP_ZERO, nextafter(1, 2) - 1, copysign(3, -0.0), frexp(12, &e));
    printf("%d %g %g %d\n", e, DBL_MAX, DBL_EPSILON, signbit(-1.0) != 0);
}
