// types: i8 u8 i16 u16 i32 u32 i64 u64 float double
#include "say.h"
#define see(v) take((i64)(v))

struct Part { char before; T value; short after; T row[5]; };
T global, table[600] = {1, 2, 3};
static T hidden[4][8];
static u8 room[70000];

APART T load(const T* p) { return *p; }
APART T load_3(const T* p) { return p[3]; }
APART T load_before(const T* p) { return p[-2]; }
APART T load_far(const u8* p) { return *(const T*)(p + 65536); }
APART T load_2040(const u8* p) { return *(const T*)(p + 2040); }
APART T load_2048(const u8* p) { return *(const T*)(p + 2048); }
APART T load_int(const T* p, int k) { return p[k]; }
APART T load_unsigned(const T* p, unsigned k) { return p[k]; }
APART T load_long(const T* p, i64 k) { return p[k]; }
APART T load_byte(const T* p, u8 k) { return p[k]; }
APART T load_sum(const T* p, int k, int j) { return p[k + j + 1]; }
APART T load_row(int i, int j) { return hidden[i][j]; }
APART T load_part(const struct Part* p, int k) { return p[k].value + p->row[k]; }
APART void store(T* p, T v) { *p = v; }
APART void store_int(T* p, int k, T v) { p[k] = v; }
APART void store_unsigned(T* p, unsigned k, T v) { p[k - 1] = v; }
APART void store_row(int i, int j, T v) { hidden[i][j] = v; }
APART void store_part(struct Part* p, int k, T v) { p[k].value = v, p[k].row[k + 1] = v, p[k].before = 7, p[k].after = -7; }
APART void store_global(T v) { global = v, table[599] = v, table[0] = v; }
APART void store_zero(T* p) { p[0] = 0, p[1] = 0, p[2] = 0; }
APART void store_far(u8* p, T v) { *(T*)(p + 65536) = v, *(T*)(p + 2048) = v, *(T*)(p + 2040) = v; }
APART T* next(T* p) { return p + 1; }
APART i64 distance(const T* p, const T* q) { return q - p; }
APART void change(T* p, int n) { for (int k = 0; k < n; ++k) p[k] = p[k] + 1; }

int main(void) {
    void* volatile nothing = 0; // copies of nothing from and to nowhere, as an empty std::vector makes them
    volatile size_t none = 0;
    memcpy(nothing, nothing, none), memmove(nothing, nothing, none), memset(nothing, 1, none);
    struct Part parts[3] = {};
    for (int i = 0; i < COUNT(edge); ++i) {
        T v = (i8)edge[i];
        T* p = table + 10 + i;
        store(p, v), store_int(p, 3, v), store_unsigned(p, 8, v), see(load(p)), see(load_3(p)), see(load_before(p + 2));
        see(load_int(p, -9)), see(load_int(p, 3)), see(load_unsigned(p, 7)), see(load_long(p, -3)), see(load_byte(p, 200)), see(load_sum(p, 5, -3));
        store_global(v), see(global), see(table[599]), see(table[0]), see(load_int(table, 599));
        store_far(room, v), see(load_far(room)), see(load_2040(room)), see(load_2048(room));
        store_row(i % 4, i % 8, v), see(load_row(i % 4, i % 8)), see(load_row(i % 3, 7 - i % 8));
        store_part(parts, i % 3, v), see(load_part(parts, i % 3)), see(parts[i % 3].before), see(parts[i % 3].after);
        change(p, i), see(load(p)), see(distance(table, next(p)));
    }
    store_zero(table + 20);
    for (int k = 0; k < 600; ++k) see(table[k]);
    see(sizeof(struct Part)), see(offsetof(struct Part, row));
    say("memory");
}
