#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void) {
    printf("%d %i %u %x %X %o %c %s %%\n", -5, 7, 4000000000u, 0xBEEF, 0xBEEF, 8, 'x', "text");
    printf("%ld %lld %lu %lx %zu %hd %hhu %jd\n", LONG_MIN, LLONG_MAX, ULONG_MAX, 0x123456789ABCDEFl, sizeof(int), (short)-3, (unsigned char)200, (intmax_t)-9);
    printf("[%5d] [%-5d] [%05d] [%+d] [% d] [%.3d] [%8.3d] [%#x] [%#o] [%*d] [%-*d]\n", 42, 42, 42, 42, 42, 7, 7, 255, 8, 6, 1, 6, 1);
    printf("[%10s] [%-10s] [%.2s] [%c%c] [%5c]\n", "right", "left", "cut", 'a', 'b', 'c');
    printf("%f %.0f %.1f %.10f %10.2f|%-10.2f|%+.1f %010.3f\n", 3.14159265, 2.5, 0.05, 1.0 / 3, 2.345, 2.345, 1.0, -1.5);
    printf("%e %.3E %g %g %g %g %.12g %G\n", 12345.678, 0.00012345, 0.0001, 0.00001, 1e6, 123456789.0, 123456789.0, 1e-10);
    printf("%a %a %.2a\n", 1.0, -0.1, 3.7);
    printf("%f %e %g %F\n", INFINITY, -INFINITY, INFINITY, INFINITY);
    printf("%.17g %.17g %.17g %.17g\n", 0.1, 1e23, 5e-324, 1.7976931348623157e308);
    printf("%.20f %.3f %.15g %f\n", 0.1, 1e15 + 0.3, 1e22, 1e22);
    printf("%s %p\n", (char*)"end", (void*)0x1234);
    for (int k = -20; k < 25; k += 3) printf("%g ", pow(10, k) * 1.5);
    puts("");
    char text[100];
    int n = snprintf(text, 10, "%s-%d", "long text", 12345), at = 0;
    printf("%d %s %zu\n", n, text, strlen(text));
    sprintf(text, "%d %n%d", 12, &at, 34), printf("%s %d\n", text, at);

    int a = 0, b = 0, c;
    unsigned x;
    double d;
    float f;
    char word[20], letter;
    c = sscanf("12 -7 ff 2.5 1e3 word z", "%d %d %x %lf %f %19s %c", &a, &b, &x, &d, &f, word, &letter);
    printf("%d: %d %d %x %g %g %s %c\n", c, a, b, x, d, f, word, letter);
    c = sscanf("10,20;abc123", "%d,%d;%[a-z]%n", &a, &b, word, &at), printf("%d: %d %d %s %d\n", c, a, b, word, at);
    char* end;
    printf("%ld %ld %ld %lu %s\n", strtol("  -123abc", &end, 10), strtol("0x1F", 0, 16), strtol("077", 0, 0), strtoul("4294967295", 0, 10), end);
    errno = 0, printf("%ld ", strtol("99999999999999999999", 0, 10)), printf("%d\n", errno == ERANGE);
    static const char* const numbers[] = {"0.1", "1e10", "-2.5e-3", "123456789012345678", "0x1.8p3", "1e-320", "1e400", "inf", ".5", "5.", "8.41e21", "9007199254740993", "2.2250738585072011e-308", "3.4028236e38"};
    for (int k = 0; k < sizeof numbers / sizeof *numbers; ++k) printf("%.17g %.9g\n", strtod(numbers[k], 0), strtof(numbers[k], 0));
    printf("%d %ld %g %d\n", atoi("42x"), atol("-9"), atof("1.25"), abs(-4));
    printf("%d %d\n", div(17, 5).quot, div(-17, 5).rem);
    fputs("fputs ", stdout), putchar('p'), putc('q', stdout), fwrite("rst\n", 1, 4, stdout);
    fprintf(stderr, "to stderr\n");
    return ferror(stdout) != 0;
}
