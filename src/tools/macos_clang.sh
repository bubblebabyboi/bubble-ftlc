#!/bin/bash
# Builds ftlc for the Mac it runs on with Clang and a profile measured there: docs/build.md, "A faster ftlc for one Mac".
# Usage, from the top directory: src/tools/macos_clang.sh <build directory> [<ftlc to start from>]
# With FTLC_ONLY=1 it stops at <build directory>/stage2/ftlc, built by ftlc itself: seconds, and no Clang needed.
# With FTLC_ONLY=clang it goes on to <build directory>/plain/ftlc, built by Clang but not made fast, for the tests.
set -euo pipefail
top=$PWD out=${1:?usage: src/tools/macos_clang.sh <build directory> [<ftlc>]} first=${2:-ftlc}
llvm=${LLVM:-/opt/homebrew/opt/llvm}
clang=$llvm/bin/clang++ profdata=$llvm/bin/llvm-profdata
mkdir -p "$out" && cd "$out" && out=$PWD
mkdir -p gen rtmemo raw programs stage1 stage2 plain fast
export FTLC_NOCACHE=1
unset FTLC_CACHE
target="-DFTL_ARCH_A64 -DFTL_OS_MACOS"
flags="-std=c++23 -O3 -w $target -I$top/src -Igen"
quiet() { "$@" 2> >(grep -v '^experimental: ' >&2); }

echo "1/5 ftlc with ftlc"
quiet "$first" -std=c++23 -O3 -w "$top/src/tools/mkembed.cpp" -o mkembed
./mkembed "$top/src" gen a64-macos
quiet "$first" $flags "$top/src/tools/mkimage.cpp" -o mkimage
(cd "$top" && "$out/mkimage" "$out/gen/libimage.bin" "$out/gen/libimage_embed.cpp")
quiet "$first" $flags "$top/src/unity.cpp" -o stage1/ftlc

echo "2/5 the cache of precompiled runtime code"
n=0
for f in "$top"/src/tools/train/*.c "$top"/src/tools/train/*.cpp; do
    case $f in */simd.c*) continue ;; esac
    for o in -O0 -O3; do n=$((n + 1)); mkdir -p rtmemo/$n; echo "$n $o $f"; done
done > jobs
xargs -P 4 -L 1 sh -c 'FTLC_RTMEMO_RECORD="$PWD/rtmemo/$0" stage1/ftlc -w "$1" "$2" -o programs/r$0 2>/dev/null' < jobs
./mkembed --rtmemo rtmemo gen
memo=-DFTLC_RTMEMO_IMAGE=$(shasum -a 256 gen/rtmemo.inc | cut -c1-64)
quiet stage1/ftlc $flags $memo "$top/src/unity.cpp" -o stage2/ftlc
[ -z "${FTLC_ONLY:-}" ] || [ "$FTLC_ONLY" = clang ] || { echo "built $out/stage2/ftlc"; exit 0; }

# -ffp-contract=off: constants are folded with the arithmetic the source states.
# ftlc catches no exceptions (only operator new(nothrow) does, when memory runs out), so it is built without the code for
# them. Its operator delete reads a header in front of the object: -fno-assume-sane-operator-new keeps Clang from taking
# that for a read of nothing.
build="$clang -std=c++23 -O2 -w -mcpu=native -ffp-contract=off -fno-math-errno -fignore-exceptions
    -fno-assume-sane-operator-new -fno-stack-protector $target $memo -I$top/src -Igen"
link() { # The C++ library inside, and no exported operator new: dyld would patch every system library to use it.
    "$clang" "$1" -o "$2" -nostdlib++ "$llvm/lib/c++/libc++.a" "$llvm/lib/c++/libc++abi.a" -Wl,-dead_strip \
        -Wl,-no_exported_symbols "${@:3}" 2> >(grep -v 'was built for newer' >&2)
}
if [ "${FTLC_ONLY:-}" = clang ]; then
    $build -O1 -c "$top/src/unity.cpp" -o plain/ftlc.o
    link plain/ftlc.o plain/ftlc
    echo "built $out/plain/ftlc"
    exit 0
fi
# The system finds each function that a program imports by asking the forty libraries in libSystem one after the other, which
# takes a tenth of a small compile. The fast ftlc has it ask the five that have most of them first, then libSystem.
quick_link() {
    local lib f=()
    mkdir -p stubs
    for lib in system/libsystem_c system/libsystem_kernel system/libsystem_pthread system/libsystem_malloc \
        system/libsystem_platform libSystem.B; do
        printf '%s\n' '--- !tapi-tbd' 'tbd-version: 4' 'targets: [ arm64-macos, arm64e-macos ]' \
            "install-name: '/usr/lib/$lib.dylib'" 'current-version: 1' 'compatibility-version: 1' '...' \
            > "stubs/${lib#system/}.tbd"
        if [ "$lib" = libSystem.B ]; then f+=("stubs/$lib.tbd"); else f+=("-Wl,-weak_library,stubs/${lib#system/}.tbd"); fi
    done
    link "$@" -nostdlib "${f[@]}" "$("$clang" -print-libgcc-file-name)" -Wl,-undefined,dynamic_lookup \
        -Wl,-fixup_chains
}
echo "3/5 an instrumented ftlc with Clang (minutes)"
$build -fprofile-generate -mllvm -pgo-temporal-instrumentation -c "$top/src/unity.cpp" -o plain/gen.o
link plain/gen.o plain/ftlc -fprofile-generate

echo "4/5 the profile"
rm -f raw/*
# FTLC_PROFILE makes ftlc leave through exit(), which writes the profile.
export FTLC_PROFILE=/dev/null
LLVM_PROFILE_FILE=raw/self.profraw quiet plain/ftlc $flags $memo "$top/src/unity.cpp" -o programs/ftlc
small=$n
for d in "$top"/tests/programs/*/; do
    for o in -O0 -O3; do n=$((n + 1)); echo "$n $o -DHAVE_UNISTD_H -I$d" $(ls "$d"*.c "$d"*.cc "$d"*.cpp 2>/dev/null); done
done >> jobs
xargs -P 4 -L 1 sh -c 'LLVM_PROFILE_FILE=raw/t$0.profraw plain/ftlc -w "$@" -o programs/t$0 2>/dev/null' < jobs
unset FTLC_PROFILE
cmp programs/ftlc stage2/ftlc
"$profdata" merge -o small.profdata raw/t*.profraw
"$profdata" merge -o real.profdata $(seq -f 'raw/t%g.profraw' $((small + 1)) $n)
# Everyday compiles count more than one of a large program, and real programs (48 in all) more than the ones in train.
"$profdata" merge -weighted-input=12,small.profdata -weighted-input=36,real.profdata -weighted-input=1,raw/self.profraw \
    -o all.profdata
"$profdata" order small.profdata -o names.txt
sed -e '/^#/d' -e 's/^/_/' names.txt > order.txt
rm -f raw/*

echo "5/5 the fast ftlc (minutes)"
# For LLVM, in the compile and in the link: inline less where code is not hot, and place blocks for fewer jumps.
inline="-profile-summary-cutoff-hot=950000 -inlinehint-threshold=100 -enable-ext-tsp-block-placement"
$build -flto $(printf -- '-mllvm %s ' $inline) -fprofile-use=all.profdata -c "$top/src/unity.cpp" -o fast/ftlc.o
last="fast/ftlc.o fast/ftlc -flto $(printf -- '-Wl,-mllvm,%s ' $inline) -Wl,-order_file,order.txt"
quick_link $last && fast/ftlc --version > /dev/null 2>&1 || { echo "(linked the usual way)"; link $last; }

# It must write the same programs as the ftlc built with ftlc.
quiet fast/ftlc $flags $memo "$top/src/unity.cpp" -o programs/ftlc
cmp programs/ftlc stage2/ftlc
xargs -P 4 -L 1 sh -c 'mkdir -p programs/$0a programs/$0b && stage2/ftlc -w "$@" -o programs/$0a/p 2>/dev/null &&
    fast/ftlc -w "$@" -o programs/$0b/p 2>/dev/null && cmp programs/$0a/p programs/$0b/p' < jobs
echo "built $out/fast/ftlc: the same output as $out/stage2/ftlc on $((n + 1)) programs"
