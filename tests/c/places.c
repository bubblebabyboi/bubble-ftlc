// String functions at every pair of alignments: they read whole words where they can.
#include "say.h"
#include <string.h>

static char left[64], right[64];
static int sign(int v) { return (v > 0) - (v < 0); }

APART void compare(const char* a, const char* b) {
    take(sign(strcmp(a, b))), take(sign(strcmp(b, a)));
    for (size_t n = 0; n < 32; n += 3) take(sign(strncmp(a, b, n))), take(sign(memcmp(a, b, n)));
}
APART void find(const char* a, int c, size_t n) {
    const char *first = strchr(a, c), *last = strrchr(a, c), *in = memchr(a, c, n);
    take(first ? first - a : -1), take(last ? last - a : -1), take(in ? in - a : -1), take(strlen(a)), take(strnlen(a, n));
}

int main(void) {
    for (int i = 0; i < 8; ++i)
        for (int j = 0; j < 8; ++j)
            for (int n = 0; n < 28; n += 1 + n / 9) {
                char *a = left + i, *b = right + j;
                memset(left, '#', 64), memset(right, '+', 64);
                for (int k = 0; k < n; ++k) a[k] = b[k] = (char)('a' + k);
                a[n] = b[n] = 0;
                compare(a, b);
                for (int k = 0; k < n; k += 3) {
                    b[k] = k % 2 ? (char)200 : 0;
                    compare(a, b), find(a, a[k], (size_t)n), find(a, a[k], (size_t)k), find(b, 200, 40);
                    b[k] = a[k];
                }
            }
    say("places");
}
