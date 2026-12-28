# Benchmarks

## Full compiles

Median times on an Apple M4 with nothing else running, 28 December 2026. [`benchmarks/m4.txt`](../benchmarks/m4.txt)
has every single run.

| Code | Option | GCC 15 | Clang 23 | FTLC 0.5.2 | **bubble-ftlc** | Less time than FTLC |
|---|---|--:|--:|--:|--:|--:|
| nlohmann/json | `-O0` | 1.31 s | 671 ms | 39.5 ms | **28.1 ms** | 29% |
| nlohmann/json | `-O3` | 2.27 s | 1.01 s | 57.3 ms | **40.5 ms** | 29% |
| SQLite | `-O0` | 2.02 s | 477 ms | 83.7 ms | **53.8 ms** | 36% |
| SQLite | `-O3` | 17.5 s | 5.07 s | 202 ms | **154 ms** | 24% |
| zstd | `-O0` | 1.53 s | 598 ms | 43.0 ms | **30.5 ms** | 29% |
| zstd | `-O3` | 5.76 s | 1.35 s | 80.9 ms | **62.2 ms** | 23% |
| FTLC itself | `-O0` | – | 19.7 s | 654 ms | **498 ms** | 24% |
| FTLC itself | `-O3` | – | 79.4 s | 1.40 s | **1.17 s** | 16% |
| Lua | `-O0` | 510 ms | 238 ms | 32.2 ms | **22.0 ms** | 32% |
| Lua | `-O3` | 1.24 s | 447 ms | 74.7 ms | **54.0 ms** | 28% |
| zlib | `-O0` | 262 ms | 143 ms | 14.1 ms | **10.1 ms** | 28% |
| zlib | `-O3` | 528 ms | 243 ms | 22.1 ms | **16.9 ms** | 24% |
| cJSON | `-O0` | 130 ms | 84.5 ms | 8.0 ms | **5.7 ms** | 29% |
| cJSON | `-O3` | 384 ms | 151 ms | 14.2 ms | **10.3 ms** | 27% |
| fmt | `-O0` | 733 ms | – | 34.4 ms | **24.0 ms** | 30% |
| fmt | `-O3` | 2.07 s | – | 50.2 ms | **36.9 ms** | 26% |
| tinyxml2 | `-O0` | 225 ms | 104 ms | 15.6 ms | **11.0 ms** | 29% |
| tinyxml2 | `-O3` | 1.08 s | 258 ms | 27.4 ms | **17.1 ms** | 38% |

Over all rows bubble-ftlc takes 28.1% less time than FTLC (95% range 28.1% to 28.2%). The range is for the noise between
runs, not for the choice of code. Clang takes about 18 times as long as bubble-ftlc, and GCC about 40 times.

Two results are missing. FTLC's source does not support GCC on macOS, and Clang 23 does not accept fmt 11.0.2.

## After an edit

The same nine codebases with default settings, so bubble-ftlc uses its [header cache](command-line.md#the-header-cache). The program was
compiled before, one of its files gets another function at the end, and it is compiled again: at once, or 0.3 seconds after
the file was saved. In that time bubble-ftlc has already begun. Median of 12 edits (8 for "at once").

| Code | Option | At once: FTLC 0.5.2 | **bubble-ftlc** | 0.3 s later: FTLC 0.5.2 | **bubble-ftlc** | Times faster |
|---|---|--:|--:|--:|--:|--:|
| nlohmann/json | `-O0` | 43.3 ms | **11.9 ms** | 40.2 ms | **3.0 ms** | 13.4 |
| nlohmann/json | `-O3` | 61.9 ms | **18.7 ms** | 58.2 ms | **2.9 ms** | 20.1 |
| SQLite | `-O0` | 92.3 ms | **33.0 ms** | 83.8 ms | **3.8 ms** | 22.1 |
| SQLite | `-O3` | 221 ms | **65.9 ms** | 203 ms | **4.7 ms** | 43.3 |
| zstd | `-O0` | 47.6 ms | **12.8 ms** | 44.1 ms | **4.2 ms** | 10.5 |
| zstd | `-O3` | 86.2 ms | **19.5 ms** | 82.4 ms | **4.3 ms** | 19.2 |
| Lua | `-O0` | 35.9 ms | **9.9 ms** | 33.3 ms | **3.5 ms** | 9.5 |
| Lua | `-O3` | 83.5 ms | **28.3 ms** | 76.0 ms | **3.4 ms** | 22.4 |
| zlib | `-O0` | 16.8 ms | **5.4 ms** | 14.9 ms | **3.1 ms** | 4.8 |
| zlib | `-O3` | 25.2 ms | **7.9 ms** | 23.0 ms | **3.2 ms** | 7.2 |
| cJSON | `-O0` | 9.5 ms | **4.9 ms** | 8.8 ms | **2.8 ms** | 3.1 |
| cJSON | `-O3` | 16.6 ms | **7.3 ms** | 15.4 ms | **2.8 ms** | 5.5 |
| fmt | `-O0` | 37.6 ms | **19.3 ms** | 34.9 ms | **3.0 ms** | 11.6 |
| fmt | `-O3` | 55.5 ms | **25.8 ms** | 51.2 ms | **2.9 ms** | 17.7 |
| tinyxml2 | `-O0` | 17.4 ms | **10.3 ms** | 16.3 ms | **3.0 ms** | 5.4 |
| tinyxml2 | `-O3` | 30.4 ms | **13.9 ms** | 28.4 ms | **2.9 ms** | 9.8 |
| FTLC itself | `-O0` | 649 ms | **497 ms** | 683 ms | **530 ms** | 1.3 |
| FTLC itself | `-O3` | 1.44 s | **1.21 s** | 1.44 s | **1.21 s** | 1.2 |

- **FTLC gains from bubble-ftlc here.** A Mac that has nothing to do for a moment slows down, and bubble-ftlc's helper
  [prevents that](speed.md#an-idle-mac-kept-awake) for everything that runs on the Mac, FTLC included. Before the helper did
  that, FTLC 0.4.26 took 87.1 ms for nlohmann/json at `-O0` and 230 ms for SQLite at `-O3`, 0.3 seconds after the file was saved
  (pull request 12, 27 December, same machine).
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
- **Two sessions.** The runs of GCC and Clang are from the day before, on the same machine and the same sources.
  They were made with an older script, next to FTLC and an older bubble-ftlc. In a check of five codebases
  with both scripts, FTLC took 0.1 to 3.8 ms longer with the old one, and bubble-ftlc 0.3 to 0.6 ms. This was not
  checked for GCC and Clang.
- **No caches**, so no header cache either, and no precompiled headers.
- **Same output:** FTLC and bubble-ftlc write identical programs for nlohmann/json, fmt, tinyxml2, zlib and cJSON with all
  seven sets of options that we compared. SQLite, Lua, zstd and FTLC itself have other bytes, because of
  [calls through tables of function pointers](speed.md#calls-through-tables-of-pointers) and [fewer phis](speed.md#fewer-phis).
  The header cache can change the order of functions and data.

| Compiler | Version |
|---|---|
| GCC | 15.3.0, Homebrew |
| Clang | 23.1.8, Homebrew |
| FTLC | 0.5.2, the official Mac download |
| bubble-ftlc | pull request 23, built on that machine with `src/tools/macos_clang.sh`, for an M3 (`-mcpu=apple-m3`) |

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

FTLC and bubble-ftlc can be compared closely, because their programs have the same optimizations. For five of the nine
codebases they are the same byte for byte.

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
