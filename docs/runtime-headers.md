# C runtime headers

ddc supplies no C library headers and has no built-in include path. A quoted `#include` is looked for beside the
including file; both forms then try each `-I` directory in order, and finally the name as given. So
`#include <stdio.h>` fails with `ddc.pp.include-not-found` unless an `-I` directory holds the header, and a program
declares the library functions it calls, as the programs in `tests/exec` do:

```c
int printf(const char *format, ...);
```

## Microsoft's headers

Pointing `-I` at Microsoft's headers does not help: they are written in Microsoft's C dialect, which ddc does not
implement - `__declspec`, SAL annotations such as `_In_`, `__int64`, `__forceinline`, `__pragma`, calling-convention
keywords such as `__cdecl`, and `#pragma pack`, which ddc ignores. Accepting them would mean implementing that dialect
rather than C23 ([strategy.md](./strategy.md#goals)).

## Linking the CRT

The driver links every Windows executable with Microsoft's `link.exe` against the static CRT; there is no option to
link the DLL CRT:

```
/nologo /incremental:no /subsystem:console
/defaultlib:libcmt /defaultlib:libucrt /defaultlib:libvcruntime
/defaultlib:kernel32 /defaultlib:legacy_stdio_definitions
```

`legacy_stdio_definitions` supplies the out-of-line `printf` and `scanf` functions that a hand-written declaration
calls.

When CMake configures ddc with MSVC it records, in `generated/ddc_config.h`, the `ml64` and `link` beside the C
compiler and the library directories: the compiler's own and those in `LIB`. The driver passes each directory as a
`/LIBPATH`, and runs `ml64.exe` and `link.exe` from the `PATH` when CMake found neither.

## DOS

A program built with `--target=dos` links no C library, only ddc's own runtime - the startup, the INT builtins and the
arithmetic helpers ([dos.md](./dos.md#builtins-and-the-runtime)) - and everything else the program defines itself or
takes from source. libdos's C library is such a source: `dos/lib/libc.c`, which a program includes once, with
declarations in `dos/include`. With those two directories given to `-I`, a program that includes it builds and runs in
libdos's emulator ([dos.md](./dos.md#tests)).

## Where this lives

| What | Where |
| --- | --- |
| Include lookup | `src/pp.c`: `handle_include`, `include_name` |
| The link line and the assembler | `src/driver.c`: `link_executable`, `assemble` |
| The recorded paths | `CMakeLists.txt`: `DDC_ML64_PATH`, `DDC_LINK_PATH`, `DDC_LIB_PATHS`; `src/ddc_config.h.in` |
| The DOS runtime | `src/dos_link.c`: `dos_runtime_build` |
| A DOS program on libdos's C library | `tests/dos/libdos/libc_tour.c`, `tests/run_dos_libdos_tests.cmake` |
