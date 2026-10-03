# C runtime headers

## The problem

ddc has no preprocessor today, so `tests/exec` programs forward-declare
everything they use:

```c
int printf(const char *format, ...);
```

The moment `#include <stdio.h>` works, ddc stops parsing its own test files and
starts parsing **Microsoft's headers**. Those require, at minimum:

- `__declspec(dllimport)` and other `__declspec` attributes
- SAL annotations (`_In_`, `_Out_opt_`, `_Printf_format_string_`, …)
- `__int64`, `__inline`, `__forceinline`, `__pragma`
- `#pragma` directives including `pack`, `push_macro`, `warning`
- vector and legacy calling-convention keywords (`__cdecl`, `__stdcall`,
  `__vectorcall`)
- deeply nested conditional compilation across CRT version macros

Implementing that surface means implementing **Microsoft's C dialect**, not C23.
It is a large, permanently-moving target, and it produces no conformance benefit.

## The decision

> **Ship ddc's own headers.** Declare the C library surface against the stable
> UCRT ABI rather than parsing Microsoft's headers.

### Why this works

The approach is already validated at small scale. `tests/exec` programs declare
`printf` by hand and link successfully, because `driver.c` links:

```
/defaultlib:libcmt /defaultlib:libucrt /defaultlib:libvcruntime
/defaultlib:kernel32 /defaultlib:legacy_stdio_definitions
```

`legacy_stdio_definitions` is the key entry. In current UCRT headers the
`printf` family is defined as inline wrappers over
`__stdio_common_vfprintf`, so a plain `printf` symbol would not otherwise
resolve. That library provides the real out-of-line symbols, which is exactly
what hand-written declarations need. **The linking strategy for this plan is
already in place and proven.**

### Why it is strategically better

Parsing Microsoft's headers gets ddc *Microsoft's C dialect*. Writing our own
gets ddc *C23* — including `<stdbit.h>` and `<stdckdint.h>`, which the incumbent
Windows toolchain does not provide. The header set is where a large part of the
C23 conformance claim is actually won.

It is also fully under our control, versioned with the compiler, and small
enough to audit.

## Scope

Roughly 30 headers, a few thousand lines. Split by dependency:

### Freestanding (no CRT linkage, implement first)

These require no library symbols and unblock a great deal of code:

`<stddef.h>`, `<stdint.h>`, `<stdbool.h>`, `<limits.h>`, `<stdalign.h>`,
`<stdnoreturn.h>`, `<iso646.h>`, `<stdarg.h>`, `<float.h>`

`<stdarg.h>` is the notable one: `va_list` on Windows x64 is `char *`, and
`va_start`/`va_arg` need compiler support rather than pure macros. ddc already
handles variadic calls, so this is mostly about exposing existing machinery.

### Hosted, C23 additions (the differentiator)

`<stdbit.h>` and `<stdckdint.h>`. Both are type-generic and therefore blocked on
`_Generic`. `<stdckdint.h>`'s `ckd_add`/`ckd_sub`/`ckd_mul` also want overflow
detection, which the backend can provide efficiently from the flags the hardware
already sets — a good fit for ddc's IR.

### Hosted, mapping to UCRT

`<stdio.h>`, `<stdlib.h>`, `<string.h>`, `<math.h>`, `<time.h>`, `<ctype.h>`,
`<errno.h>`, `<assert.h>`, `<inttypes.h>`, `<signal.h>`, `<setjmp.h>`,
`<locale.h>`, `<wchar.h>`, `<wctype.h>`, `<uchar.h>`, `<fenv.h>`,
`<stdatomic.h>`, `<threads.h>`

Notes on the awkward ones:

| Header | Issue |
| --- | --- |
| `<setjmp.h>` | Requires unwind-correct `setjmp`/`longjmp`. ddc emits `.pdata`/`.xdata` already, but this needs deliberate testing |
| `<stdatomic.h>` | Needs atomic codegen support in the IR and both backends. Defer until there is a reason |
| `<threads.h>` | C11 threads over Win32. Low priority |
| `<fenv.h>` | Needs floating-point environment access and correct optimiser behaviour around it |
| `<math.h>` | Mostly straight UCRT declarations; watch for functions UCRT provides only as inline |
| `<stdio.h>` | `%b`/`%B` conversions are C23 and UCRT will not implement them; needs a shim or our own formatter |

## Implementation notes

1. **Headers live in `include/` and are found by a built-in search path**
   recorded in the generated configuration header from
   [`src/ddc_config.h.in`](../src/ddc_config.h.in), the same mechanism already
   used for library paths.
2. **`-nostdinc` and `-I` control** the search path for users who want
   Microsoft's headers anyway. That path is unsupported but should not be
   actively blocked.
3. **A header conformance test suite.** Each header gets a test that includes it
   alone (checking self-sufficiency), and a test that exercises the declarations
   it provides. This is mechanical and worth automating.
4. **UCRT name mapping.** Several C-standard names live under `_`-prefixed
   spellings in UCRT (for example `strdup` / `_strdup`). The header layer is the
   right place to bridge that, and it is invisible to user code.
5. **Static CRT only, initially.** `driver.c` links `libcmt`/`libucrt`. Dynamic
   CRT linkage would require `__declspec(dllimport)` support and can wait.

## Sequencing

Owned by [todo.md](./todo.md#phase-5--preprocessor-and-headers).
Freestanding headers come first — they do not depend on the preprocessor's
maturity — then the common hosted headers, then `_Generic` unlocks the two C23
headers that constitute the visible conformance win.
