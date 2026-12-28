# Benchmarks

## Full compiles

Median times on an Apple M4 with nothing else running, 27 December 2026. [`benchmarks/m4.txt`](../benchmarks/m4.txt)
has every single run.

| Code | Option | GCC 15 | Clang 23 | FTLC 0.4.26 | **bubble-ftlc** | Less time than FTLC |
|---|---|--:|--:|--:|--:|--:|
| nlohmann/json | `-O0` | 1.31 s | 671 ms | 42.1 ms | **31.1 ms** | 26% |
| nlohmann/json | `-O3` | 2.27 s | 1.01 s | 60.0 ms | **42.4 ms** | 29% |
| SQLite | `-O0` | 2.02 s | 477 ms | 90.1 ms | **68.3 ms** | 24% |
| SQLite | `-O3` | 17.5 s | 5.07 s | 209 ms | **168 ms** | 20% |
| zstd | `-O0` | 1.53 s | 598 ms | 43.2 ms | **31.3 ms** | 28% |
| zstd | `-O3` | 5.76 s | 1.35 s | 81.0 ms | **62.3 ms** | 23% |
| FTLC itself | `-O0` | – | 19.7 s | 768 ms | **606 ms** | 21% |
| FTLC itself | `-O3` | – | 79.4 s | 1.54 s | **1.27 s** | 18% |
| Lua | `-O0` | 510 ms | 238 ms | 36.7 ms | **28.4 ms** | 23% |
| Lua | `-O3` | 1.24 s | 447 ms | 79.8 ms | **62.6 ms** | 22% |
| zlib | `-O0` | 262 ms | 143 ms | 14.6 ms | **10.6 ms** | 27% |
| zlib | `-O3` | 528 ms | 243 ms | 22.5 ms | **16.9 ms** | 25% |
| cJSON | `-O0` | 130 ms | 84.5 ms | 8.3 ms | **6.1 ms** | 27% |
| cJSON | `-O3` | 384 ms | 151 ms | 14.4 ms | **10.2 ms** | 29% |
| fmt | `-O0` | 733 ms | – | 35.8 ms | **26.3 ms** | 27% |
| fmt | `-O3` | 2.07 s | – | 52.0 ms | **37.1 ms** | 29% |
| tinyxml2 | `-O0` | 225 ms | 104 ms | 16.1 ms | **12.1 ms** | 25% |
| tinyxml2 | `-O3` | 1.08 s | 258 ms | 27.8 ms | **17.4 ms** | 37% |

Over all rows bubble-ftlc takes 25.6% less time than FTLC (95% range 25.5% to 25.7%). The range is for the noise between
runs, not for the choice of code. Clang takes about 16 times as long as bubble-ftlc, and GCC about 37 times.

Two results are missing. FTLC's source does not support GCC on macOS, and Clang 23 does not accept fmt 11.0.2.

## After an edit

The same nine codebases with default settings, so bubble-ftlc uses its [header cache](command-line.md#the-header-cache). The program was
compiled before, one of its files gets another function at the end, and it is compiled again: at once, or 0.3 seconds after
the file was saved. In that time bubble-ftlc has already begun. Median of 12 edits (8 for "at once").

| Code | Option | At once: FTLC 0.4.26 | **bubble-ftlc** | 0.3 s later: FTLC 0.4.26 | **bubble-ftlc** | Times faster |
|---|---|--:|--:|--:|--:|--:|
| nlohmann/json | `-O0` | 86.4 ms | **39.8 ms** | 87.1 ms | **12.5 ms** | 7.0 |
| nlohmann/json | `-O3` | 104 ms | **48.4 ms** | 105 ms | **12.2 ms** | 8.6 |
| SQLite | `-O0` | 138 ms | **76.7 ms** | 131 ms | **28.3 ms** | 4.6 |
| SQLite | `-O3` | 270 ms | **132 ms** | 230 ms | **21.2 ms** | 10.8 |
| zstd | `-O0` | 88.4 ms | **37.6 ms** | 89.2 ms | **25.0 ms** | 3.6 |
| zstd | `-O3` | 127 ms | **45.9 ms** | 126 ms | **24.6 ms** | 5.1 |
| Lua | `-O0` | 78.5 ms | **32.7 ms** | 80.1 ms | **15.7 ms** | 5.1 |
| Lua | `-O3` | 126 ms | **66.2 ms** | 122 ms | **15.8 ms** | 7.7 |
| zlib | `-O0` | 45.7 ms | **17.4 ms** | 45.5 ms | **14.6 ms** | 3.1 |
| zlib | `-O3` | 58.5 ms | **22.3 ms** | 57.6 ms | **14.6 ms** | 3.9 |
| cJSON | `-O0` | 31.1 ms | **17.5 ms** | 31.1 ms | **14.5 ms** | 2.1 |
| cJSON | `-O3` | 41.4 ms | **25.0 ms** | 41.5 ms | **14.4 ms** | 2.9 |
| fmt | `-O0` | 78.0 ms | **56.1 ms** | 78.7 ms | **12.3 ms** | 6.4 |
| fmt | `-O3` | 96.0 ms | **64.6 ms** | 95.7 ms | **12.5 ms** | 7.7 |
| tinyxml2 | `-O0` | 48.0 ms | **33.7 ms** | 49.6 ms | **13.9 ms** | 3.6 |
| tinyxml2 | `-O3` | 63.7 ms | **39.8 ms** | 63.5 ms | **13.9 ms** | 4.6 |
| FTLC itself | `-O0` | 810 ms | **647 ms** | 807 ms | **646 ms** | 1.2 |
| FTLC itself | `-O3` | 1.58 s | **1.31 s** | 1.58 s | **1.31 s** | 1.2 |

- **Compare these times with each other**, not with the full compiles above. Before each of these builds the Mac had nothing
  to do for a moment, and then it slows down. So both compilers take longer here.
- **The length of the pause matters.** SQLite at `-O3` is ready about 0.15 seconds after the file was saved. A build that
  starts then takes 10.4 ms, one after 0.3 seconds 21 ms and one after 0.4 seconds 31 ms, because the Mac slows down more
  the longer it waits (median of 6 edits each).
- **FTLC itself** is one file that includes all the others, so all of it is compiled each time.

With `ftlc run` the program is also started, and bubble-ftlc [starts it from memory](command-line.md#ftlc-run). These times
are from an earlier version, pull request 4, with a pause of 30 ms between the edits:

| Program | Option | `ftlc run`: FTLC 0.4.26 | **bubble-ftlc** | Times faster |
|---|---|--:|--:|--:|
| nlohmann/json | `-O0` | 185 ms | **26.3 ms** | 7.1 |
| nlohmann/json | `-O3` | 215 ms | **34.6 ms** | 6.2 |
| {fmt}, header-only | `-O0` | 171 ms | **23.9 ms** | 7.1 |
| {fmt}, header-only | `-O3` | 193 ms | **31.6 ms** | 6.1 |
| standard containers | `-O0` | 140 ms | **27.5 ms** | 5.1 |
| standard containers | `-O3` | 144 ms | **27.6 ms** | 5.2 |
| hello.c | `-O0` | 120 ms | **19.6 ms** | 6.1 |
| hello.c | `-O3` | 122 ms | **19.8 ms** | 6.1 |

The script for the `ftlc run` table is not in this repository. The one for the other tables is: see [below](#run-it-yourself).

## How the full compiles were measured

- **Machine:** a Mac mini rented from AWS (`mac-m4.metal`): Apple M4, 4 fast and 6 efficient cores, 24 GB, macOS
  26.7.4.
- **What is timed:** from starting the compiler to a finished program, linking included.
- **Runs:** 36 of FTLC and bubble-ftlc for each row, and 10 of GCC and Clang; for FTLC's own source 5 of Clang. The
  compilers took turns in random order.
- **GCC and Clang** compiled each source file in its own process, up to ten at once, and then linked, as `make -j`
  does. FTLC takes all files in one command.
- **Two sessions.** The runs of GCC and Clang are from earlier the same day, on the same machine and the same sources.
  They were made with an older script, next to FTLC and an older bubble-ftlc. In a check of five codebases
  with both scripts, FTLC took 0.1 to 3.8 ms longer with the old one, and bubble-ftlc 0.3 to 0.6 ms. This was not
  checked for GCC and Clang.
- **No caches**, so no header cache either, and no precompiled headers.
- **Same output:** in the version measured here, FTLC and bubble-ftlc wrote identical programs for all nine codebases at
  `-O0`, `-O3` and `-Os`. Newer versions write other bytes for programs with tables of function pointers, such as SQLite, Lua
  and zstd, and for a few functions of other large programs. The header cache can change the order of functions and data.

| Compiler | Version |
|---|---|
| GCC | 15.3.0, Homebrew |
| Clang | 23.1.8, Homebrew |
| FTLC | 0.4.26, the official Mac download |
| bubble-ftlc | pull request 12, built on that machine with `src/tools/macos_clang.sh`, for an M3 (`-mcpu=apple-m3`) |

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

FTLC and bubble-ftlc can be compared exactly, because the versions measured here write the same bytes.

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
