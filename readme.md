# bubble-ftlc

A C23 and C++23 compiler for Apple silicon Macs, made to compile fast. It is a fork of
[FTLC](https://github.com/rysana-os/ftlc) 0.4.26 that compiles in less time and writes **exactly the same programs,
byte for byte**: no optimization was given up for the speed.

Two things work differently from FTLC. Both are on by default, and both can be turned off:

- **Kept headers can change the order of functions and data.** When you change a file and compile it again, bubble-ftlc
  starts from headers it has [already read](docs/command-line.md#kept-headers). The program gets the same optimizations
  and does the same, but its bytes can differ from what FTLC writes. `--keep-headers=off` turns this off.
- **`ftlc run` starts programs from memory.** So macOS does not examine their file for malware, as it does with other
  new programs. `FTLC_RUN_MEMORY=0` turns this off. A program that you compile with `-o` and start yourself is examined
  as usual.

## Compile times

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

Time from source to finished program on an Apple M4 with nothing else running; less is better. These are full compiles,
without a cache or kept headers. Over all nine codebases we measured, bubble-ftlc takes about **13% less time than
FTLC**, and Clang takes 6 to 58 times as long as bubble-ftlc. GCC cannot build FTLC on a Mac. GCC and Clang ran earlier
the same day.

### After an edit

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

Time to build again after a small edit, on the same Mac, with the default settings: on the left only the compile, on the
right `ftlc run`, which also runs the program. hello.c has so little to read that its compile gains little or nothing.

Here one edit followed almost right after the other. With 0.6 s of rest before each build, which is closer to a person
who edits, everything takes longer, and the JSON program gains less: at `-O0` it compiles in 44 ms where FTLC takes
84 ms (1.9 times faster), and `ftlc run` takes 52 ms where FTLC takes 245 ms (4.7 times faster).

The [full results](benchmarks/m4.txt) have every run, and [Benchmarks](docs/benchmarks.md) says how they were made.

## What we added

**After an edit**

- **Headers kept between compiles.** A helper process stays behind that has read the file's headers, so the next compile
  only reads your own code. The JSON program above compiles again in 15 ms at `-O0` where FTLC takes 43 ms.
- **Unchanged functions reused with `--cache`.** Upstream does this on x86-64 only. With kept headers, it takes the JSON
  program at `-O3` from 29.6 to 24.5 ms after an edit.

**`ftlc run`**

- **Programs started from memory.** macOS examines each new program file when it first starts, which takes 100 ms or
  more. Without that wait, edit and run of the JSON program at `-O0` went from 133 to 30 ms. That is a comparison with
  kept headers on both sides, made when this was added; the table above has it next to FTLC.

**Every compile**

These were measured one by one when they were added, so the numbers do not add up to the 13%.

- **Built with Clang and a profile.** The compiler spent much of its time waiting for its own code to load. A profile
  recorded on your Mac packs the code that runs together, in the order it runs. Small programs take about 10% less time.
- **A profile of real programs.** It is also recorded on six real programs. That made ftlc 1 to 2% faster on real
  code it had not seen.
- **Memory touched ahead of time.** Helper threads take the slow first access to new memory off the main thread: about
  3% less time, for about 4% more processor time.
- **Source files read in place** and not copied first. SQLite takes 4% less time at `-O0`.
- **Constant arguments found on several threads.** Large programs take about 1% less time at `-O3`.
- **Ready-made runtime code on arm64.** The compiler carries machine code for its C library, so it need not optimize it
  again for each program. Upstream does this on x86-64 only. Not measured on its own.
- **That code looked up on several threads**: 0.4 to 0.9 ms where it took 1.2 to 2.2 ms, on an M3. In whole compiles
  the gain was too small to measure.
- **Faster signing and scanning.** Code signatures use the processor's SHA-256 instructions, and source text is scanned
  with NEON. Not measured on their own.

**Building and testing**

- **One script builds it for your Mac**, records the profile, and checks that the result writes the same bytes as an
  `ftlc` built the ordinary way.
- **A quick build for work on the compiler**: about 10 seconds, without LLVM.
- **Quick tests on six real programs**: same bytes, working programs, compile time, kept headers and `ftlc run`. They
  are [set up for every pull request](docs/testing.md), but GitHub has had no free Mac for them so far, so we run them on
  a rented M4.
- **A benchmark program** that compares compilers on nine codebases, and results that list every single run.
- **New docs**, with pages on [how it works inside](docs/internals.md) and on what we tried that did not help.

[What makes it faster](docs/speed.md) has the details of each one.

## Build it

You need Homebrew's LLVM and an `ftlc` to start from:

```sh
brew install llvm
curl -fsSL https://ftlc.sh | bash        # upstream FTLC, to build with

git clone https://github.com/bubblebabyboi/bubble-ftlc
cd bubble-ftlc
src/tools/macos_clang.sh build/mac ~/.ftlc/bin/ftlc
build/mac/fast/ftlc --version
```

It takes several minutes and checks its own output at the end. [Getting started](docs/getting-started.md) shows how to
install it. The command is still called `ftlc`. Do not run `ftlc upgrade` afterwards: it would put upstream's compiler
back.

## Use it

```sh
ftlc hello.c -o hello                    # optimized: -O3 is the default
ftlc -O0 -o app main.cpp util.cpp        # the fastest build
ftlc run hello.c                         # compile and run
export FTLC_CACHE=1                      # reuse unchanged compiles
```

Options are spelled as in GCC. The biggest difference: ftlc does not link prebuilt libraries, so give it a library's
sources. See [Compatibility](docs/compatibility.md) before porting a project.

## Docs

[Getting started](docs/getting-started.md) ·
[Command line](docs/command-line.md) ·
[Compatibility](docs/compatibility.md) ·
[Errors and fixes](docs/diagnostics.md) ·
[Speed](docs/speed.md) ·
[Benchmarks](docs/benchmarks.md) ·
[Building](docs/build.md) ·
[Internals](docs/internals.md) ·
[all pages](docs/README.md)

## Status

Built and tested on macOS on Apple silicon only. Upstream calls that target experimental. For Linux, Windows and
WebAssembly, use [upstream FTLC](https://github.com/rysana-os/ftlc).

## License

MIT with a runtime exception, as upstream: programs you compile are yours. A few math routines are from LLVM and Arm,
under Apache 2.0 with LLVM exceptions. See [LICENSE](LICENSE).

FTLC is made by Rysana, Inc., and FTLC and its logo are its trademarks. bubble-ftlc is an independent fork, not made or
endorsed by Rysana.
