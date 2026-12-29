typedef long one[1] __attribute__((may_alias));
__attribute__((noinline)) int array(int* a, one* b) { *a = 1; (*b)[0] = 2; return *a; }