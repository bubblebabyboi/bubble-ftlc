# bubble-ftlc docs

bubble-ftlc is a fork of [FTLC](https://github.com/rysana-os/ftlc), a C23 and C++23 compiler. The fork is about
compile time on Apple silicon Macs. The compiler's command is still called `ftlc`.

**Using it**

- [Getting started](getting-started.md): build it, install it, compile something.
- [Command line](command-line.md): the options you will use most.
- [Compatibility](compatibility.md): what works differently from GCC and Clang. Read it before porting a project.
- [Errors, warnings and fixes](diagnostics.md)
- [Extra library features](library.md)
- [Plugins](plugins.md)
- [Targets](targets.md)

**About the fork**

- [What makes it faster](speed.md): each change, what it gained, and what did not help.
- [Benchmarks](benchmarks.md): GCC, Clang, FTLC and bubble-ftlc on real code, and how to repeat them.
- [Building](build.md): every way to build the compiler.
- [Testing a change](testing.md): the quick tests, and what a pull request has to pass.
- [Internals](internals.md): how a compile runs, and where the code for each step is.
- [Changes](changes.md)
