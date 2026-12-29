# bubble-ftlc

A C23 and C++23 compiler for Apple silicon Macs, made for editing and running code again and again. It is a fork of
[FTLC](https://github.com/rysana-os/ftlc) 0.5.3 that compiles in less time, with the same optimizations.

## What is different from FTLC

Every compile, 29% less time on average:

- **Faster parsing:** source text is read 16 bytes at a time on Apple chips, and C++ templates are checked with less repeated work.
- **Cheaper C headers:** a header that several files of a C program include costs less each time it is repeated.
- **C files at once:** the files of a C program are read at the same time, also when they reach a header by different paths.
- **Faster inlining:** a function is inlined as soon as the ones it calls are done, so threads no longer wait for each other.
- **Faster code generation:** the arm64 back end goes over each function fewer times and keeps its tables for the next one.
- **Direct calls:** functions in tables of pointers are called without a small extra function, so SQLite itself also runs with 1 to 3% fewer cycles.
- **Ready-made C library:** its machine code comes with the compiler on Apple silicon too, not only on Intel and AMD.
- **More work on threads:** touching new memory, looking up library code and finding undeclared names no longer hold up the main thread.
- **Tuned build:** ftlc is built with Clang and a profile of real programs, and it starts faster.

After an edit, 90% less time on average:

- **Header cache:** a helper keeps your headers in memory after a compile, so an edit only compiles your own code.
- **Compile on save:** the helper compiles a file when you save it, so the program or its error messages are often ready before you ask.
- **New files:** a new source file next to the last one is compiled as soon as it appears.
- **Several files:** when one file of a program changes, the others are already read.
- **Huge C files:** after an edit inside a function of a file such as `sqlite3.c`, only that function is compiled again, so a build without `-Wall` takes at least 64% less time even right after the save.
- **Fast first start:** macOS examines a new program when you save, not when you first start it, which saves 0.1 to 0.25 seconds.
- **`ftlc run` from memory:** it starts programs without a file on disk, so macOS has nothing to examine first.
- **No slow idle Mac:** the helper keeps the chip awake for 60 seconds after a save or a compile, for about 0.4 W.
- **Cache on disk:** `FTLC_CACHE=1` reuses unchanged functions on Apple silicon too; it is off by default, as in FTLC.

And **C++ template fixes:** it compiles [some templates](docs/changes.md) that FTLC gets wrong.

Examining programs on save means that Apple's servers are asked about every version you save, not only those you start.
`FTLC_CHECK_AHEAD=0` turns that off, `FTLC_STAY_AWAKE=0` lets the chip rest, and `--keep-headers=off` turns the helper off.

The compiled programs do the same as FTLC's and have the same optimizations. Most are the same byte for byte. Programs with
tables of function pointers, such as SQLite and Lua, are not: [those calls](docs/speed.md#calls-through-tables-of-pointers)
take a shorter way. In other large programs a few functions can differ. After a compile from the header cache, functions and data can be in
another order. [What makes it faster](docs/speed.md) has the details of each one, and
[what we tried that did not help](docs/speed.md#what-did-not-help). A helper takes 10 to 150 MB of memory, or
about 460 MB for SQLite, and ends after 10 minutes without work.
[The header cache](docs/command-line.md#the-header-cache) says when there is one.

## Compile times

| Code | Option | GCC 15 | Clang 23 | FTLC 0.5.3 | **bubble-ftlc** | **bubble-ftlc edit** |
|---|---|--:|--:|--:|--:|--:|
| nlohmann/json | `-O0` | 1.31 s | 671 ms | 39.4 ms | **27.9 ms** (29% less) | **2.6 ms** (94% less) |
| nlohmann/json | `-O3` | 2.27 s | 1.01 s | 57.3 ms | **40.3 ms** (30% less) | **2.5 ms** (96% less) |
| Lua | `-O0` | 510 ms | 238 ms | 31.8 ms | **21.7 ms** (32% less) | **2.8 ms** (92% less) |
| Lua | `-O3` | 1.24 s | 447 ms | 74.6 ms | **53.8 ms** (28% less) | **2.7 ms** (97% less) |
| SQLite | `-O0` | 2.02 s | 477 ms | 82.1 ms | **52.6 ms** (36% less) | **3.0 ms** (96% less) |
| SQLite | `-O3` | 17.5 s | 5.07 s | 201 ms | **152 ms** (24% less) | **2.9 ms** (99% less) |
| FTLC itself | `-O0` | – | 19.7 s | 655 ms | **493 ms** (25% less) | **502 ms** (24% less) |
| FTLC itself | `-O3` | – | 79.4 s | 1.42 s | **1.17 s** (17% less) | **1.21 s** (17% less) |

Time from source to finished program on an Apple M4 with nothing else running; less is better. In parentheses is how
much less time bubble-ftlc takes than FTLC 0.5.3 for the same work. Over all nine measured programs that is 29% on average
for full compiles and 90% after an edit.

**bubble-ftlc edit** is a build after a small change to one file, 0.3 seconds after it was saved, with the header cache. FTLC has no such
cache, so the same edit costs it a full compile. FTLC's own source is one file that includes all the others, so each edit
compiles all of it. GCC cannot build it on a Mac.

The [full results](benchmarks/m4.txt) have more programs and every run, and [Benchmarks](docs/benchmarks.md) says how
they were made.

## Build it

You need Homebrew's LLVM and an `ftlc` to start from:

```sh
brew install llvm
curl -fsSL https://ftlc.sh | bash        # upstream FTLC, to build with

git clone https://github.com/bubblebabyboi/bubble-ftlc
cd bubble-ftlc
src/tools/macos_clang.sh build/mac ~/.ftlc/bin/ftlc
build/mac/fast/ftlc --version            # prints 0.5.3, the same as upstream's
```

It takes several minutes. At the end it checks that the result writes the same bytes as an `ftlc` built without Clang.
[Getting started](docs/getting-started.md) shows how to install it. The command is still called `ftlc`. Do not run `ftlc
upgrade` afterwards: it would put upstream's compiler back.

## Use it

```sh
ftlc hello.c -o hello                    # optimized: -O3 is the default
ftlc -O0 -o app main.cpp util.cpp        # compiles fastest; the program is not optimized
ftlc run hello.c                         # compile and run
export FTLC_CACHE=1                      # also turn the cache on disk on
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
