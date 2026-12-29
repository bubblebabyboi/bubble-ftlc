#include "say.h"

APART int dense(int v) { switch (v) { case 0: return 10; case 1: return 21; case 2: return 35; case 3: return 4; case 4: return 99; case 5: return -5; case 6: return 60; case 7: return 71; default: return -1; } }
APART int holes(int v) { switch (v) { case -3: return 1; case -1: return 2; case 2: case 3: return 3; case 8: return 4; case 9: return 5; case 12: return 6; } return 0; }
APART int sparse(int v) { switch (v) { case 1: return 1; case 100: return 2; case 1000: return 3; case 2048: return 9; case 10000: return 4; case 1000000: return 5; case -2147483647 - 1: return 6; case 2147483647: return 7; default: return 8; } }
APART int by_long(i64 v) { switch (v) { case 0: return 1; case 0x100000000: return 2; case 0x100000001: return 3; case -1: return 4; case 0x7FFFFFFFFFFFFFFF: return 5; default: return 6; } }
APART int by_unsigned(unsigned v) { switch (v) { case 0xFFFFFFFF: return 1; case 0xFFFFFFFE: return 2; case 0xFFFFFFFD: return 3; case 0xFFFFFFFC: return 4; case 0xFFFFFFFB: return 5; case 0x80000000: return 6; default: return 7; } }
APART int by_char(signed char v) { switch (v) { case 'a' ... 'z': return 1; case 'A' ... 'Z': return 2; case '0' ... '9': return 3; case ' ': case '\t': case '\n': return 4; case -128: return 5; default: return 6; } }
APART int by_byte(u8 v) { switch (v) { case 250: return 1; case 251: return 2; case 252: return 3; case 253: return 4; case 254: return 5; case 255: return 6; case 0: return 7; default: return 8; } }
APART int falls(int v) { int r = 0; switch (v & 7) { case 0: r += 1; case 1: r += 10; case 2: r += 100; break; case 3: r += 5; default: r += 1000; case 7: r *= 2; } return r; }
APART int calls(int v) { switch (v % 6) { case 0: take(1); return 1; case 1: take(2); break; case 2: take(3); case 3: take(4); break; case 4: v = dense(v); break; case 5: v = holes(v); } return v; }
APART int nested(int a, int b) { switch (a & 3) { case 0: switch (b & 3) { case 0: return 1; case 1: return 2; case 2: return 3; } return 4; case 1: return b; case 2: switch (b) { case 5: return 6; default: break; } } return 7; }
APART const char* names(int v) { switch (v) { case 0: return "zero"; case 1: return "one"; case 2: return "two"; case 3: return "three"; case 4: return "four"; case 5: return "five"; } return "many"; }

// Duff's device, and a machine that runs a small program.
APART void copy(char* to, const char* from, int n) {
    int rounds = (n + 7) / 8;
    switch (n % 8) { case 0: do { *to++ = *from++; case 7: *to++ = *from++; case 6: *to++ = *from++; case 5: *to++ = *from++; case 4: *to++ = *from++; case 3: *to++ = *from++; case 2: *to++ = *from++; case 1: *to++ = *from++; } while (--rounds > 0); }
}
APART i64 machine(const u8* code, i64 a) {
    i64 b = 0;
    for (;;) switch (*code++) {
        case 0: return b;
        case 1: a += *code++; break;
        case 2: a -= *code++; break;
        case 3: b += a; break;
        case 4: { i64 t = a; a = b, b = t; break; }
        case 5: if (a > 0) code -= *code; else ++code; break;
        case 6: b ^= a << 3; break;
        case 7: b *= 3; break;
        case 8: a = -a; break;
        default: return -1;
    }
}
APART i64 jumps(const u8* code, i64 a) { // the same with addresses of labels
    static void* const to[] = {&&end, &&add, &&sub, &&sum, &&swap, &&loop, &&mix, &&three, &&minus};
    i64 b = 0;
    goto *to[*code++];
add: a += *code++; goto *to[*code++];
sub: a -= *code++; goto *to[*code++];
sum: b += a; goto *to[*code++];
swap: { i64 t = a; a = b, b = t; } goto *to[*code++];
loop: if (a > 0) code -= *code; else ++code; goto *to[*code++];
mix: b ^= a << 3; goto *to[*code++];
three: b *= 3; goto *to[*code++];
minus: a = -a; goto *to[*code++];
end: return b;
}

int main(void) {
    for (int i = 0; i < COUNT(edge); ++i) {
        i64 v = edge[i];
        take(dense(v)), take(holes(v)), take(sparse(v)), take(by_long(v)), take(by_unsigned(v)), take(by_char(v)), take(by_byte(v)), take(falls(v));
    }
    for (int v = -20; v < 130; ++v) {
        take(dense(v)), take(holes(v)), take(sparse(v)), take(by_long(v)), take(by_long(v + 0x100000000)), take(by_unsigned(v)), take(by_char(v)), take(by_byte(v)), take(falls(v));
        take(calls(v)), take(nested(v, v >> 2)), take(nested(v >> 2, v)), take(names(v)[2]);
    }
    static const char text[] = "a text of some length that is copied";
    char to[64];
    for (int n = 1; n < sizeof text; ++n) { copy(to, text, n); for (int k = 0; k < n; ++k) take(to[k]); }
    static const u8 code[] = {3, 7, 6, 2, 1, 5, 6, 8, 1, 9, 4, 3, 0}; // the loop goes back 6 bytes from its operand
    for (int a = 0; a < 30; ++a) take(machine(code, a)), take(jumps(code, a));
    say("switch");
}
