# Benchmarks

## Results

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

The fastest and slowest run of each, and the number of runs:

| Code | Option | GCC 15 | Clang 23 | FTLC 0.4.26 | **bubble-ftlc** |
|---|---|--:|--:|--:|--:|
| nlohmann/json | `-O0` | 4.5 s – 10.5 s (6) | 1.8 s – 3.3 s (6) | 115 ms – 226 ms (18) | 91 ms – 181 ms (18) |
| nlohmann/json | `-O3` | 6.2 s – 12.7 s (6) | 2.9 s – 9.2 s (6) | 144 ms – 364 ms (18) | 130 ms – 434 ms (18) |
| SQLite | `-O0` | 6.3 s – 11.1 s (6) | 1.4 s – 1.8 s (6) | 235 ms – 421 ms (18) | 207 ms – 381 ms (18) |
| SQLite | `-O3` | 52.6 s – 82.9 s (6) | 16.8 s – 20.4 s (6) | 617 ms – 1.1 s (18) | 577 ms – 819 ms (18) |
| zstd | `-O0` | 5.2 s – 7.5 s (6) | 1.7 s – 2.7 s (6) | 113 ms – 226 ms (18) | 96 ms – 157 ms (18) |
| zstd | `-O3` | 19.7 s – 27.9 s (6) | 4.4 s – 7.5 s (6) | 214 ms – 478 ms (18) | 186 ms – 338 ms (18) |
| FTLC itself | `-O0` | – | 101.0 s – 101.0 s (1) | 2.0 s – 5.1 s (18) | 1.9 s – 3.1 s (18) |
| FTLC itself | `-O3` | – | 380.2 s – 380.2 s (1) | 5.1 s – 7.6 s (18) | 4.2 s – 7.7 s (18) |

These are medians. Averaged over the eight rows, bubble-ftlc takes about 12% less time than FTLC. The 3% on SQLite at
`-O0` is within the noise.

GCC has no result for FTLC's own source because that source does not support GCC on macOS.

## How it was measured

- **Machine:** Apple M3 (4 fast and 4 efficient cores), 16 GB, macOS 26.6.2, plugged in, 26 December 2026. Other
  programs kept every core busy throughout. That makes all times longer than on an idle Mac and adds noise, so trust
  the large differences more than the small ones.
- **What is timed:** from starting the compiler to a finished program, linking included.
- **Order:** the compilers took turns in random order, so all of them met the same conditions. The exception is
  FTLC's own source: Clang built it once per option, and most runs of the other two came after that.
- **GCC and Clang** compiled each source file in its own process, up to eight at once, and then linked, as `make -j8`
  does. FTLC takes all files in one command.
- **No caches** and no precompiled headers.

| Compiler | Version |
|---|---|
| GCC | 15.1.0, Homebrew |
| Clang | 23.1.5, Homebrew |
| FTLC | 0.4.26, the official Mac download |
| bubble-ftlc | this repository, built with `src/tools/macos_clang.sh` |

| Code | What is compiled |
|---|---|
| nlohmann/json 3.11.3 | a 15-line C++ program that writes and reads JSON with the single-header library |
| SQLite 3.46.1 | `sqlite3.c` and `shell.c`, 289,000 lines of C |
| zstd 1.5.6 | the library's common, compress and decompress parts and an example, 27,000 lines of C |
| FTLC | bubble-ftlc's own source as one C++ file |

## What this does not say

These are compile times only. They say nothing about how fast the compiled programs run, and `-O3` does not mean the
same work in each compiler. FTLC also has an advantage by design: its standard library is built into the compiler,
where GCC and Clang read headers from disk.

FTLC and bubble-ftlc can be compared exactly, because they write the same bytes.

## bubble-ftlc against FTLC on more code

An earlier run, against the official FTLC 0.4.24 on the same busy Mac, with 37 runs each. Both compilers wrote
identical programs.

| Code | `-O0` | `-O3` |
|---|---|---|
| cJSON | 38% less time | 38% less |
| tinyxml2 | 26% | 24% |
| zlib | 25% | 15% |
| Lua | 21% | 12% (within the noise) |
| fmt | 20% | 17% |
| nlohmann/json | 16% | 20% |
| zstd | 16% | 19% |
| SQLite | 12% | 5% (within the noise) |

Over all of them that is about 21% less time, with a 95% range of 18% to 22%. Small programs gain the most.

## Try it yourself

```sh
export FTLC_NOCACHE=1
time ~/.ftlc/bin/ftlc.upstream -O0 main.cpp -o a
time ~/.ftlc/bin/ftlc -O0 main.cpp -o b
```

Run each several times and alternate between them. `ftlc --time` shows where the time goes.
