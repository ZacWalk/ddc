# C runtime headers

ddc supplies no C library headers and has no built-in include path. A quoted
`#include` is looked for beside the including file; both forms then try each
`-I` directory in order, and finally the name as given. So
`#include <stdio.h>` fails with `ddc.pp.include-not-found` unless an `-I`
directory holds the header, and a program declares the library functions it
calls, as the programs in `tests/exec` do:

```c
int printf(const char *format, ...);
```

## Microsoft's headers

Pointing `-I` at Microsoft's headers does not help: they are written in
Microsoft's C dialect, which ddc does not implement - `__declspec`, SAL
annotations such as `_In_`, `__int64`, `__forceinline`, `__pragma`,
calling-convention keywords such as `__cdecl`, and `#pragma pack`, which ddc
ignores. Accepting them would mean implementing that dialect rather than C23,
which is why ddc's goal is headers of its own, declared against the UCRT ABI
([strategy.md](./strategy.md#goals)).

## Linking the CRT

The driver links every Windows executable with Microsoft's `link.exe` against
the static CRT; there is no option to link the DLL CRT:

```
/defaultlib:libcmt /defaultlib:libucrt /defaultlib:libvcruntime
/defaultlib:kernel32 /defaultlib:legacy_stdio_definitions
```

`legacy_stdio_definitions` is what lets a hand-written `printf` declaration
link: the UCRT headers define the `printf` family as inline wrappers over
`__stdio_common_vfprintf`, so out-of-line `printf` symbols exist only in that
library.

Library behaviour is the UCRT's; its `printf` does not implement C23's `%b` and
`%B` conversions.

## DOS

A program built with `--target=dos` links no C library, only ddc's own
runtime - the startup, the INT builtins and the arithmetic helpers
([dos.md](./dos.md#builtins-and-the-runtime)) - and everything else the program
defines itself or takes from source. libdos's C library is such a source:
`dos/lib/libc.c`, which a program includes once, with declarations in
`dos/include`. With those two directories given to `-I`, a program that
includes it builds and runs in libdos's emulator ([dos.md](./dos.md#tests)).
