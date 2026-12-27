# What makes it faster

Upstream FTLC is already fast. bubble-ftlc makes it faster on Apple silicon Macs without giving up any optimization:
**the programs it writes are identical, byte for byte, to upstream's.** Kept headers, below, are the one exception: they
can change the order of functions and data.

Together the changes take about 13% off a full compile. After an edit, a program with large headers compiles 2 to 3
times as fast as with upstream's compiler, and `ftlc run` is 5 to 7 times as fast. With longer pauses between the edits
the gain can be smaller. [Benchmarks](benchmarks.md) has these numbers. The ones below are for one change at a time,
measured when it was made.

## What we changed

### Headers kept between compiles

Most of a small C++ compile is reading headers, and they rarely change. So a helper process stays behind that has read
them, and the next compile of the file starts from there. [Kept headers](command-line.md#kept-headers) says when it is
used, and [Internals](internals.md#kept-headers) how it works.

Time to compile again after a small edit, on an Apple M4 (median of 15), with bubble-ftlc in both columns:

| Program | Options | Ordinary | Headers kept |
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

### Programs started from memory

macOS examines a new executable file for malware the first time it starts. That took longer than the compile, so
`ftlc run` now [starts the program from memory](command-line.md#ftlc-run), and its file is not examined.
`FTLC_RUN_MEMORY=0` turns that off. Time from the command to the end of the program after a small edit, on an Apple M4
(median of 12), with kept headers in both columns:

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
copied. SQLite compiles in 4% less time at `-O0`.

### Constant arguments found on several threads

One pass looks for arguments that point at the same constant data in every call. It ran on one thread and took 45 ms
when ftlc compiled itself. Each function is now looked at on any thread, and the changes are still made one after
another in the same order. Large programs compile in about 1% less time at `-O3`.

## What did not help

- More or fewer threads, or different thread priorities.
- Building the compiler for size.
- FTLC's own profile-guided build, in place of Clang's.
- Clang's `-O3` in place of `-O2` for the compiler itself. With the settings above it is 1% slower.
- A second, context-sensitive profile. It gains 0.5% without `-flto` and nothing with it.
- Other orders of the functions. Even a random one costs only 0.9%, and no order at all 0.5%.
- Splitting cold code from hot functions, more code without branches, no jump tables, no vectorizing, other alignments.
- When functions that call each other are inlined, waiting for fewer of them. Half of the waits could go, but the ones
  that remain take as long.

## What is left

Parsing is the largest part of a small compile and runs on one thread. Much of it is library functions that thousands
of programs use unchanged. A prototype that stores them already parsed took about 4% off with identical output. It is
not in this repository yet.
