#include "say.h"
#include <stdlib.h>
#include <string.h>

struct List { struct List* next; int v; };
struct Tree { struct Tree *left, *right; int key; };
APART struct List* push(struct List* l, int v) { struct List* n = malloc(sizeof *n); *n = (struct List){l, v}; return n; }
APART struct List* reverse(struct List* l) { struct List* r = 0; while (l) { struct List* n = l->next; l->next = r, r = l, l = n; } return r; }
APART struct Tree* insert(struct Tree* t, int key) { if (!t) { t = calloc(1, sizeof *t); t->key = key; } else if (key < t->key) t->left = insert(t->left, key); else if (key > t->key) t->right = insert(t->right, key); return t; }
APART int depth(const struct Tree* t) { if (!t) return 0; int l = depth(t->left), r = depth(t->right); return 1 + (l > r ? l : r); }
APART void walk(struct Tree* t) { if (t) walk(t->left), take(t->key), walk(t->right), free(t); }

int main(void) {
    struct List* l = 0;
    for (int k = 0; k < 100; ++k) l = push(l, k * k);
    l = reverse(l);
    while (l) { struct List* n = l->next; take(l->v), free(l), l = n; }
    struct Tree* t = 0;
    unsigned random = 5;
    for (int k = 0; k < 500; ++k) t = insert(t, (random = random * 1664525 + 1013904223) >> 20);
    take(depth(t)), walk(t);
    u8* p[64] = {};
    size_t size[64] = {};
    for (int k = 0; k < 3000; ++k) {
        random = random * 1664525 + 1013904223;
        int i = random >> 26, n = 1 + (random >> 8 & 0xFFFF) % (k % 50 == 0 ? 60000 : 700);
        if (p[i]) { for (size_t j = 0; j < size[i]; j += 97) if (p[i][j] != (u8)(i + j)) take(k); }
        if (k & 1) p[i] = realloc(p[i], n); else free(p[i]), p[i] = k & 2 ? malloc(n) : calloc(n, 1), k & 2 || (take(p[i][n / 2]), 0);
        if ((size_t)p[i] % 16) take(999);
        for (int j = 0; j < n; ++j) p[i][j] = i + j;
        size[i] = n;
    }
    for (int k = 0; k < 64; ++k) free(p[k]);
    char* large = malloc(50 << 20);
    large[0] = 1, large[(50 << 20) - 1] = 2, take(large[0] + large[(50 << 20) - 1]), free(large);
    void* aligned = aligned_alloc(256, 1024);
    take((size_t)aligned % 256), free(aligned);
    say("heap");
}
