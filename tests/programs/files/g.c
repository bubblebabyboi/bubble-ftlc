__attribute__((noinline)) int attribute_later(int* a, void* b) {
    typedef long mine __attribute__((may_alias));
    *a = 1;
    *(mine*)b = 2;
    return *a;
}
