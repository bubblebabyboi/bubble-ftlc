# Plugins

A plugin is C++ code built into the compiler. It runs while your program compiles and can turn a data file, a SQL
schema or a pattern into C++ that is checked like the rest of your code. The program pays nothing for it at run time.

Plugins come from upstream, are experimental, and are not in the compiler you get from
[Getting started](getting-started.md). This repository has five, in `plugins/`: JSON, CSV, TOML, SQL and regex.

## Build a compiler with plugins on a Mac

Follow [With ftlc only](build.md#with-ftlc-only), then list the plugins and build once more:

```sh
printf '#include "%s"\n' data/json.cpp data/csv.cpp data/toml.cpp sql/sql.cpp regex/re.cpp > plugins/ftlc_plugins.inc
ftlc $=flags -DFTLC_PLUGINS -Iplugins src/unity.cpp -o build/ftlc-plugins
build/ftlc-plugins --plugins         # lists them
```

Do not use `plugins/build.sh` on a Mac: it builds a compiler that writes x86-64 Linux programs.

## Data files

```cpp
struct Limits { int max_items; };
struct Config { std::string_view name; int port; Limits limits; };
constexpr Config config = __load("example.toml");
static_assert(config.port == 8080);
```

`__load` reads a JSON, CSV or TOML file into a variable. The file's keys must match the type's members; a mistake is a
compile error that points into the data file. With `auto`, the type comes from the file.

## SQL

```cpp
__import("example.sql");      // each CREATE TABLE becomes a struct with a member for each column
```

A column that may be NULL is a `std::optional`. The plugin only makes types; it does not talk to a database.

## Regular expressions

```cpp
bool ok = re`\d+(\.\d+)?`.match("3.14");
```

The pattern becomes a matcher at compile time, and a wrong pattern is a compile error. The syntax is JavaScript's,
without backreferences, lookaround and `\b`. There are also `search`, `find_all`, `count` and `match_groups`.

Each plugin has an example: `build/ftlc-plugins plugins/regex/example.cpp -o example && ./example`.

## Write one

```cpp
#include "plugin/plugin.h"

// upper`text` becomes the string literal "TEXT".
static void upper(const Ftl::Plugin::LiteralIn& in, Ftl::Plugin::Out& out) {
    std::string s(in.text);
    for (char& c : s)
        if (c >= 'a' && c <= 'z') c -= 32;
    out.string(s, 0);
}
FTLC_PLUGIN({.name = "upper", .literals = {"upper"}, .literal = upper});
```

Save it as `plugins/upper.cpp`, add `#include "upper.cpp"` to `plugins/ftlc_plugins.inc`, and build again. Now
``std::puts(upper`hi`);`` prints `HI`.

`out.code(text, at)` writes C++, `out.string(text, at)` a string literal, and `out.error(at, message)` reports an
error at byte `at` of the input. A plugin must not throw, and may be called from several threads at once.
`--plugin-trace` shows what plugins wrote. For larger examples, read `plugins/regex/re.cpp` and `plugins/sql/sql.cpp`.
