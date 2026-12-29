# Building

Run everything from the top directory. You need an `ftlc` to start from; any recent one works.

## A faster ftlc for one Mac

This is the build bubble-ftlc is about. It needs an Apple silicon Mac and Homebrew's `llvm` (Clang 18 or later).

```sh
src/tools/macos_clang.sh build/mac ~/.ftlc/bin/ftlc
```

The arguments are a directory for the build and the `ftlc` to start from (default: the one on your `PATH`). Set `LLVM`
to use another LLVM. The result is `build/mac/fast/ftlc`.

The script works in five steps:

1. Build ftlc with ftlc.
2. Compile the programs in `src/tools/train` with it, and store the machine code of the runtime functions they use.
   Later compilers carry that code instead of generating it again.
3. Build ftlc with Clang, with counters in it.
4. Compile the same programs, the real ones in `tests/programs` and ftlc itself with that, to learn which code is hot and in which order it first runs.
5. Build the final ftlc with that profile and that order. The optimizer runs once more in the link (`-flto`), and the script
   passes it a few options that were measured: [What makes it faster](speed.md#built-with-clang-and-a-profile). It is linked
   so that macOS finds the system functions it uses sooner, which saves a fifth of a millisecond at every start.

At the end it compares what the final compiler writes with what the one built by ftlc writes, for every training
program and for ftlc itself. The build fails if a byte differs.

The result is for the processor it was built on (`-mcpu=native`). Build it on the Mac that will use it.

For a quick build while you work on the code, set `FTLC_ONLY=1`. The script then stops after step 2, which takes about
10 seconds and needs no LLVM. The result, `build/mac/stage2/ftlc`, writes the same programs as the final one; it is just
slower. See [Testing a change](testing.md).

## With ftlc only

Without LLVM you can still build a working compiler for the Mac, just not as fast a one:

```sh
flags="-std=c++23 -O3 -w -DFTL_ARCH_A64 -DFTL_OS_MACOS -Isrc -Ibuild/gen"
mkdir -p build/gen
ftlc -std=c++23 -O3 -w src/tools/mkembed.cpp -o build/mkembed
build/mkembed src build/gen a64-macos
ftlc $=flags src/tools/mkimage.cpp -o build/mkimage
build/mkimage build/gen/libimage.bin build/gen/libimage_embed.cpp
ftlc $=flags src/unity.cpp -o build/ftlc
```

`$=flags` is how zsh splits a variable into words; in bash write `$flags`. `mkembed` packs the library's sources into
the compiler and `mkimage` packs them again already split into tokens. The whole compiler is one source file,
`src/unity.cpp`, which includes the others.

This one lacks the stored runtime code of step 2 above.

GCC cannot build ftlc on macOS. On Linux, GCC 14 or later can.

## For another system

Each target is a compiler of its own, chosen by two defines and a name:

| Target | Name | Defines |
|---|---|---|
| x86-64 Linux | `x64-linux` | none |
| arm64 Linux | `a64-linux` | `-DFTL_ARCH_A64 -DFTL_OS_LINUX` |
| arm64 macOS | `a64-macos` | `-DFTL_ARCH_A64 -DFTL_OS_MACOS` |
| RISC-V Linux | `rv64-linux` | `-DFTL_ARCH_RV64 -DFTL_OS_LINUX` |
| RISC-V, [no operating system](targets.md#risc-v-without-an-operating-system) | `rv64-bare` | `-DFTL_ARCH_RV64 -DFTL_OS_BARE` |
| x86-64 Windows | `x64-windows` | `-DFTL_ARCH_X64 -DFTL_OS_WINDOWS` |
| WebAssembly | `wasm64-wasi`, `wasm32-wasi` | `-DFTL_ARCH_WASM64` or `-DFTL_ARCH_WASM32`, with `-DFTL_OS_WASI` |

Put the name after `build/mkembed src build/gen` and the defines in `flags`, and the steps above give a compiler that
runs on your machine and writes programs for that target.

`src/tools/rv64_cross.sh build/rv64` does that for RISC-V and also builds `rv64_run`, a small simulator to run the programs with.
With `bare` as the third argument the programs need no operating system.
The code is for cores with the B and Zicond extensions, such as Slopcore, and never makes a misaligned access.

bubble-ftlc's work is on `a64-macos`, and that is the only target it is tested on. For the others, use
[upstream](https://github.com/rysana-os/ftlc).

## checksums.txt

`checksums.txt` lists upstream's release files. A build of this repository does not match them, because the source is
different.
