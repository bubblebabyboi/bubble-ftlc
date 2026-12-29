#include "say.h"
#include <string.h>

int zero, one = 1;
static int hidden = -5;
const int fixed = 77;
extern int later;
static char text[] = "changed", *const words[] = {"alpha", "beta", text + 2, 0};
static char* const* const ways[] = {words, words + 1};
static struct Node { int v; struct Node* next; const char* name; } nodes[] = {{1, nodes + 1, "first"}, {2, &nodes[2], "second"}, {3, nodes, 0}};
static struct { char a; double b; short c[3]; struct { int x, y; } d; } some = {.d = {.y = 4}, .c = {[1] = 5}, .b = 2.5, .a = 'q'};
static i64 large[20000], *middle = &large[10000];
static const double numbers[] = {[3] = 1.5, 2.5, [0] = -1};
static int by_index[] = {[5] = 1, [2] = 7, 8};
static u8 bytes[3] = {1, 2, 3};
_Alignas(64) static char aligned[3];
static _Thread_local int mine = 6, my_zero;
static _Thread_local char my_room[300];
static union { double d; u64 u; } both = {-2.0};
static int (*const does)(const char*, const char*) = strcmp;
static const size_t address_like = (size_t)&((struct Node*)0)->name;

APART int next(void) { static int n = 10; static i64 sum; sum += n; return n++ + sum; }
APART int* own(void) { return &mine; }
APART void change(void) { zero = 3, one += zero, hidden *= 2, text[0] = 'C', *middle = 9, middle[9999] = 8, bytes[1] = 200, aligned[2] = 1, later -= 1, mine += 5, my_zero = 2, my_room[299] = 4, some.c[2] = -1; }
APART int all_of(void) { return zero + 3 * one + 5 * hidden + 7 * fixed + 11 * later + 13 * mine + 17 * my_zero + 19 * my_room[299] + 23 * bytes[1]; }

int main(void) {
    for (int k = 0; k < 2; ++k) {
        take(all_of()), take(strlen(words[2])), take(words[2] == text + 2), take(words[3] == 0), take(ways[1][0][0]), take(text[0]), take(some.a), take(some.b * 2), take(some.c[1] + some.c[2]), take(some.d.x + some.d.y);
        int n = 0;
        for (struct Node* p = nodes; n < 10; p = p->next, ++n) take(p->v), take(p->name ? p->name[1] : 0);
        for (int j = 0; j < 5; ++j) take((i64)(numbers[j] * 2)), take(next());
        for (int j = 0; j < COUNT(by_index); ++j) take(by_index[j]);
        take(large[10000]), take(large[19999]), take(large[0]), take((size_t)aligned % 64), take(aligned[2]), take(both.u), take(*own()), take(does("a", "a")), take(does == strcmp), take(address_like);
        change(), *own() += 100;
    }
    say("global");
}
int later = 1234;
