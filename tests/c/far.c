#include "say.h"

// Branches and loops that are too long for a branch instruction, and a function with thousands of blocks.
#define A(x) x x x x
#define B(x) A(x) A(x) A(x) A(x)
#define WORK a = a * 31 + b; b ^= a >> 7; table[a & 15] += b;
#define BLOCK if (a & 1 << (b & 15)) { a += b; } else { b -= a | 1; }
static u64 table[16];

APART u64 over(int c, u64 a, u64 b) { if (c) { B(B(WORK)) } else { a ^= b; } return a + b; }
APART u64 either(int c, u64 a, u64 b) { if (c > 3) { B(A(WORK)) } else { B(B(WORK)) ++a; } return a ^ b; }
APART u64 loop(int n, u64 a, u64 b) { while (n--) { B(B(WORK)) if (a % 7 == 3) break; if (a % 5 == 1) continue; b += 3; } return a + b; }
APART u64 blocks(u64 a, u64 b) { B(B(A(BLOCK))) return a - b; }
APART u64 out(int n, u64 a, u64 b) { for (int k = 0; k < n; ++k) { if (a == 12345) return 1; B(B(WORK)) if (b == 54321) goto end; } a += 5; end: return a * 3 + b; }
APART u64 choose(int c, u64 a, u64 b) { switch (c) { case 0: B(B(WORK)) break; case 1: B(A(BLOCK)) case 2: B(A(WORK)) return a; case 3: return b; case 4: B(B(BLOCK)) break; default: a = 0; } return a + b; }

int main(void) {
    for (int k = 0; k < 9; ++k) take(over(k & 1, k, 5)), take(either(k, 3, k)), take(loop(k, k, 9)), take(blocks(k, k * 77)), take(out(k, 1, k)), take(choose(k, k, 3));
    for (int k = 0; k < 16; ++k) take(table[k]);
    say("far");
}
