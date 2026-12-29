// The part of the Slopcore SDK that its benchmarks need, for Linux programs: used by benchmarks/rv64.cpp.
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include "slop.h"

slop_perf_t slop_perf_start_;

void slop_putc(char c) { putchar(c); }
void slop_puts(const char* s) { fputs(s, stdout); }
void slop_print_fixed(double x, int decimals) { printf("%.*f", decimals, x); }
void* slop_alloc(size_t n, size_t align) { return aligned_alloc(align, (n + align - 1) / align * align); }
void slop_pass(void) { puts("SLOP TEST PASS"), exit(0); }
void slop_fail(const char* why) { printf("SLOP TEST FAIL %s\n", why), exit(1); }
void slop_check_failed(const char* what, const char* file, int line) { printf("%s:%d: ", file, line), slop_fail(what); }
int slop_printf(const char* format, ...) {
    va_list a;
    va_start(a, format);
    int n = vprintf(format, a);
    va_end(a);
    return n;
}
slop_perf_t slop_perf_report_(unsigned id, slop_perf_t t) {
    printf("SLOP PERF region=%u cycles=%lu instret=%lu\n", id, t.cycles, t.instret);
    return t;
}
