// All of the memory: malloc until there is no more, what the linker says about it, and what is there of the rest of the library.
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

extern char _bss_start[], _bss_end[], _end[], _ram_end[];
static long zeros[50];
static int data = 5;
static volatile int handled;
static void on(int s) { handled = s; }

static size_t fill(size_t piece, void** list) {
    size_t n = 0;
    void* last = 0;
    for (void** p; (p = malloc(piece)); ++n) memset((char*)p + piece - 8, 0x5a, 8), *p = last, last = p;
    *list = last;
    return n * piece >> 20;
}
static void release(void* list) {
    for (void* next; list; list = next) next = *(void**)list, free(list);
}

int main(void) {
    int clear = 0;
    for (int k = 0; k < 50; ++k) clear += !zeros[k];
    printf("%d zeros, %d, %d\n", clear, data, (char*)zeros >= _bss_start && (char*)(zeros + 50) <= _bss_end && (size_t)_bss_end <= (size_t)_end);
    printf("program at %#lx, stack above %#lx: %d\n", (unsigned long)_end >> 24 << 24, (unsigned long)_ram_end, (char*)&clear > _ram_end);
    void* used[100];
    for (int k = 0; k < 100; ++k) used[k] = memset(malloc(30u + 3000u * (unsigned)k), 0x5a, 30u + 3000u * (unsigned)k);
    for (int k = 0; k < 100; ++k) free(used[k]);
    char* p = calloc(1, 300000);
    long dirty = 0;
    for (int k = 0; k < 300000; ++k) dirty += p[k] != 0;
    strcpy(p, "kept"), p = realloc(p, 5000000), dirty += strcmp(p, "kept") != 0, free(p);
    for (int size = 1; size < 3000; size += 7) {
        char* q = calloc(1, (size_t)size);
        for (int k = 0; k < size; ++k) dirty += q[k] != 0;
        memset(q, 0x5a, (size_t)size);
        if (size & 1) free(q);
    }
    printf("%ld not clear\n", dirty);

    const size_t pieces[] = {10000000, 100000, 1000000, 40};
    for (int k = 0; k < 4; ++k) {
        void* list;
        const size_t mb = fill(pieces[k], &list);
        printf("pieces of %zu: %s, errno %d\n", pieces[k], mb > 80 && mb < 120 ? "all of it" : "wrong", errno);
        release(list), errno = 0;
    }

    const clock_t from = clock();
    struct timespec nap = {0, 200000}, now;
    nanosleep(&nap, 0), clock_gettime(CLOCK_MONOTONIC, &now);
    const long ticks = (long)(clock() - from);
    printf("slept %s, %s\n", ticks >= 200 && ticks < 2000 ? "well" : "badly", now.tv_sec < 100 ? "young" : "old");
    printf("open: %d, errno %d; environment: %s; terminal: %d\n", open("no-such-file", O_RDONLY), errno, getenv("HOME") ? "yes" : "empty", isatty(1));
    signal(SIGUSR1, on), raise(SIGUSR1);
    printf("signal %d\n", handled == SIGUSR1);
    atexit((void (*)(void))fflush);
    fputs("the last line, ", stdout), fprintf(stderr, "to stderr, "), fputs("done\n", stdout);
    exit(0);
}
