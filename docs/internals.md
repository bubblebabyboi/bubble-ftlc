# Internals

ftlc reads source and writes a finished program in one process. There is no assembler, no linker and no temporary
file. `src/unity.cpp` includes every other source file, so the compiler itself is one compile.

## What a compile does

`main` in `src/driver/main.cpp` runs the phases that `ftlc --time` reports:

| Phase | What happens | Where |
|---|---|---|
| lex + preprocess | Splits the source into tokens and expands macros. The standard library is not read from disk: it is in the compiler, already split. | `src/front/lexer.cpp`, `preprocess.cpp`, `libimage.cpp` |
| parse + sema | Parses and checks types in one pass, and creates template instances. A library function's body is parsed only when something uses it. | `src/front/parse_*.cpp`, `sema_*.cpp` |
| lower to IR | Turns functions into the intermediate form, several at a time. | `src/ir/lower.cpp` |
| optimize + codegen | Runs the optimizer over that form, one function per thread, and generates machine code. | `src/ir/pipeline.cpp`, the other files in `src/ir`, `src/arch/<cpu>/codegen.cpp` |
| write object | Places functions and data, fills in addresses, signs the file and writes it. | `src/arch`, `src/os` |

Parsing is one thread's work and takes more than half of a small `-O0` compile. That is why more cores help large
programs more than small ones.

## Other parts

| Directory | Contents |
|---|---|
| `src/rt` | the C and C++ libraries that programs get, as source |
| `src/backend` | register allocation and the store of ready-made code, shared by the processors |
| `src/support` | memory, threads, containers, hashing, error messages |
| `src/driver` | options, the cache, `ftlc run` |
| `src/plugin` | the plugin interface |
| `src/tools` | the programs that build the compiler |

## The runtime memo

The library's C functions, such as the ones behind `printf` and `malloc`, are compiled from source into each program.
To avoid optimizing them every time, the compiler carries their machine code.

It cannot simply paste that code in: a function's best code can depend on the rest of the program. So for each library
function, `Executable::memo` in `src/backend/memo.cpp` hashes everything its code depends on: its intermediate form,
the options, and facts about the functions it calls and the data it uses. If the hash is among the stored ones, that
code is what the compiler would have generated, and it is used. If not, the function is compiled as usual.

With `--cache` and in the helper of the [header cache](#the-header-cache) this holds for every function of the last
compile. Stored code names a string, a global or a function by its number among those that the intermediate form
names. The optimizer can bring in more: a string out of a constant table, when a loop over the table is unrolled, or a
call to `memset`. `name_all()` gives those the numbers after that, in an order that depends on nothing but what is in
the hash. Constants that the optimizer makes are stored with the code.

`FTLC_RTMEMO_VERIFY=1` generates the code anyway and stops if it differs from the stored code. Use it after changing
the optimizer or the code generator.

## Starting programs from memory

For `ftlc run` on a Mac, `src/driver/run_image.cpp` does the work of the system's loader. ftlc replaces itself with a
new ftlc that has the program's path in `FTLC_RUN_IMAGE`, next to the descriptor of its lock. That one maps the
program's segments, adjusts its pointers, looks up its system functions, sets the memory protections and calls its
start, before ftlc does anything else.

It knows only what `src/os/macos/macho.cpp` writes. Anything else in the file, such as a second library, makes it start
the file in the ordinary way. ftlc has to be built by Clang for this: a program built by ftlc has its own C library,
which cannot look up the system's functions by name. A change to what `macho.cpp` writes needs the same change here.
`FTLC_RUN_MEMORY=trace` prints which way a program was started, and the `runs` test fails when one was started the wrong
way.

## The header cache

A helper (`src/driver/keep_headers.cpp`) compiles a file with everything after its last `#include` skipped, and stops
when the parser gets there. It then reads ahead: first the function bodies the headers need, which are otherwise read
at the end of the file. After that a copy of the process compiles the file as it is now and reports which functions of
the headers and the library it used, and the helper reads those too.

**What reading ahead must not change.** At the end of the file such a body can find more than before it: another overload
or operator, a specialization, the destructor of a class that the headers only declare, the program's own `operator new`.
So the parser notes every name that is looked up, where it could be found and by the types of which arguments
(`asked_names_`), and which classes, enums, constants and array sizes were not known (`before_rest`, `adds_to()`,
`Settles`). When the rest declares any of that, it calls `give_up()`, but not for a function that the header has already
declared the same way, and for a constant only when something that was read ahead has its name in it. The
driver leaves a mark for this file, and the next helper pauses after the headers without reading anything ahead: then
nothing has been looked up too early. `tests/small.cpp meanings` has a program for each of these rules.

Then it calls `fork()`. The new process has all of that in memory, and waits for the next version of the file. When it
comes, the process lexes the new text, puts it in the place of the skipped part and compiles on as usual, while the
helper makes the next copy. `src/front/header_pause.h` describes the part inside the compiler.

On a Mac the helper also watches the file (`Watch`, with `kqueue`). When it is saved, the waiting process gets the new
text at once and compiles it, but stops in `before_output()`, before it writes anything. If a command then asks for
exactly this text, it gets the go-ahead. The command sends a hash of the file for that, and the text only when the
helper asks for it. A large file is written in pieces, so the helper first makes sure that the file stays as it is
(`settled` in `wait()`). If the file is saved again or the command brings another text, that process is
stopped, and the next copy starts over. If a header changed, the helper starts another one that reads the new header,
and ends.

**No `#include` in front.** In `sqlite3.c` the first code comes before the first `#include`, and both are inside an `#ifndef`. The
helper then pauses at the last line that is outside of every `#if` (`header_part()`). Only the library is ready at that place, so
a build that comes right after the save gains little at `-O0`. But the file is compiled when it is saved, like any other.

**One large file.** In a C program, a file of more than 100 KB with hardly any headers in front of its code gets more,
if it is most of the program: the helper pauses at the end of the file (`can_pause_at_end()`), with all of it parsed.
When the file changes, `find_edits()` compares the two texts. If only the bodies of functions are different, the new
process reads just these functions once more and puts them in the place of the old ones
(`src/front/edited_functions.cpp`). If lines were added or removed, that includes every function that uses its line
number, as an `assert()` does. Anything else goes to an ordinary compile, and then the next helper begins with the new
text.

At the end of the file a body can find more than at its own place. So the process gives up when a word of the body is
declared, defined or undefined further down, or only inside of a body, and structs that the file completes further down
are incomplete while it reads. A body that defines a macro, or declares a function or an `extern` variable, does not get
this when it changes. A static function whose address only the old body took stays in the program until the next build,
and a new string comes after all others. A program with `#line`, `__COUNTER__`, `#pragma pack` and the like, also in its headers, and a
build with `-c`, `-g`, a sanitizer or `-Wall` (some of its messages are about the whole program) do not get this, and
one with messages goes to an ordinary compile. When the pause at the end does not work for a file, a mark keeps the
helpers of the next 10 minutes in front of the code.

**Includes after the first code.** The skipped part is inside an `#if 1-1`. Only the preprocessor works that out, so the
files that the rest includes are found, read and turned into tokens with all others. The new text has to include the
same files in the same order, and finds them by name (`HeaderPause::files`).

**Several files.** A program of several files is compiled as one text, whether it comes from sources or from `.o` files,
which hold their source. In C the helper moves the file that changed last to the end and pauses after its headers
(`pause_link()`). Everything that goes by the order of the files calls `give_up()` when the changed file was not the last
one: start-up code, tables in sections, a name that only another file declares, and the choice between two versions of a
weak or inline function. See `Parser::check_order()` and `first_one_counts()`. In C++ too much goes by the order. There
the helper pauses at the place where the file is (`HeaderPause::unit`), after the headers of the file and everything before
it, and the new process reads the files after it once more.

After it has answered, the process leaves the machine code of the program's functions in memory that it shares with the
helper. The next one takes the code of each function whose hash is still the same, as `--cache` does with a file. The
hash is that of the [runtime memo](#the-runtime-memo) with more in it, because the code of any function can be stored.
With `FTLC_KEEP_HEADERS=trace FTLC_CACHE_VERIFY=1` the compiler generates that code anyway, stops if it differs, and
says how many functions it compared.

What keeps it correct:

- Before each use, the helper checks every file the headers came from, and every place where a header was looked for.
- The library parts chosen for the new text must be the same as for the old one. This is checked while the new process
  compiles, and it writes nothing before the answer is there.
- Reading ahead must not add anything that runs when the program starts.
- Only a compile without errors counts, and for several files one without any message. Otherwise the ordinary build runs,
  which finds the same error or none, and has the messages in the order of the files. The helper stays.
- The new process writes only when the command that asked is still there. A command that was ended with Ctrl-C leaves
  nothing behind.
- What the rest looks up itself, such as `__has_include` or a file for `#embed`, is checked again right before the output is
  written. `__TIME__` is never taken from a compile that began when the file was saved.
- An object file lists the names it defines and needs, and a link takes files out of a library by them. So `find_stale()`
  leaves out what only an older version of the file used. It knows this from a record of which function used which.
- Whatever else could make a difference calls `give_up()`, and the file is compiled in the ordinary way.

## Memory

The compiler takes memory in 2 MB chunks and rarely gives any back before it exits. On macOS the first touch of each
16 KB page is slow, so in the Clang build a helper thread touches new chunks before the main thread gets to them
(`MemoryHelper` in `src/support/support.cpp`). It never allocates anything itself, because the allocator waits for it.

In the Clang build, `new` and `delete` are the compiler's own (at the end of the same file). Each thread cuts blocks of up
to 128 KB from its chunks and keeps the freed ones in lists by size. Larger blocks come from the system.

## The rule for changes

A change that makes the compiler faster must not change what a compiled program does, and must not give up an optimization.
The simplest proof is a program that is the same byte for byte, and nearly every change in this fork was checked that way.
Other bytes are fine if the change saves time that was measured. Then programs are compiled both ways and run, and what
they print is compared, also with Clang's. The same input must still give the same output every time. There are two such
cases: calls through tables of pointers on arm64, and the [header cache](#the-header-cache), where functions and data can be
in another order. When you compare two compilers, give the outputs the same file name in two
directories: macOS puts the name in the program's signature.
