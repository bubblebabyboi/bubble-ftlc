// MIT License, see LICENSE
// Copyright (c) 2026 Rysana, Inc.

// Functions that are copied into their callers even at -O0, in every kind of cycle of calls.
#include <cstdio>
#include <cstring>

#define ALWAYS [[gnu::always_inline]] static inline

static int far(int), mid(int), ring_two(int), big_two(int);

// A cycle in which every function calls the one that is copied.
ALWAYS int hop(int a) { return a <= 0 ? 1 : mid(a - 1) + 1; }
static int far(int a) { return hop(a) * 2; }
static int mid(int a) { return a & 1 ? far(a - 1) : hop(a - 2); }

// A cycle with functions in it that do not call it themselves.
ALWAYS int ring(int a) { return a <= 0 ? 3 : ring_two(a - 1) + 1; }
static int ring_four(int a) { return ring(a) + 1; }
static int ring_three(int a) { return ring_four(a) * 3 % 1009; }
static int ring_two(int a) { return ring_three(a) - 1; }

// The same with memory on the stack, for more calls than would fit if each had many copies of it.
ALWAYS int big(int a) {
    char text[200];
    std::memset(text, a & 63, sizeof text);
    return a <= 0 ? 0 : big_two(a - 1) + text[a % 200];
}
static int big_three(int a) { return big(a); }
static int big_two(int a) { return big_three(a) + 1; }

// Two that are copied and call each other, and one that calls itself.
ALWAYS int odd(int a);
ALWAYS int even(int a) { return a == 0 ? 1 : odd(a - 1); }
ALWAYS int odd(int a) { return a == 0 ? 0 : even(a - 1); }
ALWAYS int fib(int a) { return a < 2 ? a : fib(a - 1) + fib(a - 2); }

// Copies of copies, and one that nobody calls.
ALWAYS int one(int a) { return a + 1; }
ALWAYS int two(int a) { return one(one(a)); }
ALWAYS int four(int a) { return two(two(a)); }
ALWAYS int unused(int a) { return four(a) + hop(a); }

struct Point {
    int x, y, z, w;
    ALWAYS Point at(int a) { return {a, one(a), two(a), four(a)}; }
    [[gnu::always_inline]] int sum() const { return x + y + z + w; }
};

int main(int argc, char**) {
    int (*by_pointer)(int) = four;
    std::printf("%d %d %d\n", hop(argc + 9), far(argc + 6), mid(20));
    std::printf("%d %d\n", ring(argc + 30), ring_two(7));
    std::printf("%d\n", big(argc + 5000));
    std::printf("%d %d %d\n", even(argc + 9), odd(argc + 9), fib(argc + 14));
    std::printf("%d %d %d\n", four(argc), by_pointer(argc), Point::at(argc).sum());
}
