// Nine files. Some have types with the attribute may_alias: writes through them may change anything, in their own file.
#include <stdio.h>
#define TEST(f, want) { extern int f(int*, void*); _Alignas(8) int x[2] = {0, 0}; int got = f(x, x); if (got != want) ++wrong, printf(#f " gives %d\n", got); }
extern int strict(int*, long*);
int main(void) {
    int wrong = 0, a = 0;
    long b = 0;
    TEST(own_type, 2) TEST(own_struct, 2) TEST(from_macro, 2) TEST(no_newline, 2) TEST(after, 2) TEST(attribute_later, 2) TEST(array, 2)
    if (strict(&a, &b) != 1) ++wrong, puts("strict");
    printf("%d wrong\n", wrong);
    return wrong;
}
