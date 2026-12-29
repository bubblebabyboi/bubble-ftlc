// MIT License, see LICENSE

// No operating system: what the library asks of Linux elsewhere is a function of bare.c here. A program that needs one that is not
// in this list does not compile.
#define __builtin_syscall(...) __FTL_SYSCALL6(__VA_ARGS__, 0, 0, 0, 0, 0, 0)
#define __FTL_SYSCALL6(n, a, b, c, d, e, f, ...) \
  n((long)(a), (long)(b), (long)(c), (long)(d), (long)(e), (long)(f))
#define __FTL_BARE(n) long __FTL_NR_##n(long a, long b, long c, long d, long e, long f)
__FTL_BARE(brk); __FTL_BARE(chdir); __FTL_BARE(clock_getres); __FTL_BARE(clock_gettime); __FTL_BARE(clock_nanosleep);
__FTL_BARE(close); __FTL_BARE(dup3); __FTL_BARE(exit); __FTL_BARE(exit_group); __FTL_BARE(faccessat); __FTL_BARE(faccessat2); __FTL_BARE(fcntl);
__FTL_BARE(fdatasync); __FTL_BARE(fstat); __FTL_BARE(fsync); __FTL_BARE(ftruncate); __FTL_BARE(futex); __FTL_BARE(getcpu);
__FTL_BARE(getcwd); __FTL_BARE(getdents64); __FTL_BARE(getegid); __FTL_BARE(geteuid); __FTL_BARE(getgid); __FTL_BARE(getpid);
__FTL_BARE(getppid); __FTL_BARE(getrandom); __FTL_BARE(getrlimit); __FTL_BARE(getrusage); __FTL_BARE(gettid); __FTL_BARE(getuid);
__FTL_BARE(ioctl); __FTL_BARE(kill); __FTL_BARE(linkat); __FTL_BARE(lseek); __FTL_BARE(madvise); __FTL_BARE(mkdirat);
__FTL_BARE(mmap); __FTL_BARE(mprotect); __FTL_BARE(mremap); __FTL_BARE(munmap); __FTL_BARE(nanosleep); __FTL_BARE(newfstatat);
__FTL_BARE(openat); __FTL_BARE(pread64); __FTL_BARE(pwrite64); __FTL_BARE(read); __FTL_BARE(readlinkat); __FTL_BARE(readv);
__FTL_BARE(renameat2); __FTL_BARE(rt_sigaction); __FTL_BARE(rt_sigpending); __FTL_BARE(rt_sigprocmask); __FTL_BARE(sched_getaffinity);
__FTL_BARE(sched_yield); __FTL_BARE(symlinkat); __FTL_BARE(sysinfo); __FTL_BARE(tgkill); __FTL_BARE(times); __FTL_BARE(truncate);
__FTL_BARE(uname); __FTL_BARE(unlinkat); __FTL_BARE(write); __FTL_BARE(writev);
#define __FTL_STAT_MODE_WORD 4
#define __FTL_HOST_AUXV {{6, 4096}, {17, 100}}
#define __FTL_O_DIRECTORY 0200000
