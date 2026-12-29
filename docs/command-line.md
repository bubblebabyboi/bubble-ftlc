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

## The cache on disk

This cache keeps finished code in files. It is off by default. The [header cache](#the-header-cache) is another one, and it is
on by default.

| Option or variable | Meaning |
|---|---|
| `--cache`, `FTLC_CACHE=1` | reuse the result of a compile whose inputs have not changed |
| `--cache=off`, `FTLC_NOCACHE=1` | do not use it, even when `FTLC_CACHE=1` is set |
| `--cache=stats`, `--cache=clear` | show its size and place; empty it |
| `FTLC_CACHE_DIR` | where it is (default `~/.cache/ftlc`) |
| `FTLC_CACHE_SIZE` | the most it may hold (default `2G`) |

Set `FTLC_NOCACHE=1` when you measure compile times, or you will be timing the cache.

## ftlc run

`ftlc run` compiles a program, keeps it in the cache directory, and starts it. When nothing changed, it does not compile
again. The program gets the arguments, input, environment and exit status it would have on its own.

**On a Mac it starts from memory.** macOS examines every new executable file for malware the first time it starts, which
takes 100 ms or more, and a program you just compiled is always new. `ftlc run` loads the program into a process of its
own instead, the way an interpreter would, so macOS does not examine the program's file. `FTLC_RUN_MEMORY=0` starts it
from its file, with that check. In Activity Monitor and in crash reports, a program started from memory can show as
`ftlc`.

These programs always start from their file: those compiled with `-g`, so that a debugger and crash reports know their
lines, those that link other libraries than the system's, and those with functions marked `export_name`.

This is only about `ftlc run` and `--diff-opt`. A program you compile with `-o` and start yourself is examined as usual,
but often [before you start it](#the-header-cache).

## The header cache

After a compile, a helper process stays in memory with the headers of the file already read. When you change the file
and compile it again, the helper only has to read your own code. With several files, it has read all the others too, and
starts from there. This is on by default on a Mac, for these commands:

| Command | What the helper keeps | When a helper starts |
|---|---|---|
| `ftlc app.cpp -o app` | the headers | after a compile of 10 ms or more |
| `ftlc -c file.c` | the headers | when `file.c` is newer than its `.o`, so not in the first build of a project |
| `ftlc a.c b.c c.c -o app` | the other files, and the headers of the one you changed last | as for one file |
| `ftlc a.o b.o c.o -o app` | the same, from the `.o` files | as for one file |

When a script compiles many programs one after the other, or many changed files, at most one helper starts every two
seconds. When you change another file than last time, that build is an ordinary one, and the next helper is for that file.

In C++, the files that come after the changed one in the command are read again each time, because their meaning can depend on
it. So a build takes the least time when the file you are working on is the last one.

| Option or variable | Meaning |
|---|---|
| `--keep-headers`, `FTLC_KEEP_HEADERS=1` | keep the headers of every such file, however short the compile |
| `--keep-headers=off`, `FTLC_KEEP_HEADERS=0` | never |
| `FTLC_KEEP_HEADERS=trace` | also say after each compile whether a helper did it |

The helper also starts to compile when you save the file, so part of the work is done, or all of it, when your command
comes. It writes nothing until then. After 8 versions in a row that no command asked for, it stops doing this until the next
command. It also reads your headers again when you change one. `FTLC_COMPILE_ON_SAVE=0` turns both off.

**It compiles new files too.** When a new source file appears next to the one you compiled last, a helper compiles it with
the same options, and with its name in the place of the old one: after `ftlc a.cpp -o a` it expects `ftlc b.cpp -o b`. When your
command is another one, the file is compiled in the ordinary way. Several files that appear within
half a second, as from a checkout, are left alone. A helper for a new file ends after 2 minutes if no command comes.

**macOS examines the program before you start it.** The first start of a new program takes 100 to 250 ms, because macOS asks
Apple's servers about it and scans it for malware. So when you save the file, the helper also starts the finished program,
but frozen: it ends without having run a single instruction, and macOS examines it as always. Your command then moves it to
its place, and `./app` starts at once. This needs about 0.3 seconds between the save and the start. Apple's servers are
then asked about every version that you save, not only about those that you start. `FTLC_CHECK_AHEAD=0` turns it off.

**It keeps an idle Mac awake for a moment.** A Mac with nothing to do slows its processor down within 0.2 seconds, and even a
tiny program then takes several times as long. For 60 seconds after a save or a compile, a helper keeps one processor core
waiting instead of asleep, so the next compile starts at full speed. On an M4 this takes about 0.4 W. The Activity Monitor
shows it as a busy `ftlc`, though it does next to nothing. When other programs keep the fast cores busy, it stops. `FTLC_STAY_AWAKE=5` makes
it 5 seconds, `FTLC_STAY_AWAKE=0` turns it off.

**One huge file.** A program in a single file, such as `sqlite3.c`, has a helper too, even if its first code comes before its first
`#include`. In C, if the file is most of the program, the helper reads all of it ahead. When you change the bodies of functions,
a build reads only these functions again. After any other change, such as a new function, a comment between two functions or a
struct with another member, it is an ordinary compile, which begins when you save the file. With `-Wall` or `-c`, the helper reads only the
headers ahead, as for any other file, and a build with warnings is an ordinary compile.

A helper ends after 10 minutes without a command, and there are at most 4. One takes 10 to 150 MB of memory,
depending on the headers, and about 460 MB for SQLite. A disk with the project cannot be ejected while a helper is there. A change to a header, to the
options or to the compiler is noticed, and the file is then compiled in the ordinary way.

When a helper finds an error, the ordinary compile runs as well and has the last word. After a save the helper starts that one
itself and keeps its messages, so they are often there when your command comes. Right after a save, a build with an error
takes as long as without a helper.

**The bytes can differ.** A program compiled from the header cache has the same optimizations and does the same, but its
functions and data can be in another order, and so can the numbers in the names of unnamed types. In a `.o` file, only the
lists of names can be in another order. Turn it off when the same source must always give the same file. It is off when
`CI`, `SOURCE_DATE_EPOCH` or `FTLC_NOCACHE` is set.

**When the file changes what a header does.** Your file can add an overload, an operator or a specialization that a
template in a header then uses, or give a class, an enum or a constant that the header only declares its content. A helper that has read the header's
functions ahead cannot know that. It notices such a file and leaves it to an ordinary compile. The next helper for the file
only reads the headers and nothing ahead: that saves less time.

**These are always compiled in the ordinary way:**

- a file with a coroutine or a contract, or with one of these after its first code: an `#embed`, an `#include` of a
  macro (unless it is in an `#if` that is not taken), or a `#pragma` other than `GCC diagnostic`, `GCC visibility`, `GCC unroll`, `pack`, `warning`, `warn` and `intrinsic`
- a file that consists of `#include` lines only, one that includes itself, and one that defines its own `operator new`
  when a header uses `new`
- an input or output that is not a file, such as `-` or `/dev/stdout`
- a program with a library that `-l` finds in a `-L` directory; `-lm`, `-lpthread` and others that are built in are fine
- several files with C and C++ mixed, with `-g` or an archive, or with `.c` and `.o` files mixed
- several C files where the order matters and the changed one is not the last: code that runs before `main`, tables made
  with `section` attributes, and two different versions of one weak or inline function
- several files, when the compiler has something to say about any of them, and a single file when it has something to say
  about one of its headers, such as a warning that `-Wall` turns on
- a file with a header that leaves a namespace or an `extern "C"` open

After three versions in a row that a helper could not compile, the file gets no helper for 10 minutes.

There is one difference that we know of. In a C program of several files where the changed one is not the last, two mistakes
that span files are not reported: `sizeof` of an array whose size only another file gives, and a `static` function with the
name of a function that another file makes an alias of.

## Looking into a compile

```sh
ftlc --time main.cpp                 # the time of each phase
ftlc --diff-opt main.c               # run at -O0 and -O3 and compare what the program prints
ftlc --facts=facts.json main.cpp     # what was inlined and vectorized, and why not, as JSON
```

In a script, give `--diff-opt` an input that ends, such as `</dev/null`: it reads all of it to give both runs the same.
When it finds a difference, the program most likely has undefined behavior.
