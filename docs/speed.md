# What makes it faster

Upstream FTLC is already fast. bubble-ftlc makes it faster on Apple silicon Macs without giving up any optimization:
**the programs it writes are identical, byte for byte, to upstream's.** Together the changes take about 12% off a
compile; see [Benchmarks](benchmarks.md).

## What we changed

### Built with Clang and a profile

Upstream's Mac compiler is built by ftlc itself. Measuring it showed that an M3 spent about 40% of its capacity
waiting for the compiler's own instructions to arrive and about 20% on mispredicted branches. Little was lost to
arithmetic. The compiler is a lot of code that runs once, spread over a large file.

So `src/tools/macos_clang.sh` builds it with Clang, using a profile of the compiler at work on that Mac. The code that
runs is packed together, in the order it first runs. Small programs compile in about 10% less time.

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
compiles run at once there is no difference.

### Runtime code looked up on several threads

Checking which ready-made functions fit a program used to happen on one thread. It is now spread over all cores, which
takes 0.4 to 0.9 ms where it took 1.2 to 2.2 ms. In whole compiles the gain was too small to measure on the busy Mac we
tested on.

## What did not help

- More or fewer threads, or different thread priorities.
- Building the compiler for size.
- FTLC's own profile-guided build, in place of Clang's.

## What is left

Parsing is the largest part of a small compile and runs on one thread. Much of it is library functions that thousands
of programs use unchanged. A prototype that stores them already parsed took about 4% off with identical output. It is
not in this repository yet.
