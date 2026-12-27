# bubble-ftlc

A C23 and C++23 compiler for Apple silicon Macs, made to compile fast. It is a fork of
[FTLC](https://github.com/rysana-os/ftlc) 0.4.26 that compiles in less time and writes **exactly the same programs,
byte for byte**: no optimization was given up for the speed.

## Compile times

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

Time from source to finished program on an Apple M3; less is better. Averaged over the table, bubble-ftlc takes about
12% less time than FTLC. GCC cannot build FTLC on a Mac. The Mac was busy with other work, so read these as a
comparison, not as the best each compiler can do. [Benchmarks](docs/benchmarks.md) has
the method, the versions and the spread.

## What we changed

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
