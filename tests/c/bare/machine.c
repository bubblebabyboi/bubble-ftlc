// The core itself: CSRs, inline assembly of more than one instruction, traps that the program handles, a timer interrupt.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define CSR(name) ({ uint64_t v_; __asm__ volatile("csrr %0, " #name : "=r"(v_)); v_; })
#define MTIMECMP (*(volatile uint64_t*)0x02004000)
#define MTIME (*(volatile uint64_t*)0x0200BFF8)

static volatile unsigned long causes[8], traps, value, ticks;
// Called for every trap; returns where to go on. The one in the library would print the cause and end the program.
unsigned long slop_trap_dispatch(unsigned long* frame) {
    unsigned long cause = CSR(mcause), pc = CSR(mepc);
    volatile double other = 1.0;
    other = other / 3; // the interrupted code must not see that the float registers and flags changed
    if (cause >> 63) {
        MTIMECMP = ~0UL, ++ticks;
        return pc;
    }
    if (traps < 8) causes[traps] = cause;
    ++traps, value = CSR(mtval);
    if (cause == 11) frame[10] = frame[10] * 2 + frame[11]; // ecall: a0 is the answer
    return pc + ((*(unsigned short*)pc & 3) == 3 ? 4 : 2);
}

static uint64_t count(uint64_t n, uint64_t* rounds) {
    uint64_t before, after, k;
    __asm__ volatile("csrr %0, minstret\n li %2, 0\n mv t0, %3 # a comment\n"
                     "1: addi t0, t0, -1; addi %2, %2, 1\n bnez t0, 1b\n csrr %1, minstret"
                     : "=&r"(before), "=&r"(after), "=&r"(k) : "r"(n) : "t0");
    *rounds = k;
    return after - before;
}
static double divide(double a, double b) {
    double r;
    __asm__ volatile("fdiv.d %0, %1, %2" : "=f"(r) : "f"(a), "f"(b));
    return r;
}
static float together(float a, int b, int* whole) {
    float r;
    __asm__("fcvt.d.w ft0, %3\n fcvt.s.d ft0, ft0\n fadd.s %0, %2, ft0\n addi %1, %3, 1" : "=f"(r), "=r"(*whole) : "f"(a), "r"(b) : "ft0");
    return r;
}
static long call(long a, long b) {
    register long x __asm__("a0") = a;
    register long y __asm__("a1") = b;
    __asm__ volatile("ecall" : "+r"(x) : "r"(y) : "memory");
    return x;
}

int main(void) {
    printf("hart %lu, float unit %s\n", (unsigned long)CSR(mhartid), CSR(mstatus) >> 13 & 3 ? "on" : "off");
    uint64_t rounds, n = count(100, &rounds);
    printf("%lu instructions, %lu rounds\n", (unsigned long)n, (unsigned long)rounds);
    long words[3] = {1, 2, 3}, sum = 0;
    __asm__("ld %0, %1\n ld t1, 8(%2)\n add %0, %0, t1\n .rept 3\n addi %0, %0, 10\n .endr" : "=&r"(sum) : "m"(words[0]), "r"(words) : "t1");
    __asm__("sd %1, %0\n j 2f\n sd zero, %0\n2:" : "=m"(words[2]) : "r"(sum));
    int32_t folded = -5;
    __asm__("bgez %0, .Ldone%=\n negw %0, %0\n.Ldone%=:" : "+r"(folded));
    int whole;
    const float f = together(0.5f, 41, &whole);
    printf("%ld %ld %d, %.3f %.2f %d\n", sum, words[2], folded, divide(1, 8), f, whole);

    double kept[10];
    for (int k = 0; k < 10; ++k) kept[k] = sqrt(k + 2);
    const long answer = call(20, 2);
    __asm__ volatile(".word 0xffffffff");
    uint64_t loaded = 7;
    __asm__ volatile("lw %0, 0(%1)" : "+r"(loaded) : "r"((char*)words + 1));
    double all = 0;
    for (int k = 0; k < 10; ++k) all += kept[k] * kept[k];
    printf("ecall %ld, %lu traps: %lu %lu %lu, at an address that ends in %lu, %lu, %.6f\n", answer, traps, causes[0], causes[1], causes[2], value & 7,
           (unsigned long)loaded, all);

    MTIMECMP = MTIME + 1000;
    __asm__ volatile("csrs mie, %0" : : "r"(1 << 7));
    __asm__ volatile("csrsi mstatus, 8");
    while (!ticks) __asm__ volatile("wfi");
    printf("%lu timer interrupt\n", ticks);
    return 3;
}
