# Benchmarks

## Full compiles

Median times on an Apple M4 with nothing else running, 27 December 2026. [`benchmarks/m4.txt`](../benchmarks/m4.txt)
has every single run.

| Code | Option | GCC 15 | Clang 23 | FTLC 0.4.26 | **bubble-ftlc** | Less time than FTLC |
|---|---|--:|--:|--:|--:|--:|
| nlohmann/json | `-O0` | 1.31 s | 671 ms | 41.9 ms | **31.2 ms** | 26% |
| nlohmann/json | `-O3` | 2.27 s | 1.01 s | 59.9 ms | **44.8 ms** | 25% |
| SQLite | `-O0` | 2.02 s | 477 ms | 90.0 ms | **68.1 ms** | 24% |
| SQLite | `-O3` | 17.5 s | 5.07 s | 209 ms | **173 ms** | 17% |
| zstd | `-O0` | 1.53 s | 598 ms | 43.0 ms | **33.5 ms** | 22% |
| zstd | `-O3` | 5.76 s | 1.35 s | 80.9 ms | **66.4 ms** | 18% |
| FTLC itself | `-O0` | – | 19.7 s | 768 ms | **608 ms** | 21% |
| FTLC itself | `-O3` | – | 79.4 s | 1.54 s | **1.28 s** | 17% |
| Lua | `-O0` | 510 ms | 238 ms | 36.7 ms | **28.4 ms** | 23% |
| Lua | `-O3` | 1.24 s | 447 ms | 79.9 ms | **63.8 ms** | 20% |
| zlib | `-O0` | 262 ms | 143 ms | 14.6 ms | **10.7 ms** | 27% |
| zlib | `-O3` | 528 ms | 243 ms | 22.5 ms | **17.8 ms** | 21% |
| cJSON | `-O0` | 130 ms | 84.5 ms | 8.2 ms | **6.1 ms** | 26% |
| cJSON | `-O3` | 384 ms | 151 ms | 14.4 ms | **11.1 ms** | 23% |
| fmt | `-O0` | 733 ms | – | 35.7 ms | **26.3 ms** | 26% |
| fmt | `-O3` | 2.07 s | – | 52.1 ms | **39.6 ms** | 24% |
| tinyxml2 | `-O0` | 225 ms | 104 ms | 16.1 ms | **12.1 ms** | 25% |
| tinyxml2 | `-O3` | 1.08 s | 258 ms | 27.7 ms | **18.9 ms** | 32% |

Over all rows bubble-ftlc takes 23.3% less time than FTLC (95% range 23.2% to 23.4%). The range is for the noise between
runs, not for the choice of code. Clang takes about 16 times as long as bubble-ftlc, and GCC about 36 times.

Two results are missing. FTLC's source does not support GCC on macOS, and Clang 23 does not accept fmt 11.0.2.

## After an edit

The same nine codebases with default settings, so bubble-ftlc uses its [header cache](command-line.md#the-header-cache). The program was
compiled before, one of its files gets another function at the end, and it is compiled again: at once, or 0.3 seconds after
the file was saved. In that time bubble-ftlc has already begun. Median of 12 edits (8 for "at once").

| Code | Option | At once: FTLC 0.4.26 | **bubble-ftlc** | 0.3 s later: FTLC 0.4.26 | **bubble-ftlc** | Times faster |
|---|---|--:|--:|--:|--:|--:|
| nlohmann/json | `-O0` | 86.8 ms | **39.0 ms** | 85.6 ms | **12.4 ms** | 6.9 |
| nlohmann/json | `-O3` | 107 ms | **60.0 ms** | 104 ms | **12.5 ms** | 8.4 |
| SQLite | `-O0` | 138 ms | **76.5 ms** | 130 ms | **28.3 ms** | 4.6 |
| SQLite | `-O3` | 329 ms | **185 ms** | 217 ms | **14.9 ms** | 14.6 |
| zstd | `-O0` | 87.9 ms | **76.5 ms** | 85.9 ms | **75.3 ms** | 1.1 |
| zstd | `-O3` | 124 ms | **110 ms** | 124 ms | **109 ms** | 1.1 |
| Lua | `-O0` | 78.7 ms | **32.3 ms** | 79.8 ms | **15.6 ms** | 5.1 |
| Lua | `-O3` | 137 ms | **83.6 ms** | 124 ms | **15.6 ms** | 7.9 |
| zlib | `-O0` | 45.5 ms | **18.2 ms** | 46.1 ms | **14.6 ms** | 3.2 |
| zlib | `-O3` | 60.5 ms | **34.8 ms** | 58.1 ms | **14.6 ms** | 4.0 |
| cJSON | `-O0` | 30.8 ms | **17.2 ms** | 30.9 ms | **14.2 ms** | 2.2 |
| cJSON | `-O3` | 42.8 ms | **28.8 ms** | 41.0 ms | **14.0 ms** | 2.9 |
| fmt | `-O0` | 78.5 ms | **65.7 ms** | 76.5 ms | **64.6 ms** | 1.2 |
| fmt | `-O3` | 93.5 ms | **80.6 ms** | 93.9 ms | **79.5 ms** | 1.2 |
| tinyxml2 | `-O0` | 48.8 ms | **38.2 ms** | 47.6 ms | **37.9 ms** | 1.3 |
| tinyxml2 | `-O3` | 61.9 ms | **49.9 ms** | 61.9 ms | **48.1 ms** | 1.3 |
| FTLC itself | `-O0` | 808 ms | **647 ms** | 805 ms | **646 ms** | 1.2 |
| FTLC itself | `-O3` | 1.58 s | **1.32 s** | 1.58 s | **1.32 s** | 1.2 |

- **Compare these times with each other**, not with the full compiles above. Before each of these builds the Mac had nothing
  to do for a moment, and then it slows down. So both compilers take longer here.
- **fmt and tinyxml2** gain only what a full compile gains. They are C++ programs of two files, and the edited one is not
  the last in the command: bubble-ftlc does not use the header cache for those.
- **zstd** is compiled in the ordinary way too, and **FTLC itself** is one file that includes all the others, so all of it is
  compiled each time.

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
- **Same output:** FTLC and bubble-ftlc wrote identical programs for all nine codebases at `-O0`, `-O3` and `-Os`. This
  is about ordinary compiles. The header cache can change the order of functions and data.

| Compiler | Version |
|---|---|
| GCC | 15.3.0, Homebrew |
| Clang | 23.1.8, Homebrew |
| FTLC | 0.4.26, the official Mac download |
| bubble-ftlc | pull request 6, built on that machine with `src/tools/macos_clang.sh`, for an M3 (`-mcpu=apple-m3`) |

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
