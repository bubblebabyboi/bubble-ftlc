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
