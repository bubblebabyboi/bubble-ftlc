#!/bin/bash
# Builds an ftlc that runs on this machine and writes RISC-V programs, and the simulator to run them with.
# Usage, from the top directory: src/tools/rv64_cross.sh <build directory> [<ftlc to start from> [linux | bare]]
# bare: programs for Slopcore itself, without an operating system.
set -euo pipefail
top=$PWD out=${1:?usage: src/tools/rv64_cross.sh <build directory> [<ftlc> [linux | bare]]} first=${2:-ftlc} system=${3:-linux}
mkdir -p "$out/gen" && cd "$out" && out=$PWD
export FTLC_NOCACHE=1
quiet() { "$@" 2> >(grep -v '^experimental: ' >&2); }
flags="-std=c++23 -O3 -w -DFTL_ARCH_RV64 -DFTL_OS_$(tr a-z A-Z <<< $system) -I$top/src -Igen"

quiet "$first" -std=c++23 -O3 -w "$top/src/tools/mkembed.cpp" -o mkembed
./mkembed "$top/src" gen rv64-$system
quiet "$first" $flags "$top/src/tools/mkimage.cpp" -o mkimage
(cd "$top" && "$out/mkimage" "$out/gen/libimage.bin" "$out/gen/libimage_embed.cpp")
quiet "$first" $flags "$top/src/unity.cpp" -o ftlc
quiet "$first" -O2 -w "$top/src/tools/rv64_run.cpp" -o rv64_run
echo "built $out/ftlc and $out/rv64_run"
