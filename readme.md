# bubble-ftlc

A C23 and C++23 compiler for Apple silicon Macs, made to compile fast. It is a fork of
[FTLC](https://github.com/rysana-os/ftlc) 0.4.26 that compiles in less time and writes **exactly the same programs,
byte for byte**: no optimization was given up for the speed. And when you change a file and compile it again, its
headers are [already read](docs/command-line.md#kept-headers): that takes half the time or less.

## Compile times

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

Time from source to finished program on an Apple M4 with nothing else running; less is better. Over all nine codebases
we measured, bubble-ftlc takes about **12% less time than FTLC**, and Clang takes 5 to 57 times as long as
bubble-ftlc. GCC cannot build FTLC on a Mac.

The [full results](benchmarks/m4.txt) have every run, and [Benchmarks](docs/benchmarks.md) says how they were made.

## What we changed

- **Headers kept between compiles.** After an edit, a program that uses nlohmann/json compiles in 15 ms where it took
  38 ms. This can change the order of functions in the program, and `--keep-headers=off` turns it off.
- **Programs started from memory.** `ftlc run` no longer waits for macOS to examine each new executable file: edit and
  run takes 30 ms for that program where it took 133 ms. `FTLC_RUN_MEMORY=0` turns it off.
- **Built with Clang and a profile.** The compiler spent much of its time waiting for its own code to load. A profile
  recorded on your Mac packs the code that runs together, in the order it runs.
- **Ready-made runtime code on arm64.** Upstream carries precompiled C library functions on x86-64 only. Now the Mac
  build does too, and the cache reuses functions that did not change.
- **Memory touched ahead of time.** Helper threads take the slow first access to new memory off the main thread.
- **Runtime code looked up on several threads** instead of one.
- **Faster signing and scanning.** Code signatures use the processor's SHA-256 instructions, and source text is
  scanned with NEON.

[What makes it faster](docs/speed.md) says what each one gained, and what we tried that did not help.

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
