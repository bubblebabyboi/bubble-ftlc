# Benchmarks

## Full compiles

Median times on an Apple M4 with nothing else running, 27 December 2026. [`benchmarks/m4.txt`](../benchmarks/m4.txt)
has every single run.

| Code | Option | GCC 15 | Clang 23 | FTLC 0.4.26 | **bubble-ftlc** | Less time than FTLC |
|---|---|--:|--:|--:|--:|--:|
| nlohmann/json | `-O0` | 1.31 s | 671 ms | 42.1 ms | **37.7 ms** | 10% |
| nlohmann/json | `-O3` | 2.27 s | 1.01 s | 59.8 ms | **52.5 ms** | 12% |
| SQLite | `-O0` | 2.02 s | 477 ms | 90.1 ms | **85.5 ms** | 5% |
| SQLite | `-O3` | 17.5 s | 5.07 s | 209 ms | **198 ms** | 5% |
| zstd | `-O0` | 1.53 s | 598 ms | 43.0 ms | **37.7 ms** | 12% |
| zstd | `-O3` | 5.76 s | 1.35 s | 80.9 ms | **72.9 ms** | 10% |
| FTLC itself | `-O0` | – | 19.7 s | 774 ms | **657 ms** | 15% |
| FTLC itself | `-O3` | – | 79.4 s | 1.54 s | **1.37 s** | 11% |
| Lua | `-O0` | 510 ms | 238 ms | 36.7 ms | **31.9 ms** | 13% |
| Lua | `-O3` | 1.24 s | 447 ms | 79.9 ms | **69.9 ms** | 13% |
| zlib | `-O0` | 262 ms | 143 ms | 14.6 ms | **12.5 ms** | 14% |
| zlib | `-O3` | 528 ms | 243 ms | 22.4 ms | **20.3 ms** | 9% |
| cJSON | `-O0` | 130 ms | 84.5 ms | 8.2 ms | **6.9 ms** | 16% |
| cJSON | `-O3` | 384 ms | 151 ms | 14.4 ms | **12.1 ms** | 16% |
| fmt | `-O0` | 733 ms | – | 35.7 ms | **30.9 ms** | 13% |
| fmt | `-O3` | 2.07 s | – | 52.0 ms | **45.0 ms** | 13% |
| tinyxml2 | `-O0` | 225 ms | 104 ms | 16.1 ms | **13.7 ms** | 15% |
| tinyxml2 | `-O3` | 1.08 s | 258 ms | 27.8 ms | **20.9 ms** | 25% |

Over all rows bubble-ftlc takes 12.8% less time than FTLC (95% range 12.7% to 13.0%). The range is for the noise between
runs, not for the choice of code. Clang takes about 14 times as long as bubble-ftlc, and GCC about 31 times.

Two results are missing. FTLC's source does not support GCC on macOS, and Clang 23 does not accept fmt 11.0.2.

## After an edit

The same Mac and the same two compilers, now with their default settings. So bubble-ftlc
[keeps headers](command-line.md#kept-headers) and `ftlc run` [starts programs from memory](command-line.md#ftlc-run).
On the left the file is only compiled, on the right it is compiled and run with `ftlc run`.

| Program | Option | Compile: FTLC 0.4.26 | **bubble-ftlc** | Times faster | `ftlc run`: FTLC 0.4.26 | **bubble-ftlc** | Times faster |
|---|---|--:|--:|--:|--:|--:|--:|
| nlohmann/json | `-O0` | 43.4 ms | **15.1 ms** | 2.9 | 185 ms | **26.3 ms** | 7.1 |
| nlohmann/json | `-O3` | 61.5 ms | **29.9 ms** | 2.1 | 215 ms | **34.6 ms** | 6.2 |
| {fmt}, header-only | `-O0` | 34.3 ms | **11.9 ms** | 2.9 | 171 ms | **23.9 ms** | 7.1 |
| {fmt}, header-only | `-O3` | 50.8 ms | **26.0 ms** | 2.0 | 193 ms | **31.6 ms** | 6.1 |
| standard containers | `-O0` | 12.6 ms | **8.2 ms** | 1.5 | 140 ms | **27.5 ms** | 5.1 |
| standard containers | `-O3` | 19.5 ms | **14.9 ms** | 1.3 | 144 ms | **27.6 ms** | 5.2 |
| hello.c | `-O0` | 10.5 ms | **10.3 ms** | 1.0 | 120 ms | **19.6 ms** | 6.1 |
| hello.c | `-O3` | 5.7 ms | **4.6 ms** | 1.2 | 122 ms | **19.8 ms** | 6.1 |

- **What is timed:** from starting the compiler to its end; with `ftlc run`, to the end of the program.
- **The edit:** one function is added at the end of the file. Each row has 15 edits after 2 to warm up, and all of it
  was done twice, so there are 30 times for each compiler.
- **Turns:** for each edit both compilers build once, one right after the other, and then there is a pause of 30 ms.
  They take turns in going first.
- **Who goes first matters**, most of all with `ftlc run`: bubble-ftlc takes 22.1 ms for the JSON program at `-O0` when
  it goes first and 30.5 ms right after FTLC. So the table has the mean of two medians, one for each case. m4.txt has
  both.
- **hello.c** compiles in 3 to 4 ms with either compiler when nothing pauses in between. Its compile rows are mostly
  about how fast the Mac gets going again after a pause.

A person who edits leaves more time between two builds, and a Mac that has rested is slower at first. With a pause of
0.6 s after every build (median of 10 edits, compilers in random order) the JSON program gains less:

| Program | Option | What | FTLC 0.4.26 | **bubble-ftlc** | Times faster |
|---|---|---|--:|--:|--:|
| nlohmann/json | `-O0` | compile | 84.0 ms | **43.5 ms** | 1.9 |
| hello.c | `-O0` | compile | 16.2 ms | **15.0 ms** | 1.1 |
| nlohmann/json | `-O0` | `ftlc run` | 245 ms | **52.2 ms** | 4.7 |
| hello.c | `-O0` | `ftlc run` | 169 ms | **26.5 ms** | 6.4 |

The script that made these edits is not in this repository. The one for the table of builds after an edit is: see below.

## How the full compiles were measured

- **Machine:** a Mac mini rented from AWS (`mac-m4.metal`): Apple M4, 4 fast and 6 efficient cores, 24 GB, macOS
  26.7.4.
- **What is timed:** from starting the compiler to a finished program, linking included.
- **Runs:** 30 of FTLC and bubble-ftlc for each row, and 10 of GCC and Clang; for FTLC's own source 5 of Clang. The
  compilers took turns in random order.
- **GCC and Clang** compiled each source file in its own process, up to ten at once, and then linked, as `make -j`
  does. FTLC takes all files in one command.
- **Two sessions.** The runs of GCC and Clang are from earlier the same day, on the same machine and the same sources.
  They were made with an older script, next to FTLC and an older bubble-ftlc. In a check of five codebases
  with both scripts, FTLC took 0.1 to 3.8 ms longer with the old one, and bubble-ftlc 0.3 to 0.6 ms. This was not
  checked for GCC and Clang.
- **No caches**, no kept headers and no precompiled headers.
- **Same output:** FTLC and bubble-ftlc wrote identical programs for all nine codebases at `-O0`, `-O3` and `-Os`. This
  is about ordinary compiles. Kept headers can change the order of functions and data.

| Compiler | Version |
|---|---|
| GCC | 15.3.0, Homebrew |
| Clang | 23.1.8, Homebrew |
| FTLC | 0.4.26, the official Mac download |
| bubble-ftlc | pull request 4 before the last fixes to `ftlc run`, built on that machine with `src/tools/macos_clang.sh` |

| Code | What is compiled |
|---|---|
| nlohmann/json 3.11.3 | a 15-line C++ program that writes and reads JSON with the single-header library |
| SQLite 3.46.1 | `sqlite3.c` and `shell.c`, 289,000 lines of C |
| zstd 1.5.6 | the library's common, compress and decompress parts and an example, 27,000 lines of C |
| FTLC itself | bubble-ftlc's own source as one C++ file, as it was in commit `7a2c6b2` |
| Lua 5.4.7 | the interpreter, 24,000 lines of C |
| zlib 1.3.1 | the library and `minigzip`, 10,000 lines of C |
| cJSON 1.7.18 | the library and its test program, 3,400 lines of C |
| fmt 11.0.2 | `format.cc` and a small C++ program that formats with it |
| tinyxml2 10.0.0 | the library and its test program, 5,800 lines of C++ |

The edited programs are the JSON program above, the fmt program with fmt as headers only (`-DFMT_HEADER_ONLY`), and
`containers.cpp` and `hello.c` from `src/tools/train`.

## What this does not say

These are compile times only. They say nothing about how fast the compiled programs run, and `-O3` does not mean the
same work in each compiler. FTLC also has an advantage by design: its standard library is built into the compiler,
where GCC and Clang read headers from disk.

FTLC and bubble-ftlc can be compared exactly, because they write the same bytes.

## On a busy Mac

Full compiles on an Apple M3 laptop, 26 December 2026, with an earlier version of bubble-ftlc, while other programs kept
every core busy. Everything takes longer and the numbers are noisy, but the picture is the same: that version took about
12% less time than FTLC. Versions here were GCC 15.1.0 and Clang 23.1.5, and Clang built FTLC only once per option.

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

   With `edit=300` it times builds after an edit instead: it adds a function to one file of each project, waits 300
   milliseconds and builds again. It works in the directory of the codebases and puts the files back at the end.

Without `only=` it does all nine. Close other programs first: on a busy machine the difference between FTLC and
bubble-ftlc is hard to see. For quick checks while you change the compiler, see [Testing a change](testing.md).
