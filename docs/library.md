# Extra library features

These come with ftlc's library and are not standard: code that uses them will not compile elsewhere.

## Print anything: `<ftl/debug.h>`

```cpp
#include <ftl/debug.h>
#include <map>
#include <print>
#include <string>

struct Point { int x, y; };

int main() {
    std::map<std::string, Point> m{{"a", {1, 2}}};
    std::println("{}", ftl::debug(m));      // {"a": Point { x: 1, y: 2 }}
    int n = ftl::dump(6 * 7);               // prints the value to stderr and returns it
    return n == 42 ? 0 : 1;
}
```

`ftl::debug` needs nothing from your types: it sees their members by itself, private ones too. `ftl::debug_string(x)`
gives the text as a `std::string`.

## SHA-256: `<ftl/sha256.h>`

```cpp
#include <ftl/sha256.h>
#include <print>

int main() {
    std::println("{}", ftl::sha256_hex("abc"));     // ba7816bf...f20015ad
}
```

`ftl::sha256` gives the 32 bytes. For data that arrives in pieces, call `update` on an `ftl::sha256_state` as often as
needed and then `finish`.

## Small random engines: `<random>`

`ftl::pcg32` and `ftl::pcg64` are fast generators with 8 bytes of state. Use them wherever a standard engine goes:

```cpp
#include <print>
#include <random>

int main() {
    ftl::pcg32 rng(42);
    std::uniform_int_distribution<int> die(1, 6);
    std::println("{}", die(rng));
}
```

## `std::string::remove_prefix` and `remove_suffix`

They drop characters from the start or the end, as the ones of `std::string_view` do.
