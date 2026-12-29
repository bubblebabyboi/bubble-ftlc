# bubble-ftlc

A C23 and C++23 compiler for Apple silicon Macs, made for editing and running code again and again. It is a fork of
[FTLC](https://github.com/rysana-os/ftlc) 0.5.2 that compiles in less time, with the same optimizations.

## What is different from FTLC

- **It caches your headers, and that is on by default.** After a compile, a helper stays in memory with the headers already
  read. When you change the file, only your own code is compiled.
- **It starts when you save.** The helper compiles a file as soon as it is saved, so the result is often ready before
  you ask for it. That includes a new file next to the last one, and the messages when there is a mistake.
- **It keeps an idle Mac awake for a moment.** A Mac with nothing to do slows down so much that even a tiny program takes
  several times as long. For 60 seconds after a save or a compile the helper prevents that, so the next compile of json takes
  about 3 ms, not 11. It uses about 0.4 W, and `FTLC_STAY_AWAKE=0` turns it off.
- **Your program starts at once.** macOS examines each new program before its first start, which takes 0.1 to 0.25 seconds. The
  helper has that done when you save. Building json and starting it after an edit takes 4.3 ms, not 230; Python needs 15 ms
  for the same program. `FTLC_CHECK_AHEAD=0` turns it off.
- **It works for programs of several files.** When one file changed, the build starts from all the others, already read.
  They can be sources or `.o` files. In C++, the files that come after the changed one in the command are read again.
- **`ftlc run`, which compiles a program and starts it, starts it from memory.** So macOS does not hold up each new
  program to examine its file for malware.
- **Every compile is faster too**, with 28% less time on average than FTLC 0.5.2. The compiler is built with Clang and a profile of real
  programs, searches source text 16 bytes at a time, starts faster and uses more threads. It also carries finished machine
  code for its C library on Apple silicon (arm64). Upstream does that only for Intel and AMD processors.
- **It compiles C++ templates that FTLC gets wrong**, such as a base class that asks about the class derived from it.
  [Changes](docs/changes.md) lists the fixes.
- **The cache on disk, `--cache`, reuses unchanged functions** on Apple silicon as well. This one is off by default, as in
  FTLC: `export FTLC_CACHE=1` turns it on.

The compiled programs do the same as FTLC's and have the same optimizations. Most are the same byte for byte. Programs with
tables of function pointers, such as SQLite and Lua, are not: [those calls](docs/speed.md#calls-through-tables-of-pointers)
take a shorter way. In other large programs a few functions can differ. After a compile from the header cache, functions and data can be in another order;
`--keep-headers=off` turns it off. [What makes it faster](docs/speed.md) has the details of each one, and
[what we tried that did not help](docs/speed.md#what-did-not-help). A helper takes 10 to 150 MB of memory and ends after 10
minutes without work. [The header cache](docs/command-line.md#the-header-cache) says when there is one.

## Compile times

| Code | Option | GCC 15 | Clang 23 | FTLC 0.5.2 | **bubble-ftlc** | **bubble-ftlc, header cache** |
|---|---|--:|--:|--:|--:|--:|
| nlohmann/json | `-O0` | 1.31 s | 671 ms | 39.5 ms | **28.1 ms** | **3.0 ms** |
| nlohmann/json | `-O3` | 2.27 s | 1.01 s | 57.3 ms | **40.5 ms** | **2.9 ms** |
| Lua | `-O0` | 510 ms | 238 ms | 32.2 ms | **22.0 ms** | **3.5 ms** |
| Lua | `-O3` | 1.24 s | 447 ms | 74.7 ms | **54.0 ms** | **3.4 ms** |
| SQLite | `-O0` | 2.02 s | 477 ms | 83.7 ms | **53.8 ms** | **3.8 ms** |
| SQLite | `-O3` | 17.5 s | 5.07 s | 202 ms | **154 ms** | **4.7 ms** |
| FTLC itself | `-O0` | – | 19.7 s | 654 ms | **498 ms** | **530 ms** |
| FTLC itself | `-O3` | – | 79.4 s | 1.40 s | **1.17 s** | **1.21 s** |

Time from source to finished program on an Apple M4 with nothing else running; less is better.

**Header cache** is the time to compile again after an edit: the program was compiled before, one file got a small change,
and the build starts 0.3 seconds after that file was saved. The other columns are full compiles without any cache.

FTLC has no header cache, so an edit costs it a full compile, or more: after a pause of 0.3 seconds a Mac has slowed down,
and FTLC 0.4.26 alone took 87.1 ms for nlohmann/json at `-O0`. FTLC's own source is one file that includes all the others, so each
edit compiles all of it. GCC cannot build it on a Mac.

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
build/mac/fast/ftlc --version            # prints 0.5.2, the same as upstream's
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
