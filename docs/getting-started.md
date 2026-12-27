# Getting started

There are no ready-made bubble-ftlc downloads: you build it once, on the Mac that will use it, because the build is
tuned to that machine.

## You need

- A Mac with Apple silicon.
- Homebrew's LLVM: `brew install llvm`.
- An `ftlc` to start from, since the compiler is written in C++23 and built with itself. Upstream's installer puts one
  in `~/.ftlc/bin`: `curl -fsSL https://ftlc.sh | bash`.

## Build and install

```sh
git clone https://github.com/bubblebabyboi/bubble-ftlc
cd bubble-ftlc
src/tools/macos_clang.sh build/mac ~/.ftlc/bin/ftlc
```

This takes several minutes. It ends by checking that the new compiler writes the same programs, byte for byte, as an
ftlc built the ordinary way, and fails if any differ. Then install it:

```sh
cp ~/.ftlc/bin/ftlc ~/.ftlc/bin/ftlc.upstream      # a way back
cp build/mac/fast/ftlc ~/.ftlc/bin/ftlc.new
mv ~/.ftlc/bin/ftlc.new ~/.ftlc/bin/ftlc
```

Copy to a new name and rename, as above. macOS can refuse to run a signed program that was overwritten in place.

> **Do not run `ftlc upgrade`.** It downloads upstream's release and replaces bubble-ftlc with it. To update, pull this
> repository and build again.

## Compile something

```c
// hello.c
#include <stdio.h>
int main(void) { printf("hello\n"); }
```

```sh
ftlc hello.c -o hello && ./hello
ftlc -O0 hello.c -o hello          # the fastest build, for the edit-compile-run loop
ftlc run hello.c                   # compile and run in one step
```

C++ works the same way, with several files on one command line: `ftlc -o app main.cpp util.cpp`.

ftlc optimizes fully unless told otherwise: no `-O` option means `-O3`.

## Turn the cache on disk on

The [header cache](command-line.md#the-header-cache) is on by default. The other one, which keeps finished code on disk, is not:

```sh
export FTLC_CACHE=1      # in ~/.zshrc
```

With it, compiling something that has not changed takes a few milliseconds. See
[the command line](command-line.md#the-cache-on-disk).

## Next

Before you point a build system at it, read [Compatibility](compatibility.md). The most important difference: ftlc
does not link prebuilt libraries, so a library's sources go on the command line with yours.
