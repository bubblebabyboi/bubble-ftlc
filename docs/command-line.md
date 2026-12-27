# Command line

```sh
ftlc [options] <files>...            # compile and link
ftlc run [options] <file> [args]...  # compile and run
ftlc help [<topic>]                  # output language warnings diagnostics speed target plugins env all
```

Options are spelled as in GCC, so `make CC=ftlc CXX=ftlc` and similar usually work.

## What to produce

| Option | Result |
|---|---|
| `-o <file>` | the program's name (default `a.out`) |
| `-c` | one `.o` per source file, for `ftlc` to link later |
| `-E` | the preprocessed source, on standard output |
| `-fsyntax-only` | nothing: only check the code |
| `-MD`, `-MMD` | also a `.d` file of dependencies, for make and ninja |
| `-g` | debug information; means `-O0` unless you give an `-O` |

A `.o` file from `ftlc -c` is not machine code. It holds your source text, paths and `-D` values, and the real compile
happens at the link. Do not hand one out if the source is private.

## How much to optimize

| Option | Meaning |
|---|---|
| `-O0` | none: the fastest compile |
| `-O3` | everything; the default. `-O1`, `-O2`, `-Og` and `-Ofast` are the same as `-O3` |
| `-Os`, `-Oz` | everything that does not make the program much larger |
| `--pgo-train='{exe} args'` | builds, runs that command to see which code is hot, and builds again |

`-j <n>` sets the number of threads; the default is one per core. `--time` prints how long each phase of the compile
took.

## Language

| Option | Meaning |
|---|---|
| `-std=<std>` | C defaults to `gnu23`. C++ is always C++23, or `c++26` for contracts |
| `-I <dir>`, `-isystem <dir>` | where to look for headers |
| `-D <name>[=<value>]`, `-U <name>` | define or remove a macro |
| `-include <file>` | include a file before the source |
| `-fsanitize=undefined` | check for undefined behavior while the program runs |

## Warnings

`-Wall` and `-Wextra` add warnings, `-Weverything` nearly all of them, `-w` turns them off. `-Wno-<name>` turns off
one, `-Werror` makes them errors. See [Errors, warnings and fixes](diagnostics.md).

## The cache

| Option or variable | Meaning |
|---|---|
| `--cache`, `FTLC_CACHE=1` | reuse the result of a compile whose inputs have not changed |
| `--cache=off`, `FTLC_NOCACHE=1` | do not use it, even when `FTLC_CACHE=1` is set |
| `--cache=stats`, `--cache=clear` | show its size and place; empty it |
| `FTLC_CACHE_DIR` | where it is (default `~/.cache/ftlc`) |
| `FTLC_CACHE_SIZE` | the most it may hold (default `2G`) |

Set `FTLC_NOCACHE=1` when you measure compile times, or you will be timing the cache.

## Looking into a compile

```sh
ftlc --time main.cpp                 # the time of each phase
ftlc --diff-opt main.c               # run at -O0 and -O3 and compare what the program prints
ftlc --facts=facts.json main.cpp     # what was inlined and vectorized, and why not, as JSON
```

In a script, give `--diff-opt` an input that ends, such as `</dev/null`: it reads all of it to give both runs the same.
When it finds a difference, the program most likely has undefined behavior.
