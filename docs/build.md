# Build from source

With an installed `ftlc`, from the release's top directory:

```sh
flags="-std=c++23 -O3 -Wall -Wextra -Wno-unused-parameter"
mkdir -p build/gen
ftlc -std=c++23 -O3 src/tools/mkembed.cpp -o build/mkembed && build/mkembed src build/gen
ftlc -std=c++23 -O3 -Isrc -Ibuild/gen src/tools/mkimage.cpp -o build/mkimage
build/mkimage build/gen/libimage.bin build/gen/libimage_embed.cpp
ftlc $flags -Isrc -Ibuild/gen src/unity.cpp -static -o build/stage1
```

`build/stage1` is a working compiler. The published binary also carries a cache of precompiled runtime code,
recorded by compiling the programs in `src/tools/train`, and is built twice:

```sh
top=$PWD; mkdir -p build/rtmemo && n=0
for f in src/tools/train/*.c src/tools/train/*.cpp; do for o in -O0 -O3; do n=$((n+1)); mkdir -p build/rtmemo/$n
  (cd build/rtmemo && FTLC_RTMEMO_RECORD="$PWD/$n" FTLC_NOCACHE=1 "$top/build/stage1" $o "$top/$f" -o /dev/null); done; done
build/mkembed --rtmemo build/rtmemo build/gen
memo=-DFTLC_RTMEMO_IMAGE=$(sha256sum build/gen/rtmemo.inc | cut -c1-64)
build/stage1 $flags $memo -Isrc -Ibuild/gen src/unity.cpp -static -o build/stage2
build/stage2 $flags $memo -Isrc -Ibuild/gen src/unity.cpp -static -o build/stage3 && cmp build/stage2 build/stage3
```

`build/stage2` is `ftlc-x64-linux`; its SHA-256 matches `checksums.txt`. Without an `ftlc`, build the first
compiler with GCC 14 or later: `g++ -std=c++23 -O0 -w -Isrc -Ibuild/gen src/unity.cpp -static -o build/stage0`
(and `mkembed`, `mkimage` with g++ the same way), then use `build/stage0` for stage 1.

## Other targets

Targets: `x64-linux`, `a64-linux`, `a64-macos`, `x64-windows`, `wasm64-wasi`, `wasm32-wasi`. For example
`a64-linux`:

```sh
defines="-DFTL_ARCH_A64 -DFTL_OS_LINUX"; target=a64-linux; gen=build/gen/$target
build/mkembed src $gen $target
build/stage2 -std=c++23 -O3 $defines -Isrc -I$gen src/tools/mkimage.cpp -o build/mkimage-$target
build/mkimage-$target $gen/libimage.bin $gen/libimage_embed.cpp
build/stage2 $flags $defines -Isrc -I$gen src/unity.cpp -static -o build/cross-$target   # a cross compiler
mkdir -p build/$target
build/cross-$target $flags $defines -fsigned-char -Isrc -I$gen src/unity.cpp -o build/$target/ftlc   # runs there
```

`-fsigned-char` is needed for a compiler that runs on arm64 Linux: `build/a64-linux/ftlc` is `ftlc-a64-linux` of
`checksums.txt`. With `target=a64-macos` (`-DFTL_ARCH_A64 -DFTL_OS_MACOS`, no `-fsigned-char`),
`build/a64-macos/ftlc` is `ftlc-a64-macos` of `checksums.txt`. The other cross compilers take
`-DFTL_ARCH_X64 -DFTL_OS_WINDOWS` (`x64-windows`), `-DFTL_ARCH_WASM64 -DFTL_OS_WASI` (`wasm64-wasi`) and
`-DFTL_ARCH_WASM32 -DFTL_OS_WASI` (`wasm32-wasi`).

This cross build leaves out the cache of precompiled runtime code, which is recorded by running the compiler. To
include it on an arm64 Mac, follow the first section there instead, with `build/mkembed src build/gen a64-macos`, the
two defines above added to `flags`, `shasum -a 256` for `sha256sum`, and no `-static`. The code signature contains the
output's file name, so give stages 2 and 3 the same name in different directories before comparing them.

## A faster ftlc for one Mac

On an Apple silicon Mac with Homebrew's `llvm` (Clang 18 or later), this builds an ftlc that writes the same programs
and compiles faster:

```sh
src/tools/macos_clang.sh build/mac      # the ftlc to start from is the second argument (default: ftlc)
```

The compiler's time goes to fetching its own instructions more than to computing, so it is built with Clang and a
profile of ftlc compiling `src/tools/train` and itself on that Mac: the code that runs is packed together, in the order
it first runs. The build also hashes the code signature with the SHA-256 instructions and scans text with NEON, which
`ftlc` does not compile for arm64 yet. The result, `build/mac/fast/ftlc`, is for that Mac's processor (`-mcpu=native`).
The script ends by comparing what it writes with what an ftlc built by ftlc writes, and fails if a byte differs.
`LLVM=<directory>` names another LLVM.
