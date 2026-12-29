// Calls that wait: for a file, for a time, for another thread or for another program. And file times and links.
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int to[2], back[2];
static int status;
static volatile int got;
static double now(void) { struct timespec t; return clock_gettime(CLOCK_MONOTONIC, &t), t.tv_sec + t.tv_nsec / 1e9; }
static void* writer(void* p) { for (int k = 0; k < 3; ++k) usleep(10000), write(to[1], "abc" + k, 1); return p; }
static void* echo(void* p) { for (char c; read(to[0], &c, 1) == 1 && c != 'z';) ++c, write(back[1], &c, 1); return p; }
static void* poke(void* p) { return usleep(20000), pthread_kill(*(pthread_t*)p, SIGUSR1), p; }
static void on(int s) { got = s; }

int main(int argc, char** argv) {
    if (argc > 1) return printf("%s\n", argv[1]), 7;
    pthread_t t, me = pthread_self();
    char c, name[500], link[500], line[90];
    if (pipe(to) || pipe(back)) return 1;
    struct pollfd in = {to[0], POLLIN, 0}, none = {back[0], POLLIN, 0};
    double from = now();
    printf("%d %d ", poll(&none, 1, 50), none.revents), printf("%d\n", now() - from > 0.045);

    pthread_create(&t, 0, writer, 0);
    for (int k = 0; k < 3; ++k) printf("%d ", poll(&in, 1, -1)), printf("%d ", in.revents), read(to[0], &c, 1), printf("%c\n", c);
    pthread_join(t, 0), pthread_create(&t, 0, writer, 0), from = now();
    printf("%d ", poll(&none, 1, 60)), printf("%d\n", now() - from > 0.055), pthread_join(t, 0);

    fd_set s;
    struct timeval time = {0, 30000};
    FD_ZERO(&s), FD_SET(back[0], &s), printf("%d ", select(back[0] + 1, &s, 0, 0, &time)), printf("%d\n", FD_ISSET(back[0], &s) != 0);
    FD_ZERO(&s), FD_SET(to[0], &s), printf("%d ", select(to[0] + 1, &s, 0, 0, 0)), printf("%d\n", FD_ISSET(to[0], &s) != 0), read(to[0], line, 3);

    pthread_create(&t, 0, echo, 0);
    for (c = 'k'; c < 'p'; ++c) write(to[1], &c, 1), read(back[0], line, 1), putchar(line[0]);
    puts(""), write(to[1], "z", 1), pthread_join(t, 0);
    struct sigaction action = {.sa_handler = on};
    sigaction(SIGUSR1, &action, 0), pthread_create(&t, 0, poke, &me);
    printf("%d ", poll(&none, 1, 10000)), printf("%d %d\n", errno == EINTR, got == SIGUSR1), pthread_join(t, 0), fflush(stdout);

    FILE* f = popen("echo from the shell; exit 3", "r");
    if (f) printf("%s", fgets(line, sizeof line, f)), status = pclose(f), printf("%d\n", WEXITSTATUS(status)), fflush(stdout);
    if ((f = popen("cat", "w"))) fprintf(f, "to the shell\n"), printf("%d\n", pclose(f));

    int id = fork();
    if (!id) for (;;) pause();
    printf("%d ", kill(id, SIGTERM)), printf("%d ", waitpid(id, &status, 0) == id), printf("%d\n", WIFSIGNALED(status) && WTERMSIG(status) == SIGTERM), fflush(stdout);
    if (!(id = fork())) execl(argv[0], argv[0], "itself again", (char*)0), _exit(1);
    printf("%d ", waitpid(id, &status, 0) == id), printf("%d\n", WEXITSTATUS(status));

    if (!(id = fork())) _exit(read(to[0], &c, 1) == 1 ? c : 0); // until the thread writes
    pthread_create(&t, 0, writer, 0), printf("%d ", waitpid(id, &status, 0) == id), printf("%c\n", WEXITSTATUS(status)), pthread_join(t, 0);

    snprintf(name, sizeof name, "%s.data", argv[0]), snprintf(link, sizeof link, "%s.link", argv[0]); // next to the program
    struct stat a, b;
    struct timeval times[2] = {{1000, 0}, {2000, 0}};
    close(open(name, O_CREAT | O_RDWR, 0644)), printf("%d ", utimes(name, times)), stat(name, &a), printf("%d\n", (int)a.st_mtime);
    printf("%d ", symlink(name, link)), lstat(link, &b), stat(link, &a), printf("%d %d %d\n", S_ISLNK(b.st_mode), S_ISREG(a.st_mode), (int)a.st_mtime), unlink(link), unlink(name);
}
