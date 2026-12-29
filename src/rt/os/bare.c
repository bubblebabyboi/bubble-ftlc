// MIT License, see LICENSE

// The machine without an operating system: machine mode on one core, RAM from 0x80000000 to 0x88000000, and a 16550 UART for the
// standard streams. The start-up code in arch/rv64/codegen.cpp calls __ftl_host_init. A program can bring its own slop_exit and
// slop_trap_dispatch, as the Slopcore SDK does: they are used in the place of the two here.

// The linker puts these where they belong. The heap grows down from _ram_end; above it are 8 MB of stack.
char _bss_start[8];
char _bss_end[8];
char _end[16];
char _ram_end[16];
#define __FTL_RAM 0x80000000UL
#define __FTL_UART ((volatile unsigned char*)0x10000000)
#define __FTL_NS_PER_CYCLE 10 // 100 MHz, as the SDK assumes

static void __ftl_uart_put(char c) {
  while (!(__FTL_UART[5] & 0x20)) {}
  __FTL_UART[0] = (unsigned char)c;
}
static void __ftl_uart_write(const char* p, long n) {
  for (long i = 0; i < n; i++) {
    if (p[i] == '\n') __ftl_uart_put('\r');
    __ftl_uart_put(p[i]);
  }
}
static void __ftl_uart_text(const char* s) { __ftl_uart_write(s, (long)strlen(s)); }
static void __ftl_uart_hex(unsigned long v) {
  __ftl_uart_text("0x");
  int k = 60;
  while (k && !(v >> k)) k -= 4;
  for (; k >= 0; k -= 4) __ftl_uart_put("0123456789abcdef"[v >> k & 15]);
}
static unsigned long __ftl_cycles(void) {
  unsigned long v;
  __asm__ volatile("csrr %0, mcycle" : "=r"(v));
  return v;
}

void slop_exit(int code) {
  if (!code) __ftl_uart_text("SLOP TEST PASS\n");
  else {
    char b[8];
    int n = 0;
    for (code &= 255; code || !n; code /= 10) b[7 - n++] = (char)('0' + code % 10);
    __ftl_uart_text("SLOP TEST FAIL exit code ");
    __ftl_uart_write(b + 8 - n, n);
    __ftl_uart_text("\n");
  }
}
__attribute__((noreturn)) static void __ftl_bare_exit(int code) {
  slop_exit(code & 255);
  __asm__ volatile("csrw mie, zero");
  for (;;) __asm__ volatile("wfi");
}

// A trap that nobody handles: says what happened and where. frame[k] is register k. Returns where to go on.
unsigned long slop_trap_dispatch(unsigned long* frame) {
  static const char* const why[16] = {
      "instruction address misaligned", "instruction access fault", "illegal instruction", "breakpoint", "load address misaligned",
      "load access fault", "store address misaligned", "store access fault", "ecall", "ecall", 0, "ecall", "instruction page fault",
      "load page fault", 0, "store page fault"};
  unsigned long cause, pc, value;
  __asm__ volatile("csrr %0, mcause" : "=r"(cause));
  __asm__ volatile("csrr %0, mepc" : "=r"(pc));
  __asm__ volatile("csrr %0, mtval" : "=r"(value));
  __ftl_uart_text("\nSLOP TRAP mcause=");
  __ftl_uart_hex(cause);
  __ftl_uart_text(" (");
  __ftl_uart_text((long)cause < 0 ? "interrupt" : cause < 16 && why[cause] ? why[cause] : "unknown");
  __ftl_uart_text(") mepc=");
  __ftl_uart_hex(pc);
  __ftl_uart_text(" mtval=");
  __ftl_uart_hex(value);
  __ftl_uart_text(" ra=");
  __ftl_uart_hex(frame[1]);
  __ftl_uart_text(" sp=");
  __ftl_uart_hex(frame[2]);
  __ftl_uart_text("\n");
  __ftl_bare_exit(132);
}

int __ftl_argc;
char** __ftl_argv;
// The start-up code calls it with 0: clears .bss and returns argv, behind which the empty environment lies. Each trap calls it with
// the registers.
unsigned long __ftl_host_init(unsigned long* frame) {
  if (frame) return slop_trap_dispatch(frame);
  static char* start[] = {(char*)"program", 0, 0};
  unsigned long bss = (unsigned long)_bss_start;
  memset((void*)bss, 0, (unsigned long)_bss_end - bss);
  __ftl_argc = 1, __ftl_argv = start, environ = start + 2;
  return (unsigned long)start;
}
__FTL_BARE(exit) { __ftl_bare_exit((int)a); }
__FTL_BARE(exit_group) { __ftl_bare_exit((int)a); }

// Files: the UART behind 0, 1 and 2. There are no others, so opening one fails as if it did not exist.
__FTL_BARE(write) {
  if (a != 1 && a != 2) return -9;
  __ftl_uart_write((const char*)b, c);
  return c;
}
__FTL_BARE(read) {
  char* p = (char*)b;
  long n = 0;
  if (a) return -9;
  while (n < c) {
    while (!(__FTL_UART[5] & 1))
      if (n) return n;
    char ch = (char)__FTL_UART[0];
    p[n++] = ch = ch == '\r' ? '\n' : ch;
    if (ch == '\n') break;
  }
  return n;
}
__FTL_BARE(writev) {
  const struct iovec* v = (const struct iovec*)b;
  long n = 0;
  for (long k = 0; k < c; k++) {
    long r = __FTL_NR_write(a, (long)v[k].iov_base, (long)v[k].iov_len, 0, 0, 0);
    if (r < 0) return r;
    n += r;
  }
  return n;
}
__FTL_BARE(readv) { return c < 1 ? 0 : __FTL_NR_read(a, (long)((struct iovec*)b)->iov_base, (long)((struct iovec*)b)->iov_len, 0, 0, 0); }
static long __ftl_open_file(long fd, long result) { return fd >= 0 && fd < 3 ? result : -9; }
__FTL_BARE(close) { return __ftl_open_file(a, 0); }
__FTL_BARE(fstat) {
  if (a < 0 || a > 2) return -9;
  struct stat* st = (struct stat*)b;
  memset(st, 0, sizeof *st);
  st->st_mode = 0020620, st->st_nlink = 1, st->st_blksize = 1024;
  return 0;
}
__FTL_BARE(ioctl) { return __ftl_open_file(a, b == 0x5401 ? 0 : -25); } // a terminal, but one without settings
__FTL_BARE(fcntl) { return __ftl_open_file(a, b == 3 ? 2 : b >= 1 && b <= 4 ? 0 : -22); }
__FTL_BARE(lseek) { return __ftl_open_file(a, -29); }
__FTL_BARE(pread64) { return __ftl_open_file(a, -29); }
__FTL_BARE(pwrite64) { return __ftl_open_file(a, -29); }
__FTL_BARE(fsync) { return __ftl_open_file(a, -22); }
__FTL_BARE(fdatasync) { return __ftl_open_file(a, -22); }
__FTL_BARE(ftruncate) { return __ftl_open_file(a, -22); }
__FTL_BARE(getdents64) { return __ftl_open_file(a, -20); }
__FTL_BARE(dup3) { return -9; } // freopen() wants it, after it has opened a file
__FTL_BARE(openat) { return c & 0100 ? -30 : -2; }
__FTL_BARE(newfstatat) { return d & 0x1000 && !*(const char*)b ? __FTL_NR_fstat(a, c, 0, 0, 0, 0) : -2; }
__FTL_BARE(faccessat) { return -2; }
__FTL_BARE(faccessat2) { return -2; }
__FTL_BARE(unlinkat) { return -2; }
__FTL_BARE(readlinkat) { return -2; }
__FTL_BARE(renameat2) { return -2; }
__FTL_BARE(truncate) { return -2; }
__FTL_BARE(linkat) { return -2; }
__FTL_BARE(symlinkat) { return -30; }
__FTL_BARE(mkdirat) { return -30; }
__FTL_BARE(chdir) { return strcmp((const char*)a, "/") ? -2 : 0; }
__FTL_BARE(getcwd) {
  if (b < 2) return -34;
  memcpy((void*)a, "/", 2);
  return 2;
}
char* realpath(const char* path, char* out) { return errno = 2, (char*)0; }

// Memory: RAM in pages of 4 KB, one bit for each that is taken. mmap() takes them from the top, sbrk() from below.
static unsigned long __ftl_pages[512];
static unsigned long __ftl_brk_at;
static long __ftl_page_of(unsigned long at) { return (long)((at + 4095 - __FTL_RAM) >> 12); }
static int __ftl_page_taken(long k) { return (int)(__ftl_pages[k >> 6] >> (k & 63) & 1); }
static void __ftl_page_mark(long k, long n, int taken) {
  for (; n > 0; k++, n--) __ftl_pages[k >> 6] = (__ftl_pages[k >> 6] & ~(1UL << (k & 63))) | (unsigned long)taken << (k & 63);
}
static long __ftl_page_low(void) { return __ftl_page_of(__ftl_brk_at ? __ftl_brk_at : (unsigned long)_end); }
static int __ftl_pages_free(long k, long n) {
  if (k < __ftl_page_low() || k + n > __ftl_page_of((unsigned long)_ram_end)) return 0;
  for (; n > 0; k++, n--)
    if (__ftl_page_taken(k)) return 0;
  return 1;
}
__FTL_BARE(brk) {
  unsigned long from = __ftl_brk_at ? __ftl_brk_at : (unsigned long)_end, to = (unsigned long)a;
  if (to < (unsigned long)_end || to > (unsigned long)_ram_end) return (long)from;
  if (to > from) {
    if (!__ftl_pages_free(__ftl_page_of(from), __ftl_page_of(to) - __ftl_page_of(from))) return (long)from;
    memset((void*)from, 0, to - from);
  }
  __ftl_brk_at = to;
  return (long)to;
}
__FTL_BARE(mmap) { // flag 0x4000000: the caller does not need zeros
  if (e >= 0 && !(d & 0x20)) return -19;
  if (b <= 0 || d & 0x10) return -22;
  long n = (b + 4095) >> 12, low = __ftl_page_low(), run = 0;
  for (long k = __ftl_page_of((unsigned long)_ram_end); k-- > low;) {
    if ((k & 63) == 63 && __ftl_pages[k >> 6] == ~0UL) {
      k -= 63, run = 0;
      continue;
    }
    run = __ftl_page_taken(k) ? 0 : run + 1;
    if (run < n) continue;
    __ftl_page_mark(k, n, 1);
    char* p = (char*)(__FTL_RAM + ((unsigned long)k << 12));
    if (!(d & 0x4000000)) memset(p, 0, (unsigned long)n << 12);
    return (long)p;
  }
  return -12;
}
static int __ftl_bad_pages(unsigned long at, long n) {
  return at & 4095 || n <= 0 || at < __FTL_RAM || at + (unsigned long)n > (unsigned long)_ram_end;
}
__FTL_BARE(munmap) {
  if (__ftl_bad_pages((unsigned long)a, b)) return -22;
  __ftl_page_mark(__ftl_page_of((unsigned long)a), (b + 4095) >> 12, 0);
  return 0;
}
__FTL_BARE(mremap) {
  if (__ftl_bad_pages((unsigned long)a, b) || c <= 0 || d & 2) return -22;
  long k = __ftl_page_of((unsigned long)a), was = (b + 4095) >> 12, n = (c + 4095) >> 12;
  if (n <= was) return __ftl_page_mark(k + n, was - n, 0), a;
  if (__ftl_pages_free(k + was, n - was)) {
    __ftl_page_mark(k + was, n - was, 1);
    memset((char*)a + (was << 12), 0, (unsigned long)(n - was) << 12);
    return a;
  }
  if (!(d & 1)) return -12;
  long to = __FTL_NR_mmap(0, c, 3, 0x4000022, -1, 0);
  if (to < 0) return to;
  memcpy((void*)to, (void*)a, (unsigned long)was << 12);
  memset((char*)to + (was << 12), 0, (unsigned long)(n - was) << 12);
  __ftl_page_mark(k, was, 0);
  return to;
}
__FTL_BARE(madvise) {
  if (c == 4) memset((void*)a, 0, (unsigned long)(b + 4095) & ~4095UL);
  return 0;
}
__FTL_BARE(mprotect) { return (c & 3) == 3 ? 0 : -38; } // all of RAM can be read, written and run
__FTL_BARE(sysinfo) {
  unsigned long* s = (unsigned long*)a;
  long low = __ftl_page_low(), top = __ftl_page_of((unsigned long)_ram_end), left = 0;
  memset(s, 0, 112);
  for (long k = low; k < top; k++) left += !__ftl_page_taken(k);
  s[0] = __ftl_cycles() * __FTL_NS_PER_CYCLE / 1000000000;
  s[4] = 128UL << 20, s[5] = (unsigned long)left << 12;
  ((unsigned*)s)[26] = 1;
  return 0;
}

// Time: every clock counts from the start of the core.
long __ftl_clock_gettime(long id, long* ts) {
  if (id < 0 || id > 11) return -22;
  unsigned long ns = __ftl_cycles() * __FTL_NS_PER_CYCLE;
  ts[0] = (long)(ns / 1000000000), ts[1] = (long)(ns % 1000000000);
  return 0;
}
__FTL_BARE(clock_gettime) { return __ftl_clock_gettime(a, (long*)b); }
__FTL_BARE(clock_getres) {
  if (a < 0 || a > 11) return -22;
  if (b) ((long*)b)[0] = 0, ((long*)b)[1] = __FTL_NS_PER_CYCLE;
  return 0;
}
static void __ftl_wait_until(unsigned long cycle) {
  while ((long)(cycle - __ftl_cycles()) > 0) {}
}
static unsigned long __ftl_in_cycles(const long* ts) { return ((unsigned long)ts[0] * 1000000000 + (unsigned long)ts[1]) / __FTL_NS_PER_CYCLE; }
__FTL_BARE(nanosleep) {
  const long* ts = (const long*)a;
  if (ts[0] < 0 || (unsigned long)ts[1] > 999999999) return -22;
  __ftl_wait_until(__ftl_cycles() + __ftl_in_cycles(ts));
  return 0;
}
__FTL_BARE(clock_nanosleep) {
  if (a < 0 || a > 11) return -22;
  if (!(b & 1)) return __FTL_NR_nanosleep(c, 0, 0, 0, 0, 0);
  __ftl_wait_until(__ftl_in_cycles((const long*)c));
  return 0;
}
__FTL_BARE(times) {
  if (a) memset((void*)a, 0, 32), *(long*)a = (long)(__ftl_cycles() * __FTL_NS_PER_CYCLE / 10000000);
  return (long)(__ftl_cycles() * __FTL_NS_PER_CYCLE / 10000000);
}
__FTL_BARE(getrusage) {
  memset((void*)b, 0, 144);
  unsigned long us = __ftl_cycles() * __FTL_NS_PER_CYCLE / 1000;
  ((unsigned long*)b)[0] = us / 1000000, ((unsigned long*)b)[1] = us % 1000000;
  return 0;
}

// Numbers that look random. The core has no source of real ones: never use them for keys.
__FTL_BARE(getrandom) {
  static unsigned long state;
  unsigned char* p = (unsigned char*)a;
  for (long k = 0; k < b; k++) {
    if (!(k & 7)) state = (state ^ __ftl_cycles()) * 6364136223846793005UL + 1442695040888963407UL;
    p[k] = (unsigned char)(state >> 33 >> (k & 3) * 8);
  }
  return b;
}

// One process with one thread.
__FTL_BARE(getpid) { return 1; }
__FTL_BARE(gettid) { return 1; }
__FTL_BARE(getppid) { return 0; }
__FTL_BARE(getuid) { return 0; }
__FTL_BARE(geteuid) { return 0; }
__FTL_BARE(getgid) { return 0; }
__FTL_BARE(getegid) { return 0; }
__FTL_BARE(sched_yield) { return 0; }
__FTL_BARE(getcpu) {
  if (a) *(unsigned*)a = 0;
  if (b) *(unsigned*)b = 0;
  return 0;
}
__FTL_BARE(sched_getaffinity) {
  if (b < 8) return -22;
  memset((void*)c, 0, (unsigned long)b);
  *(unsigned long*)c = 1;
  return 8;
}
__FTL_BARE(getrlimit) {
  unsigned long* l = (unsigned long*)b;
  l[0] = l[1] = a == 3 ? 8UL << 20 : a == 7 ? 3 : ~0UL;
  return 0;
}
__FTL_BARE(uname) {
  static const char* const f[6] = {"bare", "localhost", "1", "1", "riscv64", "(none)"};
  memset((void*)a, 0, 6 * 65);
  for (int k = 0; k < 6; k++) strcpy((char*)a + 65 * k, f[k]);
  return 0;
}
__FTL_BARE(futex) {
  if ((b & 127) == 1) return 0;
  if (*(volatile int*)a != (int)c) return -11;
  if (d) return __FTL_NR_nanosleep(d, 0, 0, 0, 0, 0), -110;
  __ftl_uart_text("\nthe only thread waits for itself\n");
  __ftl_bare_exit(134);
}

// Signals: only those that the program sends to itself.
static unsigned long __ftl_sig_kernel[65];
long __ftl_sig_tramp(long which) { return 2; }
__attribute__((noinline)) int sigsetjmp(long* env, int savemask) { return (int)__builtin_syscall(__FTL_NR_getpid) & 0; }
__FTL_BARE(rt_sigaction) {
  if (c) memset((void*)c, 0, 32), *(unsigned long*)c = __ftl_sig_kernel[a];
  if (b) __ftl_sig_kernel[a] = *(unsigned long*)b;
  return 0;
}
static unsigned long __ftl_sig_blocked; // signal 1 is bit 0
static unsigned long __ftl_sig_waiting;
static long __ftl_bare_raise(long sig) {
  if (sig < 0 || sig > 64) return -22;
  if (!sig || __ftl_sig_kernel[sig] == 1) return 0;
  if (__ftl_sig_blocked >> (sig - 1) & 1) return __ftl_sig_waiting |= 1UL << (sig - 1), 0;
  if (__ftl_sig_kernel[sig]) {
    if (__ftl_sig_flags[sig] & 0x80000000) __ftl_sig_kernel[sig] = 0;
    siginfo_t si;
    memset(&si, 0, sizeof si);
    si.si_signo = (int)sig, si.si_code = -6, si.si_pid = 1;
    __ftl_sig_dispatch((int)sig, &si, 0);
    return 0;
  }
  if (sig == 17 || sig == 18 || sig == 23 || sig == 28) return 0;
  __ftl_bare_exit(128 + (int)sig);
}
__FTL_BARE(rt_sigprocmask) {
  if (c) *(unsigned long*)c = __ftl_sig_blocked;
  if (!b) return 0;
  unsigned long m = *(unsigned long*)b;
  __ftl_sig_blocked = a == 0 ? __ftl_sig_blocked | m : a == 1 ? __ftl_sig_blocked & ~m : m;
  for (unsigned long now; (now = __ftl_sig_waiting & ~__ftl_sig_blocked);) {
    __ftl_sig_waiting &= ~(now & -now);
    __ftl_bare_raise(1 + __builtin_ctzl(now));
  }
  return 0;
}
__FTL_BARE(rt_sigpending) { return *(unsigned long*)a = __ftl_sig_waiting, 0; }
__FTL_BARE(kill) { return a == 0 || a == 1 || a == -1 ? __ftl_bare_raise(b) : -3; }
__FTL_BARE(tgkill) { return a == 1 && b == 1 ? __ftl_bare_raise(c) : -3; }
