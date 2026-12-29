struct __attribute__((__may_alias__)) wrap { long x; };
__attribute__((noinline)) int own_struct(int* a, struct wrap* b) { *a = 1; b->x = 2; return *a; }
