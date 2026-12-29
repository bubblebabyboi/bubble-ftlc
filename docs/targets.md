# Targets

bubble-ftlc is built, tested and measured on **macOS on Apple silicon**. The code for upstream's other targets is
still here, but the fork does not test it: x86-64 Linux, arm64 Linux, x86-64 Windows and WebAssembly. For those, use
[upstream FTLC](https://github.com/rysana-os/ftlc).

An `ftlc` writes programs for one target only. There is no `-target` option; [Building](build.md#for-another-system)
shows how to make a compiler for another one.

## macOS on Apple silicon

- macOS 11 or later. No Intel Macs and no iOS.
- Programs are signed executables that use only the system's own library.
- Upstream calls this target experimental, and the compiler prints a line saying so.
- `-g` records function names and types, but not yet line numbers.
- `-S` does not work. Use `objdump -d` on the program.
- `-march=` is accepted and ignored: programs run on every Apple silicon Mac, even though bubble-ftlc itself is built
  for one processor.
- C and C++ calls that exist only on Linux, such as `epoll`, are errors.

## RISC-V without an operating system

`rv64-bare` writes programs that run on [Slopcore](https://github.com/bubblebabyboi/slopcore) itself, in machine mode, with nothing below them.

```sh
src/tools/rv64_cross.sh build/bare ~/.ftlc/bin/ftlc bare
build/bare/ftlc -O2 hello.c -o hello
build/bare/rv64_run hello
```

The program is an ELF file for address 0x80000000, where its first instruction lies. With `-g` it has the sections that
`objcopy -O binary` needs to make a flat image. The start-up code is part of every program: it turns the float unit on, sets the
stack and the trap vector, clears `.bss` and calls `main`.

- `printf`, `malloc` and the rest of the C library work, and so does C++ with exceptions and streams. The standard streams are
  the UART. Only the functions that a program uses are in it.
- When `main` returns 0 the program prints `SLOP TEST PASS`, otherwise `SLOP TEST FAIL exit code N`, as Slopcore's tests expect. A trap that
  nobody handles prints its cause, its address and `mtval`, and ends the program.
- Slopcore's SDK works as it is: `make CC=/path/to/build/bare/ftlc` builds its examples and benchmarks. Its `slop_exit` and
  `slop_trap_dispatch` then take the place of ours. A program without the SDK can define `slop_trap_dispatch` to handle traps
  and interrupts; `tests/c/bare/machine.c` does.
- Inline assembly can have several instructions, labels, integer and float operands and any number of results. It knows the base
  instructions, `M`, `Zba`, `Zbb`, the scalar crypto instructions, most float instructions and all CSRs. A block may change `t0` to `t6`,
  `a0` to `a7` and the float registers that a call may change.
- The SDK's options `-T`, `-nostdlib`, `-nostartfiles`, `-nodefaultlibs` and `-ffreestanding` are accepted.
- The clock counts cycles at 100 MHz, as the SDK assumes. The stack has the last 8 MB of the 128 MB, and nothing notices when it overflows.

What does not work:

- Vector instructions and `riscv_vector.h`.
- Assembly files. The SDK's `crt0.S` is skipped, because its work is done already, and so is a link script after `-T`.
- The address of a function as a number. FTLC numbers the functions whose address is taken, so writing one to `mtvec` sends traps to
  nowhere, without a warning. `__attribute__((interrupt))` is an error. Use `slop_trap_dispatch`.
- Threads, processes and sockets: using them is an error when you compile. There are no files, so opening one fails.
- `getrandom` and `/dev/urandom`: the core has no source of random numbers. What `getrandom` gives only looks random. Never make keys with it.
