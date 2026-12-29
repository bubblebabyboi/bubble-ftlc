// MIT License, see LICENSE

void __builtin_ftl_vop(long enc, void* d, const void* a, const void* b);
void __builtin_ftl_vsplat(long lanes, void* d, long x);
void __builtin_ftl_vsplatf(long lanes, void* d, double x);
// op 0 reads the exception flags, 1 writes them, 2 reads the rounding mode, 3 writes it.
#define __FTL_FENV(op, p) __builtin_ftl_asm(22 | (op) << 8, 0, (p))
int fegetround(void) {
  unsigned c;
  __FTL_FENV(2, &c);
  return (int)c;
}
int fesetround(int r) {
  if (r & ~3) return 1;
  __FTL_FENV(3, &r);
  return 0;
}
int fetestexcept(int e) {
  unsigned s;
  __FTL_FENV(0, &s);
  return (int)(s & (unsigned)e & 0x1f);
}
int feclearexcept(int e) {
  unsigned s;
  __FTL_FENV(0, &s);
  s &= ~((unsigned)e & 0x1f);
  __FTL_FENV(1, &s);
  return 0;
}
int feraiseexcept(int e) {
  unsigned s;
  __FTL_FENV(0, &s);
  s |= (unsigned)e & 0x1f;
  __FTL_FENV(1, &s);
  return 0;
}
int fegetenv(fenv_t* e) {
  unsigned s;
  __FTL_FENV(0, &s);
  *e = (unsigned)fegetround() << 5 | s;
  return 0;
}
int fesetenv(const fenv_t* e) {
  unsigned v = e == (const fenv_t*)-1L ? 0 : *e, s = v & 0x1f;
  __FTL_FENV(1, &s);
  return fesetround((int)(v >> 5 & 3));
}
int feholdexcept(fenv_t* e) {
  fegetenv(e);
  return feclearexcept(0x1f);
}
int fegetexcept(void) { return 0; }
int feenableexcept(int e) { return e & 0x1f ? -1 : 0; }
int fedisableexcept(int e) {
  (void)e;
  return 0;
}
static int __ftl_fma_check(void) { return __ftl_fma_hw = 2; }
int __builtin_cpu_supports(const char* f) { return 0; }
int __builtin_cpu_is(const char* name) { return 0; }
void __clear_cache(void* begin, void* end) { __builtin_ftl_asm(34, begin, end); }

// Strings, eight bytes at a time. A misaligned load traps, so whole words are only read from multiples of 8; such a word
// never reaches into another page than its first byte.
#define __FTL_WORD_AT(p) (*(const unsigned long*)(p))
#define __FTL_DIFFER(k) if (x = (unsigned char)a[k], y = (unsigned char)b[k], !x || x != y) return x - y;
__attribute__((noinline, pure)) int strcmp(const char* a, const char* b) {
  int x, y;
  if ((((unsigned long)a ^ (unsigned long)b) & 7) == 0) {
    for (; (unsigned long)a & 7; a++, b++) __FTL_DIFFER(0)
    for (;; a += 8, b += 8) {
      unsigned long v = __FTL_WORD_AT(a), w = __FTL_WORD_AT(b), d = (v ^ w) | __ftl_zeros(v);
      if (d) {
        int k = __builtin_ctzl(d) & 56;
        return (int)(v >> k & 255) - (int)(w >> k & 255);
      }
    }
  }
  for (;; a += 4, b += 4) { __FTL_DIFFER(0) __FTL_DIFFER(1) __FTL_DIFFER(2) __FTL_DIFFER(3) }
}
__attribute__((noinline, pure)) int strncmp(const char* a, const char* b, unsigned long n) {
  int x, y;
  if ((((unsigned long)a ^ (unsigned long)b) & 7) == 0) {
    for (; n && ((unsigned long)a & 7); a++, b++, n--) __FTL_DIFFER(0)
    for (; n >= 8; a += 8, b += 8, n -= 8)
      if (__FTL_WORD_AT(a) != __FTL_WORD_AT(b) || __ftl_zeros(__FTL_WORD_AT(a))) break;
  }
  for (; n; a++, b++, n--) __FTL_DIFFER(0)
  return 0;
}
__attribute__((pure)) unsigned long strlen(const char* s) {
  const char* p = s;
  for (; (unsigned long)p & 7; p++)
    if (!*p) return (unsigned long)(p - s);
  for (;; p += 8) {
    unsigned long z = __ftl_zeros(__FTL_WORD_AT(p));
    if (z) return (unsigned long)(p - s) + (unsigned long)(__builtin_ctzl(z) >> 3);
  }
}
__attribute__((noinline)) char* strchrnul(const char* s, int c) {
  unsigned long cc = (unsigned char)c * 0x0101010101010101UL;
  for (; (unsigned long)s & 7; s++)
    if (!*s || *s == (char)c) return (char*)s;
  for (;; s += 8) {
    unsigned long w = __FTL_WORD_AT(s), z = __ftl_zeros(w) | __ftl_zeros(w ^ cc);
    if (z) return (char*)s + (__builtin_ctzl(z) >> 3);
  }
}
__attribute__((pure)) void* memchr(const void* s, int c, unsigned long n) {
  const unsigned char* p = (const unsigned char*)s;
  unsigned long cc = (unsigned char)c * 0x0101010101010101UL;
  for (; n && ((unsigned long)p & 7); n--, p++)
    if (*p == (unsigned char)c) return (void*)p;
  for (; n; p += 8, n = n > 8 ? n - 8 : 0) {
    unsigned long z = __ftl_zeros(__FTL_WORD_AT(p) ^ cc), k = z ? (unsigned long)(__builtin_ctzl(z) >> 3) : 8;
    if (z) return k < n ? (void*)(p + k) : 0;
  }
  return 0;
}
