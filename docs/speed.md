# What makes it faster

Upstream FTLC is already fast. bubble-ftlc makes it faster on Apple silicon Macs without giving up any optimization. The
programs it writes do the same as upstream's, and most are identical, byte for byte. There are three exceptions: programs with
[tables of function pointers](#calls-through-tables-of-pointers), a few functions of large programs where the optimizer
[starts with fewer phis](#fewer-phis), and the header cache, which can change the order of functions and data.

Together the changes take about 28% off a full compile. After an edit, eight of the nine measured programs compile 1.7 to 4.4
times as fast as with upstream's compiler when the build starts at once, and 3 to 69 times as fast when it starts 0.3 seconds
later. `ftlc run` was 5 to 7 times as fast as FTLC 0.4.26's. [Benchmarks](benchmarks.md) has these numbers. The ones below are for one change at a time,
measured when it was made.

## What we changed

### The header cache

Most of a small C++ compile is reading headers, and they rarely change. So a helper process stays behind that has read
them, and the next compile of the file starts from there. [The header cache](command-line.md#the-header-cache) says when it is
used, and [Internals](internals.md#the-header-cache) how it works.

Time to compile again after a small edit, on an Apple M4 (median of 15), with bubble-ftlc in both columns:

| Program | Options | Ordinary | Header cache |
|---|---|---|---|
| nlohmann/json | `-O0` | 38.4 ms | **14.9 ms** |
| nlohmann/json | `-O3` | 53.2 ms | **29.6 ms** |
| nlohmann/json | `-O3 --cache` | 48.8 ms | **24.5 ms** |
| {fmt}, header-only | `-O0` | 28.9 ms | **11.7 ms** |
| {fmt}, header-only | `-O3` | 43.0 ms | **25.9 ms** |
| standard containers | `-O0` | 10.7 ms | **7.8 ms** |
| standard containers | `-O3` | 17.3 ms | **14.4 ms** |

The first compile of a file takes as long as before. The helper then works for about as long as one compile, in the
background.

### Large programs after an edit

In a large program the helper itself had work left after an edit, even though nearly nothing had changed:

- It compiled some functions again that were the same as before: those with constants that the optimizer made for them, and
  those that name a string out of a table or call `memset`. In SQLite these were 5 of 2,169 functions, but one has 11,000 instructions.
- It read a large file while it was still being written, and had to start over.
- A command sent the whole text of the file to ask whether its program was ready. Now it sends a hash.

Time of a compile after a small edit of SQLite's `shell.c` at `-O3` on an otherwise idle M4 (median of 7, two series):

| When | Before | Now |
|---|--:|--:|
| 0.3 s after the save | 9.8 to 10.4 ms | **2.8 to 3.1 ms** |
| right after the save | 91 to 132 ms | **63 to 64 ms** |

nlohmann/json and Lua at `-O0` take 5 to 11% less time right after a save, and about as long as before 0.3 s after it.

### An idle Mac kept awake

A Mac with nothing to do slows its processor down within 0.2 seconds. The next command then starts on a slow processor: on an
idle M4, `/usr/bin/true`, which does nothing, takes 5.8 ms, and 0.8 ms when the Mac is awake. This was most of the time of a
compile after an edit, because the helper had the program ready long before. So for 60 seconds after a save or a compile
the helper keeps one processor core waiting for events (`wfe`) instead of asleep.

Time of a compile after a small edit on an otherwise idle M4 (median of 7), header cache in both columns:

| Program | Options | When | Not kept awake | Kept awake |
|---|---|---|--:|--:|
| nlohmann/json | `-O0` | 0.3 s after the save | 10.7 ms | **2.4 ms** |
| nlohmann/json | `-O0` | right after the save | 27.3 ms | **13.9 ms** |
| Lua | `-O0` | 0.3 s after the save | 13.8 ms | **3.1 ms** |
| Lua | `-O0` | right after the save | 20.1 ms | **11.7 ms** |
| SQLite | `-O3` | 0.3 s after the save | 14.6 ms | **9.6 ms** |
| SQLite | `-O3` | right after the save | 121 ms | 121 ms |

SQLite right after a save varied too much to show a gain: from 104 to 166 ms, and from 90 to 122 ms when kept awake. Its two
rows are from before [the change for large programs](#large-programs-after-an-edit).

It was 20 seconds at first. An agent often saves several files or runs other commands before it builds, so now it is 60:
nlohmann/json at `-O0`, compiled 25 seconds after the save, took 11.9 ms with 20 seconds and 3.0 ms with 60.

The core that waits takes about 0.4 W. On a Mac that is busy with other programs nothing is gained, because its processor is
fast already, and the helper does not keep it awake. Waking up now and then is not enough: a core that was awake 40% of the
time made no difference.

### Programs examined ahead of time

macOS examines a new program the first time it starts: it asks Apple's servers about it, which takes about 120 ms, and scans it
for malware, which takes about 110 ms. Now [the helper has that done when the file is saved](command-line.md#the-header-cache). It
starts the finished program frozen, so macOS examines it in full, but it never runs. macOS remembers the result when the
file is moved, but not when it is copied. So the command moves it.

Time to build a program and start it, 0.3 seconds after an edit, on an Apple M4 (median of 11):

| Program | Options | Before | Now |
|---|---|--:|--:|
| hello.c | | 218 ms | **3.4 ms** |
| nlohmann/json | | 230 ms | **4.3 ms** |
| nlohmann/json | `-g` | 259 ms | **5.1 ms** |
| nlohmann/json | `-lm` | 266 ms | **4.3 ms** |

The json program reads a file and adds up 1,000 records. The same program takes 15 ms in Python and 7.4 ms in Bun. The last two rows
also gain because `-g` and `-lm` had no header cache before.

### Programs started from memory

macOS examines a new executable file for malware the first time it starts. That took longer than the compile, so
`ftlc run` now [starts the program from memory](command-line.md#ftlc-run), and its file is not examined.
`FTLC_RUN_MEMORY=0` turns that off. Time from the command to the end of the program after a small edit, on an Apple M4
(median of 12), with the header cache in both columns:

| Program | Options | From its file | From memory |
|---|---|---|---|
| nlohmann/json | `-O0` | 133 ms | **30 ms** |
| nlohmann/json | `-O3` | 139 ms | **42 ms** |
| standard containers | `-O0` | 126 ms | **31 ms** |
| standard containers | `-O3` | 127 ms | **31 ms** |
| hello.c | `-O0` | 112 ms | **24 ms** |

Running json again without a change went from 127 to 8 ms when one run followed right after the other, and from 182 to
26 ms with 0.6 s between them. That is because json needs an option (`-I`): with options, `ftlc run` writes the program's
file again each time, so macOS examined it each time. Without options a second run was already fast.

This works only in the build with Clang, not in an ftlc that ftlc built.

### Built with Clang and a profile

Upstream's Mac compiler is built by ftlc itself. Measuring it showed that an M3 spent about 40% of its capacity
waiting for the compiler's own instructions to arrive and about 20% on mispredicted branches. Little was lost to
arithmetic. The compiler is a lot of code that runs once, spread over a large file.

So `src/tools/macos_clang.sh` builds it with Clang, using a profile of the compiler at work on that Mac. The code that
runs is packed together, in the order it first runs. Small programs compile in about 10% less time.

The profile comes from small programs, from ftlc compiling itself, and from the six real programs in `tests/programs`.
Adding those six made ftlc 1 to 2% faster on real code it had not seen.

Six more settings take another 3% off a compile, on all nine programs of the [benchmarks](benchmarks.md) and at both
`-O0` and `-O3`. This is what each adds on an M4, measured by leaving it out:

| Setting | Less time |
|---|---|
| No code for exceptions, which ftlc never catches (`-fignore-exceptions`) | 0.9% |
| No stack protector (`-fno-stack-protector`) | 0.7% |
| Optimizing once more in the link (`-flto`) | 0.6% |
| Less inlining: only the code behind 95% of the counts is hot, not 99%, and `inline` functions get no higher limit | 0.6% and 0.3% |
| Real programs weigh more in the profile than the small ones in `src/tools/train` | 0.4% |
| Blocks placed for fewer jumps (`-enable-ext-tsp-block-placement`) | 0.3% |

`-fno-assume-sane-operator-new` is there for safety, not speed. ftlc's `operator delete` reads a header in front of the
object. Clang otherwise assumes that nothing is there, and with some settings it built an ftlc that crashed.

In that build, the code signature is hashed with the processor's SHA-256 instructions, and source text is scanned 16
bytes at a time with NEON. Neither matters as much as the layout.

### A faster start

An empty program takes 0.8 ms from start to end on an M4, and `ftlc --version` took 1.3 ms. Most of the difference was macOS
looking for the 180 system functions that ftlc uses in about 40 libraries, one after the other. The final link now names
the five libraries that have most of them, to be asked first. And ftlc's first thread, which only waited for the thread with the
large stack, now touches the pages of memory that the compile needs next.

`hello.c` compiles in about 20% less time at `-O0`, cJSON in 9%, Lua in 5%, nlohmann/json in 3% and SQLite in 2%.

### The text of a program searched once

Before the lexer, ftlc looks through the whole text of a program for the headers it includes and for the parts of its library
that it needs. It did that again for each word: half of the 17 ms that SQLite took there went to one macro name. Now a few
passes look at 16 bytes at a time with NEON and find everything at once. Sources and headers are read ahead on four threads,
and the tokens of the library are decoded side by side.

19 programs compile in 8% less time on average. Ten of them were not used to write this: 11% at `-O0`, 8% at `-O3`.
There are two costs. Headers inside `#if 0` are read for nothing, and when four builds of a dozen tiny files run at once,
each takes 3% longer.

### Ready-made runtime code on arm64

FTLC carries machine code for its C library's functions so that it need not optimize them again for every program.
Upstream does this on x86-64 only. Here it works on arm64 too, and with `--cache` functions that did not change are
reused after an edit. [Internals](internals.md#the-runtime-memo) explains how it stays correct.

### Memory touched ahead of time

The first touch of a page of memory takes more than a microsecond on macOS, and a small compile did that about 1,500
times on its main thread. A helper thread now does it first, and another reads in the parts of the compiler's own file
that every compile needs. Single compiles take about 3% less time and about 4% more processor time. When eight
compiles run at once there is no difference. This works only in the build with Clang.

### Runtime code looked up on several threads

Checking which ready-made functions fit a program used to happen on one thread. It is now spread over all cores, which
takes 0.4 to 0.9 ms where it took 1.2 to 2.2 ms. In whole compiles the gain was too small to measure on the busy Mac we
tested on.

### Source files read in place

When a program has several files, their tokens are renumbered before the preprocessor reads them. That used to be done
on a copy: 38 MB for SQLite. Now the first read of a file does it in place, and only a header that is read again is
copied. SQLite compiles in 4% less time at `-O0`. FTLC does this too since 0.5.1.

### Constant arguments found on several threads

One pass looks for arguments that point at the same constant data in every call. It ran on one thread and took 45 ms
when ftlc compiled itself. Each function is now looked at on any thread, and the changes are still made one after
another in the same order. Large programs compile in about 1% less time at `-O3`. FTLC has since made this pass parallel in
its own way, and we use that.

### The fast lexer loop on Apple silicon

FTLC has a lexer loop that takes 16 bytes at once, finds the end of a name in them, and looks short names up by those bytes
without a hash. It was written for x86-64 only, so on a Mac every token went the slow way. It now has a NEON version.
Comments are searched 16 bytes at a time as well: a macro defined in one could matter to an `#include`.

After the lexer, one thread went over all tokens of a program four times: to number the lines, to number the strings, to find
the few tokens that need work, and to turn C++ keywords back into names in C. For large programs all threads now do
this. FTLC has since found a way of its own: the preprocessor notes the tokens that need work, and what comes after goes
straight from one to the next. We use that now, and still number the lines and strings of large files on all threads.

On an M4 SQLite compiles in 8% less time at `-O0` and 3% less at `-O3`, and Lua and zstd in 1 to 2% less.

### Fewer walks over each function in the arm64 back end

Before it writes code, the back end looks for instructions that can be folded into others, for what needs a place in the
stack frame, and for the constants that need a register. It went over all instructions of a function 12 times or more for this.
Now one walk puts the few instructions that each of these steps wants into lists. The live intervals and about 40 tables were
also allocated again for each function; now each thread keeps them for its next function, as the x86-64 back end already did.
Which functions always get the same constant as an argument is now found on several threads.

On an M4 this takes 4 to 6% fewer cycles for C programs at `-O0`, and 3% for nlohmann/json.

### What a thread has of its own

On a Mac, each access to a `thread_local` variable calls a function. FTLC did that for every allocation, for every check that
the stack is deep enough, and for each speculative step of the parser. Clang's builds now have all of this in one block, whose
address is in the table of `pthread_setspecific()`. A register points to that table, so it takes two loads. This saves about 2% of
the instructions of every compile, and about 1% of the time.

### Calls through tables of pointers

A program such as SQLite calls hundreds of functions through tables of pointers. FTLC makes one function for each such table that picks
the target. It also made a small extra function for each target, for a jump table that only x86-64 and WebAssembly use: 2,121 of the
5,653 functions in SQLite at `-O0`. On arm64 they are now left out, and the picking function calls the target itself. On
an M4 SQLite compiles in 6% less time and Lua in up to 6% less, and SQLite itself runs with 1 to 3% fewer cycles.

### Fewer phis

Before the optimizer works on a function, its local variables become values, with a phi wherever two paths bring different ones.
Many of these phis were only read by each other, and the next step removed them: 18% of them in SQLite at `-O3`, 40% in
{fmt}. They are no longer made. The steps after that see a slightly different function now and then, so its code can differ
from upstream's: 1 of the 4,179 functions in SQLite, 13 of 7,026 in ftlc. The memory of the syntax tree is also used again for
what comes next, which saves 6 to 11% of the page faults. Both together take 0.3% off a full compile.

### Less repeated work for templates and exceptions

To see which functions can throw, the C++ parser goes through all functions once more at the end. It now does so on several threads.
When the compiler only tries whether a template fits a call, it no longer works out the `noexcept` of a function that it may
not choose, and it does not form the types of the parameters again that it has just formed. {fmt} and nlohmann/json compile in
1 to 3% less time on an M4.

### Functions inlined without waiting for a whole level

A function is inlined into its callers after it is finished itself. The compiler went through the program level by level, and
at the end of each level all threads waited for the slowest one. Now a group of functions begins as soon as the ones it calls
are done, and the group with the longest path of callers goes first. The members of a large cycle of calls, 2,457 functions
in SQLite, are looked at on all threads, and the functions are gone through fewer times before and after.

At `-O0` only small functions of the library and those marked `always_inline` are copied. Going level by level cost more
there than it did work: threads started and waited for each other up to 35 times, for a few microseconds of work each.
Now one thread does these small functions first, and then all their callers are done at once. Functions without such a
call are skipped.

At `-O3` on an M4: {fmt} compiles in 5% less time, nlohmann/json and the standard containers in 4%, Lua in 3%, and zstd and
SQLite in about 1%.

### Repeated headers in C programs

When one command compiles several C files, each reads its headers again. The tokens are now copied a few pages at a time, so
that they are still in the cache when their lines are moved. And a header that is reached by two paths, such as
`compress/../common/mem.h` and `common/mem.h`, is read from disk once. zstd compiles in 6% less time at
`-O0`. Lua and zlib, with few such headers, did not change.

The files of a program are also preprocessed at the same time. A header with two paths used to stop that for all files, because
the second path only turned up while reading. These paths are now followed before the threads start. For the 26 files of
zstd this halves the time until parsing begins, and the whole compile at `-O0` takes 13% less time in the median and 21% less
at best.

### Less work on every thread

- Dead code is found in one walk backwards over a function. Before, it took a walk and a list of everything alive.
- The body of a finished function is only taken apart when something needs its memory.
- Which functions keep a pointer they are given is found by looking at each function once, not in rounds.
- The machine code is copied into the program without growing the buffer, and calls are resolved with one look.
- Freed memory in blocks of up to 128 KB stays with the thread that freed it, and does not go back to the system's `malloc`.

Together: 2 to 4% less time at `-O3` and 1 to 3% less at `-O0` on an M4, for up to 7% more memory at `-O3`.

## What did not help

- More or fewer threads, or different thread priorities.
- Building the compiler for size.
- FTLC's own profile-guided build, in place of Clang's.
- Clang's `-O3` in place of `-O2` for the compiler itself. With the settings above it is 1% slower.
- A second, context-sensitive profile. It gains 0.5% without `-flto` and nothing with it.
- Other orders of the functions. Even a random one costs only 0.9%, and no order at all 0.5%.
- Generating code for the first functions while the rest is still parsed. In a prototype for C, 94% of SQLite's functions
  were ready early, but the parser became slower by as much as was saved, and code can only be generated when the whole
  program is known, because of inlining.
- Parsing the bodies of C functions on several threads. In a prototype one thread read the file and gave 2,703 of the
  bodies in SQLite to three others. The output stayed the same, but the whole compile took 5 to 6% longer in the median and
  was no faster at best. The first thread saved 9 of its 39 ms: it still reads all declarations, looks through each body to
  see if it can be moved, and waits about 50 times until all bodies are done.
- Parsing the bodies of C++ functions on several threads. In a prototype 120 of 438 compiles gave another result than
  before, and each cause that we fixed led to the next one.
- Skipping optimizer passes that will find nothing, by first noting what a function contains. Most passes do change
  something. At most 2% of a SQLite build at `-O3` could be saved.
- Splitting cold code from hot functions, more code without branches, no jump tables, no vectorizing, other alignments.

## What is left

Parsing is the largest part of a C++ compile and runs on one thread: 20 of 28 ms for nlohmann/json at `-O0`. What we know
about it:

- About a tenth of that compile parses library functions and classes that every program uses unchanged. A prototype that
  stores such functions already parsed gave identical output, but only 1.4% less time on average, for a compiler that is
  3 MB larger.
- About 60% of the calls that match template arguments or choose an overload repeat an earlier one. They are the cheap ones:
  7% of the parsing.
- Function bodies could be parsed on several threads. With four threads and no cost for sharing, the parsing of
  nlohmann/json would take a third less time and that of {fmt} 43% less. But most of the work in a body makes classes and
  functions that other bodies need, so nearly all tables of the parser would have to be shared safely.
