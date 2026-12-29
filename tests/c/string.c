#include "say.h"
#include <string.h>
#include <strings.h>

// Every function at every alignment, and with the bytes around it looked at.
static char a[256], b[256], from[256];
APART void fresh(void) { for (int k = 0; k < 256; ++k) a[k] = b[k] = 'a' + k % 23; }
APART void see(const char* p, int n) { for (int k = 0; k < n; ++k) take((u8)p[k]); }
static int sign(int v) { return (v > 0) - (v < 0); }

#define EACH X(1) X(2) X(3) X(4) X(5) X(7) X(8) X(9) X(12) X(15) X(16) X(17) X(24) X(31) X(32) X(33) X(63) X(64) X(65) X(100)
#define X(n) APART void copy_##n(char* p, const char* q) { memcpy(p, q, n); } APART void move_##n(char* p, const char* q) { memmove(p, q, n); } \
    APART void set_##n(char* p, int c) { memset(p, c, n); } APART void zero_##n(char* p) { memset(p, 0, n); } APART int same_##n(const char* p, const char* q) { return !memcmp(p, q, n); } \
    APART int order_##n(const char* p, const char* q) { return sign(memcmp(p, q, n)); }
EACH
#undef X

int main(void) {
    void* volatile nothing = 0; // copies of nothing from and to nowhere, as an empty std::vector makes them
    volatile size_t no_bytes = 0;
    memcpy(nothing, nothing, no_bytes), memmove(nothing, nothing, no_bytes), memset(nothing, 1, no_bytes);
    for (int k = 0; k < 256; ++k) from[k] = 'A' + k * 7 % 26;
    for (int i = 0; i < 9; ++i)
        for (int j = 0; j < 9; ++j)
            for (int n = 0; n < 80; n += n < 34 ? 1 : 9) {
                fresh(), memcpy(a + i, from + j, n), see(a, 100);
                fresh(), memmove(a + 8 + i, a + 8 + j, n), see(a, 110);
                fresh(), memcpy(b + i, from + 1, n), memcpy(a + j, from + 1, n), take(sign(memcmp(b + i, a + j, n)));
                if (n) a[j + n - 1] ^= 1, take(sign(memcmp(b + i, a + j, n))), a[j + n / 2] ^= 0x80, take(sign(memcmp(b + i, a + j, n)));
                b[i + n] = a[j + n] = 0;
                take(sign(strcmp(b + i, a + j))), take(sign(strncmp(b + i, a + j, n / 2)));
            }
    say("two places");
    for (int i = 0; i < 17; ++i)
        for (int n = 0; n < 80; n += n < 34 ? 1 : 9) {
            fresh(), memset(a + i, n * 5, n), see(a, 100);
            fresh(), a[i + n] = 0, take(strlen(a + i)), take(strnlen(a + i, 20));
            const char* p = memchr(a + i, 'f', n);
            take(p ? p - a : 777), p = strchr(a + i, 'k'), take(p ? p - a : 777), p = strrchr(a + i, 'c'), take(p ? p - a : 777), take(strchr(a + i, 0) - a);
            strcpy(b + 3, a + i), take(strlen(b)), strcat(b, "xyz"), take(strlen(b)), strncpy(b + 1, a + i, 40), see(b, 60), b[104] = 0, strncat(b + 100, a + i, 9), see(b, 200);
            p = strstr(a + i, "ghij"), take(p ? p - a : 777), take(strspn(a + i, "abcdef")), take(strcspn(a + i, "xyz")), p = strpbrk(a + i, "wv"), take(p ? p - a : 777);
            p = memmem(a + i, n, "pq", 2), take(p ? p - a : 777);
        }
    take(sign(strcasecmp("Hello", "hELLO"))), take(sign(strncasecmp("abcX", "ABCy", 3))), take(sign(strcmp("\x80", "\x7F")));
    say("one place");
    for (int i = 0; i < 9; ++i) {
#define X(n) fresh(), copy_##n(a + i, from + i), see(a, 120), copy_##n(a + i, from + 3), see(a, 120), move_##n(a + 9, a + 5 + i), see(a, 120), set_##n(a + i, i + 40), see(a, 120), zero_##n(a + i + 1), \
        see(a, 120), copy_##n(b + i, a), take(same_##n(b + i, a)), b[i + n / 2] ^= 4, take(same_##n(b + i, a)), take(order_##n(b + i, a));
        EACH
    }
    char text[80] = "one, two;three";
    for (char *p = strtok(text, ",; "); p; p = strtok(0, ",; ")) see(p, strlen(p));
    char here[20] = "short", none[100] = {}, *copy = strdup("a copy");
    see(here, 20), see(none, 100), see(copy, 7), take(sizeof "abc"), take(!strcmp(here, "short"));
    say("known sizes");
}
