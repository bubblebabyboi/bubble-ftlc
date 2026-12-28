# Compatibility

Ordinary C23 and C++23 compiles as it does with GCC and Clang. This page lists what does not. bubble-ftlc has the same
differences as upstream FTLC: it changes how fast the compiler runs, not what it accepts or what it writes.

## Linking

- **No prebuilt libraries.** ftlc links only what it compiled: no `.a`, `.o` or `.dylib` from another compiler. Give it
  the library's sources instead. `-lm` and `-lpthread` are accepted and need nothing.
- **No shared libraries**, neither made nor loaded.
- **Apple's frameworks do not compile** (AppKit, Foundation, Dispatch).
- Without `-g` a program does not contain its own functions' names, so debuggers and profilers show no function names.

## Options

- An unknown `-f` option is an error.
- `-ffast-math`, `-fno-exceptions` and `-fno-rtti` do nothing. Neither does `-D_FORTIFY_SOURCE`, which gets a warning.
- The only sanitizer is `-fsanitize=undefined`. No OpenMP and no `--coverage`.

## Language

- C++ is C++23 whatever older `-std=` you give, so things C++17 and C++20 removed are gone.
- Implicit `int` and undeclared functions are errors in every C mode.
- The only modules are `import std;` and `import std.compat;`.
- A function pointer is a small number, not an address. Only assembly that calls through one notices.
- `long double` is a `double` on arm64, and `int64_t` is `long` where Apple's headers use `long long`.
- `_BitInt` goes up to 128 bits.

## Library

ftlc has its own C and C++ standard libraries. Do not rely on another library's exact values for these:

- `sizeof` of library types. A `std::string` is 24 bytes.
- The sequence of `rand()`, of seeded `<random>` distributions and of `std::shuffle`. Engines such as `std::mt19937`
  give the standard's values.
- The iteration order of unordered containers.
- The order `std::sort` leaves equal elements in.
- The last digit of some math functions.

Missing: `std::wregex` and the POSIX regex grammars, locales other than `"C"`, `"POSIX"` and `"C.UTF-8"` and time
zones other than UTC in `<chrono>`. The Bessel functions of C (`j0`, `y0`, `jn`) are missing too; those of C++17 are there.

**Out of memory:** `new` throws `std::bad_alloc` only inside a `try` block of the same function. Elsewhere, and inside
containers, the program stops. `malloc` and `new (std::nothrow)` return null as usual.

## When something is not supported

The compiler says `FTLC does not support <feature>`. Another option will not help; the code has to change.
