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
