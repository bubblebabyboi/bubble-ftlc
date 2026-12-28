# Plugins

A plugin is C++ code built into the compiler. It runs while your program compiles and can turn a data file, a SQL
schema or a pattern into C++ that is checked like the rest of your code. The program pays nothing for it at run time.

Plugins come from upstream, are experimental, and are not in the compiler you get from
[Getting started](getting-started.md). This repository has eight, in `plugins/`: JSON, CSV, TOML, SQL, regex, units (si), one array
per field (soa) and checks of how a struct lies in memory (layout).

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

## si: units in the type

``si`9.81 m/s^2` `` is a quantity: a `double` in SI base units whose type holds the unit, so adding meters to
seconds or passing a speed where a length is expected is a build error. `*` and `/` combine units
(`si::Length / si::Time` is `si::Velocity`); a quantity without units, such as meters over meters, is a plain
`double`. ``${x}`` puts a value in: ``si`${grams} g` ``. A literal without a number is one of its unit, which
`in` converts to.

```cpp
si::Velocity v = si`${km} km` / si`2 h`;
double kmh = v.in(si`km/h`);
auto bad = si`3 km` + si`2 s`;  // error: units do not match: length (m) and time (s)
```

Units: m, g, s, A, K, mol, Hz, N, Pa, J, W, C, V, F, ohm, H, T, Wh, eV, L, bar, t, and with SI prefixes from
`p` to `T` (`u` or `µ` for micro); min, h, day, in, ft, mi, nmi, kn, lb, psi, atm and rad take no prefix. A unit is
written as in `kg*m/s^2`, `kg m s^-2`, `J/(mol K)` or `m2`. `si::Length`, `si::Mass`, `si::Energy` and other aliases
name common units. Run the example: `./ftlc-plugins plugins/si/example.cpp -o example && ./example`

## soa: a struct stored as one array per field

`[[soa::layout]]` on a struct gives it `soa::Vector<T>`, a vector that keeps each field in an array of its own,
each starting a cache line. A loop that reads two fields of a million rows then reads only those two arrays,
and the compiler can vectorize it.

```cpp
struct [[soa::layout]] Particle { float x, y, vx, vy; int id; };
soa::Vector<Particle> ps;
ps.push_back({0, 0, 1, 2, 7});
for (float& x : ps.x()) x += 1;  // ps.x() is a std::span<float>
ps[0].id = 8;                    // a row reads and writes like the struct
```

`soa::Vector` has `push_back`, `pop_back`, `resize`, `reserve`, `clear`, `size`, `capacity`, `empty`,
`swap_remove` (removes a row in constant time, the last row taking its place) and a `std::span` per field; a
`const` vector gives spans of `const` and rows by value. Fields must be trivially copyable: not a
`std::string` (store an index or a view), a reference, a const field, a bit-field or a C array (use
`std::array`); the struct has no base classes.

## layout: rules for how a struct lies in memory

The attributes state what a struct's layout must be, and the build fails when it is not, with the order of
fields that would meet the rule.

```cpp
struct [[layout::tight]] Order { double price; long id; int quantity; char side; };  // error: 3 bytes of padding
struct [[layout::fits(64)]] Node { Node* children[5]; unsigned keys[4]; };          // at most 64 bytes
struct alignas(64) Ring {
    alignas(64) [[layout::alone]] std::atomic<long> head;  // no other field on its cache line
    alignas(64) [[layout::alone]] std::atomic<long> tail;
};
struct [[layout::show]] Trade { char side; double price; bool open; };              // only drawn
```

The rules are checked over the whole program, when it links (with `-c`, at the final link). Every struct
with one of these is drawn in `layout.svg`: one row per cache line, a box per field, padding
hatched. Like every file a plugin writes, it goes in `<output>.out/` (`example.out/layout.svg` for
`-o example`), or in the directory `--plugin-out` names.

## Examples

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

Attributes reach a plugin in two ways. `.derives = {"layout"}` with `.derive` runs on each declaration marked
`[[soa::layout]]`: it gets a `DeriveIn`, the declaration as the compiler sees it (its fields with their names,
types, sizes and offsets), and writes C++ that goes right after it; `out.code_at(text, field.pos)` puts code,
and so its errors, at a field. `.attributes = {"tight", "fits"}` declares marks for the whole-program hooks:
`.check` gets the `Program` (every declaration of every file, after parsing) and reports errors and warnings
with `out.error(pos, "message")` and `out.note(pos, ...)`, and `.emit` gets the same and writes files with
`files.write("layout.svg", bytes)`. `.support` is C++ added once to each file that uses the plugin (`si::Q`,
`soa::Vector`); `.named_use = true` counts `si::...` as a use. `.explain` rewrites the compiler's errors about the
plugin's types in its own words.
