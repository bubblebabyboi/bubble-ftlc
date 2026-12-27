# Benchmarks

## Results

Median times on an Apple M4 with nothing else running, 27 December 2026. [`benchmarks/m4.txt`](../benchmarks/m4.txt)
has every single run.

| Code | Option | GCC 15 | Clang 23 | FTLC 0.4.26 | **bubble-ftlc** | Less time than FTLC |
|---|---|--:|--:|--:|--:|--:|
| nlohmann/json | `-O0` | 1.31 s | 671 ms | 42.0 ms | **37.9 ms** | 10% |
| nlohmann/json | `-O3` | 2.27 s | 1.01 s | 59.9 ms | **52.7 ms** | 12% |
| SQLite | `-O0` | 2.02 s | 477 ms | 90.0 ms | **88.3 ms** | 2% |
| SQLite | `-O3` | 17.5 s | 5.07 s | 209 ms | **202 ms** | 3% |
| zstd | `-O0` | 1.53 s | 598 ms | 44.1 ms | **39.3 ms** | 11% |
| zstd | `-O3` | 5.76 s | 1.35 s | 82.3 ms | **74.5 ms** | 9% |
| FTLC itself | `-O0` | – | 19.7 s | 765 ms | **650 ms** | 15% |
| FTLC itself | `-O3` | – | 79.4 s | 1.54 s | **1.39 s** | 9% |
| Lua | `-O0` | 510 ms | 238 ms | 38.0 ms | **33.2 ms** | 13% |
| Lua | `-O3` | 1.24 s | 447 ms | 81.0 ms | **71.5 ms** | 12% |
| zlib | `-O0` | 262 ms | 143 ms | 15.4 ms | **13.1 ms** | 15% |
| zlib | `-O3` | 528 ms | 243 ms | 23.3 ms | **20.9 ms** | 10% |
| cJSON | `-O0` | 130 ms | 84.5 ms | 8.7 ms | **7.2 ms** | 17% |
| cJSON | `-O3` | 384 ms | 151 ms | 14.8 ms | **12.4 ms** | 16% |
| fmt | `-O0` | 733 ms | – | 36.2 ms | **31.9 ms** | 12% |
| fmt | `-O3` | 2.07 s | – | 52.3 ms | **46.5 ms** | 11% |
| tinyxml2 | `-O0` | 225 ms | 104 ms | 16.5 ms | **14.0 ms** | 15% |
| tinyxml2 | `-O3` | 1.08 s | 258 ms | 28.1 ms | **21.2 ms** | 24% |

Over all rows bubble-ftlc takes 12.2% less time than FTLC (95% range 12.1% to 12.3%). Clang takes about 14 times as
long as bubble-ftlc, and GCC about 30 times.

Two results are missing. FTLC's source does not support GCC on macOS, and Clang 23 does not accept fmt 11.0.2.

## How it was measured

- **Machine:** a Mac mini rented from AWS (`mac-m4.metal`): Apple M4, 4 fast and 6 efficient cores, 24 GB, macOS
  26.7.4.
- **What is timed:** from starting the compiler to a finished program, linking included.
- **Runs:** 30 of FTLC and bubble-ftlc and 10 of GCC and Clang for each row; for FTLC's own source 15 and 5. The
  compilers took turns in random order.
- **GCC and Clang** compiled each source file in its own process, up to ten at once, and then linked, as `make -j`
  does. FTLC takes all files in one command.
- **No caches** and no precompiled headers.
- **Same output:** FTLC and bubble-ftlc wrote identical programs for all nine codebases at `-O0`, `-O3` and `-Os`.

| Compiler | Version |
|---|---|
| GCC | 15.3.0, Homebrew |
| Clang | 23.1.8, Homebrew |
| FTLC | 0.4.26, the official Mac download |
| bubble-ftlc | commit `7a2c6b2`, built on that machine with `src/tools/macos_clang.sh` |

| Code | What is compiled |
|---|---|
| nlohmann/json 3.11.3 | a 15-line C++ program that writes and reads JSON with the single-header library |
| SQLite 3.46.1 | `sqlite3.c` and `shell.c`, 289,000 lines of C |
| zstd 1.5.6 | the library's common, compress and decompress parts and an example, 27,000 lines of C |
| FTLC | bubble-ftlc's own source as one C++ file |
| Lua 5.4.7 | the interpreter, 24,000 lines of C |
| zlib 1.3.1 | the library and `minigzip`, 10,000 lines of C |
| cJSON 1.7.18 | the library and its test program, 3,400 lines of C |
| fmt 11.0.2 | `format.cc` and a small C++ program that formats with it |
| tinyxml2 10.0.0 | the library and its test program, 5,800 lines of C++ |

## What this does not say

These are compile times only. They say nothing about how fast the compiled programs run, and `-O3` does not mean the
same work in each compiler. FTLC also has an advantage by design: its standard library is built into the compiler,
where GCC and Clang read headers from disk.

FTLC and bubble-ftlc can be compared exactly, because they write the same bytes.

## On a busy Mac

The same comparison on an Apple M3 laptop, 26 December 2026, while other programs kept every core busy. Everything
takes longer and the numbers are noisy, but the picture is the same: bubble-ftlc takes about 12% less time than FTLC.
Versions here were GCC 15.1.0 and Clang 23.1.5, and Clang built FTLC only once per option.

| Code | Option | GCC 15 | Clang 23 | FTLC 0.4.26 | **bubble-ftlc** |
|---|---|--:|--:|--:|--:|
| nlohmann/json | `-O0` | 5.4 s | 2.5 s | 143 ms | **114 ms** |
| nlohmann/json | `-O3` | 10.2 s | 4.1 s | 181 ms | **167 ms** |
| SQLite | `-O0` | 7.3 s | 1.6 s | 269 ms | **261 ms** |
| SQLite | `-O3` | 62.1 s | 19.6 s | 709 ms | **662 ms** |
| zstd | `-O0` | 7.0 s | 2.2 s | 134 ms | **110 ms** |
| zstd | `-O3` | 24.9 s | 5.9 s | 253 ms | **221 ms** |
| FTLC itself | `-O0` | – | 101.0 s | 2.6 s | **2.2 s** |
| FTLC itself | `-O3` | – | 380.2 s | 6.3 s | **5.8 s** |

## Run it yourself

[`benchmarks/bench.cpp`](../benchmarks/bench.cpp) does the runs. It has the list of the codebases and their files.

1. Make a directory and unpack the codebases in it, each under the name its archive has: `lua-5.4.7`, `zlib-1.3.1` and
   so on. Copy `tests/programs/json/app.cpp` there as `json_app.cpp` and `tests/programs/fmt/app.cpp` as `fmt_app.cpp`.
   For ftlc itself, put a built copy of this repository there as `bubble-ftlc`.
2. Run it with the compilers to compare. GCC and Clang need their C and their C++ command:

   ```sh
   ftlc run -O2 benchmarks/bench.cpp <directory> 10 ftlc=/path/to/ftlc bubble=/path/to/other/ftlc \
       clang=/usr/bin/clang,/usr/bin/clang++ only=lua only=zlib
   ```

Without `only=` it does all nine. Close other programs first: on a busy machine the difference between FTLC and
bubble-ftlc is hard to see. For quick checks while you change the compiler, see [Testing a change](testing.md).
