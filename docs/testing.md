# Testing a change

The quick tests compile six small real programs and two of our own. A full round of build, check and timing takes under a minute on a Mac,
so you can run it after every edit. You need nothing but an `ftlc`: the test program is C++, and the code it compiles is
in the repository.

| Program | What it is | Version | License |
|---|---|---|---|
| `cjson` | cJSON and its test program, C | 1.7.18 | MIT |
| `zlib` | zlib and `minigzip`, C | 1.3.1 | zlib |
| `lua` | the Lua interpreter, C | 5.4.7 | MIT |
| `tinyxml2` | a small program that uses TinyXML-2, C++ | 10.0.0 | zlib |
| `json` | a small program that uses nlohmann/json, C++ templates | 3.11.3 | MIT |
| `fmt` | a small program that uses {fmt}, C++ templates | 11.0.2 | MIT |
| `inline` | `always_inline` functions in cycles of calls, C++ | ours | MIT |
| `templates` | what templates ask about classes, and when, C++ | ours | MIT |

They are in [`tests/programs`](../tests/programs), unchanged and with their licenses. The small programs that use the
libraries (`app.cpp`) and the Lua script are ours.

## The loop

Build the compiler before your change once, then the one with it after every edit:

```sh
FTLC_ONLY=1 src/tools/macos_clang.sh build/before      # on master
FTLC_ONLY=1 src/tools/macos_clang.sh build/after       # with your change

before=build/before/stage2/ftlc after=build/after/stage2/ftlc
ftlc run -O2 tests/small.cpp same $before $after
ftlc run -O2 tests/small.cpp speed $before $after
```

`same` compiles the programs at `-O0`, `-O1`, `-O2`, `-O3` and `-Os`, and the programs in `src/tools/train` at `-O0` and
`-O3`. It fails when

- a program does not compile,
- one of the eight does not do its job when it runs (what they should print was made with Apple's Clang, not with ftlc;
  for `templates` with LLVM's Clang 23, since Apple's 21 can still give a concept the rights of the class that asks),
- a byte differs from what the first compiler wrote,
- or the stored runtime code is not what the compiler would generate.

`speed` runs both compilers in turns and prints a table. It fails when the second one is clearly slower: when the whole
95% range is above 1.03. A number at the end sets how many rounds it does (15). Compare compilers that were built the
same way.

```sh
ftlc run -O2 tests/small.cpp edits $after
```

`edits` tests the [header cache](command-line.md#the-header-cache). It changes programs in ten ways and compiles each version
with a helper and without: messages and status must be the same, and the programs must print the same. For half of the
changes the helper has time to begin when the file is saved. Only an ftlc built by Clang does that.

```sh
ftlc run -O2 tests/small.cpp meanings $after
```

`meanings` does the same with small programs in which the file changes what its headers do: it adds an overload that a
template in a header then uses, a specialization, an `operator new`, a `using namespace` and so on, and takes it away again.
Such a mistake gives no message, only a program that does something else, so each new rule in the parser needs a program
here. `SHOW=1` prints which builds a helper made.

`links` and `sources` do the same for programs of several files, given as `.o` files or as sources in one command. Next to
the real programs they use small ones where the order of the files matters. A helper has to leave most of those to an
ordinary build, and the test fails when it does not.

```sh
ftlc run -O2 tests/small.cpp links $after
ftlc run -O2 tests/small.cpp sources $after
```

`runs` tests [`ftlc run`](command-line.md#ftlc-run). On a Mac it starts programs from memory; this runs each one that way
and from its file, and compares output, messages and status. Some of the programs crash, abort or throw on purpose. Then
it runs one program eight times at once, just after a change.

Only an ftlc built by Clang starts programs from memory, so this test needs one. A build without the profile will do:

```sh
FTLC_ONLY=clang src/tools/macos_clang.sh build/clang
ftlc run -O2 tests/small.cpp runs build/clang/plain/ftlc
```

`awake` tests that a helper that [keeps the Mac awake](command-line.md#the-header-cache) stops when its time is over, and never
starts with `FTLC_STAY_AWAKE=0`. It takes 9 seconds and needs the same build.

```sh
ftlc run -O2 tests/small.cpp awake build/clang/plain/ftlc
```

`ahead` tests that a program which macOS [examines before you start it](command-line.md#the-header-cache) has not run by
then, and that the command puts that very file in its place. It also adds a new file, an edit with a mistake, and one that is undone. It needs the
same build.

```sh
ftlc run -O2 tests/small.cpp ahead build/clang/plain/ftlc
```

`reuse` tests what `--cache` and the header cache do with functions that did not change. It compiles small programs in
several versions, each after each other one, and compares the bytes with those of a compile without a cache. The programs
have tables, constants and calls that only show up while a function is optimized.

```sh
ftlc run -O2 tests/small.cpp reuse $after
```

`c` tests the code itself: about 160 C programs in `tests/c`, most of them one operation with one type, and the three real C
programs, at `-O0`, `-O2` and `-Os`. (`-O1` and `-O3` give the same bytes as `-O2`.) What they should print is in `tests/c/expected.txt`; ftlc on arm64 and Apple's Clang agree on it.
When a program prints something else, the test shows the first result in it that is wrong. After a change to the
programs, `WRITE=1` writes the file again; do that with a compiler you trust, and compare with Clang by giving its path instead.

```sh
ftlc run -O2 tests/small.cpp c $after
```

`cxx` does the same for C++: the programs in `tests/cxx`, one for each part of the language or the library, and the five real
C++ programs. Clang and its library print exactly what is in `tests/cxx/expected.txt` (GCC for `float128`).

```sh
ftlc run -O2 tests/small.cpp cxx $after
```

With an ftlc that makes RISC-V programs, give one for this machine too. It builds the simulator, `src/tools/rv64_run.cpp`, and the
programs run in that. Bring up a new back end with `tests/c/first.c`, which only adds two numbers.

```sh
src/tools/rv64_cross.sh build/rv64 $after
ftlc run -O2 tests/small.cpp c build/rv64/ftlc $after
ftlc run -O2 tests/small.cpp cxx build/rv64/ftlc $after
```

`cxx` then also runs the C++ programs of `src/tools/train` and compares them with what they print on this machine.

It works the same with an ftlc whose programs need no operating system. The tests that need files or threads are then left out, and those
in `tests/c/bare` come in: traps, a timer interrupt, inline assembly, and `malloc` until the memory is full.

`threads` compiles the small programs with 1, 2, 4 and 8 threads and compares the bytes. One more program has headers that
include each other by two paths, which decides whether its files can be read at the same time.

```sh
ftlc run -O2 tests/small.cpp threads $after
```

The small programs cannot show everything. Large functions, and groups of thousands of functions that call each other,
only turn up in programs like SQLite. Before a pull request that changes how work is split over threads, also compare
the output on the programs in [Benchmarks](benchmarks.md).

## Pull requests

Changes reach `master` through a pull request. The [`tests`](../.github/workflows/tests.yml) workflow builds the
compiler with and without the change on an Apple silicon runner, then runs `same` and `speed` on the two, and `edits`,
`links`, `sources`, `reuse`, `runs`, `awake` and `ahead` on the new one.
Merge when it passes. It runs once more on `master` after the merge, and the run of the pull request ends.

GitHub does not always have a Mac free. A run that got none is red although no test failed.
[`tests-again`](../.github/workflows/tests-again.yml) starts such a run again by itself, up to ten attempts in all.

A change that is meant to alter the output, such as an update from upstream, needs the label `changes-output`. The
programs then still have to compile and work, but the bytes may differ.

Tools for this repository are written in C or C++ and need nothing installed.
