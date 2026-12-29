#define ANY __attribute__((may_alias))
typedef long ANY mine;
__attribute__((noinline)) int from_macro(int* a, mine* b) { *a = 1; *b = 2; return *a; }
