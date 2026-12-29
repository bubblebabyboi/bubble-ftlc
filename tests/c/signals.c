#include "say.h"
#include <signal.h>
#include <stdlib.h>

static volatile sig_atomic_t seen, times;
static void on(int s) { seen = s == SIGUSR1 ? 1 : s == SIGTERM ? 2 : 3, ++times; }
static void last(int s) { say("abort"); _Exit(9); }

int main(void) {
    double x = 1.5;
    i64 y = edge[31];
    signal(SIGUSR1, on), signal(SIGTERM, on), signal(SIGINT, SIG_IGN);
    take(raise(SIGUSR1)), take(seen), raise(SIGTERM), take(seen), raise(SIGINT), take(seen), take(times), take(x * 2), take(y);
    struct sigaction a = {.sa_handler = on}, old;
    sigemptyset(&a.sa_mask), sigaction(SIGUSR1, &a, &old), take(old.sa_handler == on);
    sigset_t mask;
    sigemptyset(&mask), sigaddset(&mask, SIGUSR1), sigprocmask(SIG_BLOCK, &mask, 0);
    times = 0, raise(SIGUSR1), take(times), sigprocmask(SIG_UNBLOCK, &mask, 0), take(times);
    signal(SIGABRT, last), abort();
}
