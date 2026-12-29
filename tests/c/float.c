// types: float double
#include "say.h"
#include <math.h>
#include <string.h>

static volatile double some[] = {0.0, -0.0, 0.1, 0.5, 1, -1, 1.5, 2, -2.5, 3, 7, 10, 100, 1e-3, 1e10, -1e10, 1e-30, 1e30, 0x1p-126, 0x1p-140, 0x1.FFFFFEp127, INFINITY, -INFINITY, NAN};

// The sign and the rest of what is not a number differ between machines.
APART void see(double v) { u64 w; memcpy(&w, &v, 8); take(v != v ? 1 : w); }

APART T plus(T a, T b) { return a + b; }
APART T minus(T a, T b) { return a - b; }
APART T times(T a, T b) { return a * b; }
APART T over(T a, T b) { return a / b; }
APART T root(T a) { return sizeof(T) == 4 ? sqrtf(a) : sqrt(a); }
APART T negative(T a) { return -a; }
APART T size(T a) { return sizeof(T) == 4 ? fabsf(a) : fabs(a); }
APART T minus_size(T a) { return -(sizeof(T) == 4 ? fabsf(a) : fabs(a)); }
APART T sign_of(T a, T b) { return sizeof(T) == 4 ? copysignf(a, b) : copysign(a, b); }
APART T minus_sign_of(T a, T b) { return sizeof(T) == 4 ? copysignf(a, -b) : copysign(a, -b); }
APART T fused(T a, T b, T c) { return sizeof(T) == 4 ? fmaf(a, b, c) : fma(a, b, c); }
APART T fused_minus(T a, T b, T c) { return sizeof(T) == 4 ? fmaf(a, b, -c) : fma(a, b, -c); }
APART T minus_fused(T a, T b, T c) { return sizeof(T) == 4 ? fmaf(-a, b, c) : fma(-a, b, c); }
APART T minus_fused_minus(T a, T b, T c) { return sizeof(T) == 4 ? fmaf(-a, b, -c) : fma(-a, b, -c); }
APART T smaller(T a, T b) { return a < b ? a : b; }
APART T larger(T a, T b) { return a > b ? a : b; }
APART T smaller_of(T a, T b) { return sizeof(T) == 4 ? fminf(a, b) : fmin(a, b); }
APART T larger_of(T a, T b) { return sizeof(T) == 4 ? fmaxf(a, b) : fmax(a, b); }
APART T pick(int k, T a, T b) { return k ? a : b; }
APART T zero(void) { return 0; }
APART T constants(int k) { static const T t[] = {0.1, 1e10, 3.25, -7}; return k == 0 ? (T)-0.0 : k == 1 ? 1 : k == 2 ? (T)3.14159265358979 : k == 3 ? (T)1e-20 : t[k & 3]; }
#define ALL(name, op) APART int name(T a, T b) { return a op b; } APART int name##_branch(T a, T b) { if (a op b) return write(-1, "", 0) + 5; return 3; } \
    APART int name##_not(T a, T b) { return !(a op b); } APART int name##_zero(T a) { return a op 0; } APART i64 name##_pick(T a, T b, i64 c, i64 d) { return a op b ? c : d; }
#define EACH X(equal) X(unequal) X(less) X(at_most) X(more) X(at_least)
ALL(equal, ==) ALL(unequal, !=) ALL(less, <) ALL(at_most, <=) ALL(more, >) ALL(at_least, >=)
APART int unordered(T a, T b) { return isunordered(a, b); }
APART int quiet_less(T a, T b) { return isless(a, b) + 2 * isgreaterequal(a, b) + 4 * islessgreater(a, b); }
APART int kind(T a) { return isnan(a) + 2 * !!isinf(a) + 4 * !!isfinite(a) + 8 * !!isnormal(a); }
APART T sum(const T* p, int n) { T s = 0; for (int k = 0; k < n; ++k) s += p[k]; return s; }
APART void scale(T* p, int n, T by) { for (int k = 0; k < n; ++k) p[k] *= by; }

int main(void) {
    volatile u32 not_a_number = 0xFFC00000;
    float minus_nan;
    memcpy(&minus_nan, (u32*)&not_a_number, 4);
    take(signbit(minus_nan) != 0), take(signbit(-minus_nan) != 0), take(__builtin_signbit(minus_nan) != 0), take(copysignf(1, minus_nan) < 0);
    enum { N = COUNT(some) };
    static T row[N];
    for (int i = 0; i < N; ++i)
        for (int j = 0; j < N; ++j) {
            T a = some[i], b = some[j], c = some[(i + 3 * j) % N];
            see(plus(a, b)), see(minus(a, b)), see(times(a, b)), see(over(a, b)), see(sign_of(a, b)), see(minus_sign_of(a, b));
            see(fused(a, b, c)), see(fused_minus(a, b, c)), see(minus_fused(a, b, c)), see(minus_fused_minus(a, b, c));
            see(smaller(a, b)), see(larger(a, b)), see(pick(i & 1, a, b));
            if (a != b) see(smaller_of(a, b)), see(larger_of(a, b)); // either zero may come out for two of them
#define X(name) take(name(a, b)), take(name##_branch(a, b)), take(name##_not(a, b)), take(name##_pick(a, b, i, -j));
            EACH
            take(unordered(a, b)), take(quiet_less(a, b));
        }
    say("two numbers");
    for (int i = 0; i < N; ++i) {
        T a = some[i];
        see(root(a)), see(negative(a)), see(size(a)), see(minus_size(a)), take(kind(a)), see(constants(i % 8)), see(zero());
        row[i] = i * 0.7;
#undef X
#define X(name) take(name##_zero(a));
        EACH
    }
    scale(row, N, 1.1), see(sum(row, N)), see(sum(row + 1, N - 5));
    say("one number");
}
