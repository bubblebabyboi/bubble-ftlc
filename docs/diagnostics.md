# Errors, warnings and fixes

## Reading one

```
t.c:3:5: error: use of undeclared identifier 'prinft'
  3 │     prinft("%d\n", 42);
    │     ^^^^^^ did you mean 'printf'?

1 error; ftlc --fix fixes 1
```

The first line has GCC's shape, `file:line:column: error: message`, so editors understand it. A warning also ends with
its name in brackets, such as `[-Wunused-variable]`.

## Letting it fix the code

```sh
ftlc --fix-dry-run t.c     # show the fixes as a diff
ftlc --fix t.c             # make them
```

Only fixes the compiler is sure about are made. `--fix` edits your files and builds nothing.

## Choosing warnings

| Option | Warnings |
|---|---|
| (none) | likely bugs |
| `-Wall` | more of them |
| `-Wextra` | unused parameters, and signed-unsigned comparisons in C |
| `-Wperf` | slow code: a map searched twice, a call that could not be inlined |
| `-Winclude` | headers included but not used, or used but not included |
| `-Weverything` | all but `-Wperf` and `-Winclude` |

`ftlc help warnings` lists every name. `-Wno-<name>` turns one off, `-Werror=<name>` makes one an error, and
`#pragma GCC diagnostic` works in the source.

Several common C++ mistakes are found without any option: a view or reference that outlives its object (`dangling`), a
variable used after a move (`use-after-move`), a container changed while it is being iterated
(`iterator-invalidation`), a lock that is created and dropped on one line (`unused-raii`).

## For tools

`--diagnostics-format=json` prints one JSON object per line on standard error, with `severity`, `file`, `line`, `col`,
`message` and `fixits`.

| Exit code | Meaning |
|---|---|
| 0 | success, perhaps with warnings |
| 1 | errors in the code |
| 2 | a wrong command line |
| 4 | a bug in the compiler |

`ftlc run` returns the program's own exit code.
