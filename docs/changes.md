# Changes

## bubble-ftlc

Based on FTLC 0.5.2. The programs it writes do the same as upstream's, with the same optimizations. Most are identical, except
that programs with tables of function pointers call through them [in a shorter way](speed.md#calls-through-tables-of-pointers),
that a few functions of large programs [differ a little](speed.md#fewer-phis), and that the [header cache](command-line.md#the-header-cache) can change the order of functions and data.

- A changed file compiles again with its headers already read, on by default on a Mac. This also works with `-c`, and for
  programs of several files, where the other files are kept too (in C++, those that come before the changed one). Functions that did not change keep their machine code.
- **Fixed: a build after an edit could give a wrong program**, without a message. It happened when the file itself changed
  what a header does: a class that the header only declares, held by a `std::unique_ptr`, was never destroyed; the
  program's own `operator new`, and its overloads, operators and specializations, were not used by functions of the header.
  The same for a class template, an enum or a constant that the header only declares, and for functions that only a
  `concept`, a `requires` or a default argument looks for.
  Builds of bubble-ftlc from before this change have the fault. Full compiles never had it.
- Fixed: a `constexpr` static member of a class template could ask about a class that was not finished. In a base class that
  gets the derived class as its argument, `static constexpr bool sized = has_size<D>::value;` was always false, and
  `sizeof(D)` an error. Such a member is now read when something uses it. A static member that is not `constexpr` still
  asks too early. FTLC has this too.
- Fixed: a trait such as `has_impl<T>` said yes to a private member, for the whole program, when a friend or a member of the
  class was the first to ask. A template now has the rights of its own class and its own friends, not of the code that uses
  it. FTLC has this too.
- Fixed: `noexcept(...)` and the initializers of members asked about a class that was not finished: a class around this one,
  or the class derived from it. The answer was wrong, and for a concept it stayed wrong in the whole program. They now wait
  until the class is finished, and so do member classes of a base class template that ask about the derived class. For
  constructors, destructors, operators, virtual functions and functions that are only declared there, `noexcept(...)` still
  asks too early, but no concept keeps that answer. FTLC has this too.
- Fixed: a member function of a class inside a class template could not be defined outside if that class also had an alias.
  FTLC has fixed this too, but like us it then rejected `Outer<T>::Alias::f`, a definition that uses the alias. That works again here.
- Fixed: `requires { f(t); }` in a template said yes for an `int` when `f(int)` was only declared after the template. The call
  itself was an error. FTLC has this too.
- Fixed: after `using std::ranges::sort;`, `sort(v, {}, &Item::rank)` was an error, and so was the name through a namespace with
  such a line in it. The same for the other algorithms. FTLC has fixed the first, but not the name through a namespace.
- Fixed: calling a function template of one's own with the name of a variable in `std`, such as `cerr`, through a `using
  namespace` of its namespace ended with an internal error. FTLC has this too.
- Fixed: `auto [x, y] = t;` took the members of `t` instead of `get<0>(t)` and `get<1>(t)` when `std::tuple_size` of its class
  had been named before that class was defined. FTLC has this too.
- Fixed: one instance of a class template could use the private members of another, such as `Box<char>` in `Box<int>`, without
  being its friend. This is now an error, except in partial specializations, constraints and signatures of member templates,
  where Clang allows it. FTLC has this too.
- Fixed: `sizeof` of a static member `const int list[];` that a base class template defines outside was an error when the base
  gets the derived class as its argument. FTLC has this too.
- A variable called `pre` or `post`, or `using namespace std` in another file of the program, no longer keeps a program from
  using the header cache.
- The compile already starts when the file is saved.
- An idle Mac stays awake for 20 seconds after a save or a compile, so that the next one starts at full speed: 2.4 ms, not 10.7, for
  nlohmann/json. `FTLC_STAY_AWAKE=0` turns it off.
- `ftlc run` starts programs from memory on a Mac, when ftlc was built with Clang, without the wait of 100 ms or more
  for a new executable file. macOS then does not examine that file for malware; `FTLC_RUN_MEMORY=0` turns this off.
- A build for Apple silicon Macs with Clang and a profile: `src/tools/macos_clang.sh`.
- Ready-made runtime code on arm64, and reuse of unchanged functions with `--cache`.
- Memory is touched ahead of the main thread on macOS.
- The text before the lexer is searched once, 16 bytes at a time, and ftlc itself starts faster.
- Clang builds ftlc with `-flto` and settings that were measured one by one.
- The fast lexer loop, which reads 16 bytes at a time, now also works on Apple silicon.
- The tokens of large C programs are looked through on all threads.
- The arm64 back end goes over each function a few times less, and keeps its tables for the next function.
- What each thread has of its own is found through a register on a Mac, not with a function call.
- Functions in tables of pointers are called directly on arm64, without a small extra function for each.
- A command whose program is ready asks the helper with a hash of the file, not with the whole text: 3 ms for SQLite, not 10.
- A large file that is saved in pieces no longer makes the helper start too early, and it reuses the code of every function
  that did not change, also of those with tables and constants of their own: SQLite at `-O3` right after a save takes 63 ms, not 91 to 132.
- Less repeated work for templates, and several threads find out which functions can throw.
- The search for names that nothing declares goes over a C++ program once, on several threads. The functions that make calls through
  pointers are built once for all files of a C program.
- Fixed: a function with several pointers to constant objects could get its constants in another order from one compile to the
  next. The program did the same. FTLC has fixed this too.
- Inlining at `-O0` skips the functions that get nothing inlined, and does the others in one step.
- Functions are inlined as soon as the ones they call are done, and C programs of several files read a header once even if
  different paths lead to it.
- Less work on every thread: memory, dead code, captured pointers and the writing of the program.
- The ready-made code is looked up on several threads.
- Source files are read in place, and constant arguments are found on several threads.
- Fixed two bugs that only our build with Clang had: a rare crash while the compiler exits, and `ftlc run` failing with
  "cannot write" when several runs of a program start at once just after it changed.
- Fixed: about one helper in 15 ended with an internal error while it started, so the next compile was an ordinary one. The
  programs were right, only later.
- Merged FTLC 0.4.27 to 0.5.2, with its new parser tables, preprocessor and arm64 optimizations. Everything in this list is
  still there, or FTLC now does the same itself.
- Quick tests on real programs, set up for every pull request.
- New documentation.

[What makes it faster](speed.md) has the details.

## Upstream releases

### 0.5.2 (2026-12-28)

- Various bug fixes and performance improvements.

### 0.5.1 (2026-12-28)

- Various bug fixes and performance improvements.

### 0.5.0 (2026-12-28)

- Static position-independent executables with `-pie`.
- The C++17 Bessel functions (`std::cyl_bessel_j` and the others).
- `[[likely]]` and `[[unlikely]]` on `case` labels, and `__builtin_expect` on a `switch` value, are honored.
- arm64 Linux: `ftlc` and the programs it builds run on ARMv8.0 CPUs (Raspberry Pi 3 and 4); inline assembly for hints, barriers and system registers.
- Various bug fixes and performance improvements.

### 0.4.28 (2026-12-27)

- Various bug fixes and performance improvements.

### 0.4.27 (2026-12-27)

- An executable for x64-windows.
- Various bug fixes and performance improvements.

### 0.4.26 (2026-12-26)

- Various bug fixes and performance improvements.

### 0.4.25 (2026-12-26)

- Various bug fixes and performance improvements.

### 0.4.24 (2026-12-26)

- Various bug fixes and performance improvements.

### 0.4.23 (2026-12-26)

- Executables for a64-linux and a64-macos.
- Various bug fixes and performance improvements.

### 0.4.22 (2026-12-25)

The first release.

- A C23 and C++23 compiler with its own C and C++ libraries, in one static binary.
- C23 with GNU extensions by default; C99, C11 and C17 with `-std=`. C++23; older `-std=c++` values compile as
  C++23.
- x86-64 Linux; arm64 Linux, macOS, Windows and WebAssembly (WASI) are experimental and built from source.

News and later releases: https://rysana.com/ftlc/news
### 0.5.2 (2026-12-28)

- Various bug fixes and performance improvements.

### 0.5.1 (2026-12-28)

- Various bug fixes and performance improvements.

### 0.5.0 (2026-12-28)

- Static position-independent executables with `-pie`.
- The C++17 Bessel functions (`std::cyl_bessel_j` and the others).
- `[[likely]]` and `[[unlikely]]` on `case` labels, and `__builtin_expect` on a `switch` value, are honored.
- arm64 Linux: `ftlc` and the programs it builds run on ARMv8.0 CPUs (Raspberry Pi 3 and 4); inline assembly for hints, barriers and system registers.
- Various bug fixes and performance improvements.

### 0.4.28 (2026-12-27)

- Various bug fixes and performance improvements.

### 0.4.27 (2026-12-27)

- An executable for x64-windows.
- Various bug fixes and performance improvements.

### 0.4.26 (2026-12-26)

- Various bug fixes and performance improvements.

### 0.4.25 (2026-12-26)

- Various bug fixes and performance improvements.

### 0.4.24 (2026-12-26)

- Various bug fixes and performance improvements.

### 0.4.23 (2026-12-26)

- Executables for a64-linux and a64-macos.
- Various bug fixes and performance improvements.

### 0.4.22 (2026-12-25)

The first release.

- A C23 and C++23 compiler with its own C and C++ libraries, in one static binary.
- C23 with GNU extensions by default; C99, C11 and C17 with `-std=`. C++23; older `-std=c++` values compile as
  C++23.
- x86-64 Linux; arm64 Linux, macOS, Windows and WebAssembly (WASI) are experimental and built from source.

News and later releases: https://rysana.com/ftlc/news
