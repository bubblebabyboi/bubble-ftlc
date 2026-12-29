typedef long __attribute__((may_alias)) mine;
__attribute__((noinline)) int after(int* a, mine* b) { *a = 1; *b = 2; return *a; }
