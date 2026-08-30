# The DOS target

`--target=dos` compiles C for 16-bit real-mode DOS into a `.COM` program, and
[include/ddc.h](../include/ddc.h) does the same in memory for a program that
embeds ddc. The language is ddc's own, the same for every target
([c23-conformance.md](./c23-conformance.md)); this document says what the
target adds to it, changes in it and refuses. How the backend works is in
[design.md](./design.md#the-dos-backend).

```powershell
& $ddc --target=dos hello.c -o hello.com
& $ddc --target=dos --cpu=386 -I include main.c util.c -o program.com
& $ddc --target=dos --map --stack=4096 program.c
& $ddc --target=dos --emit-ir program.c
```

- Every source is a translation unit, and ddc links them itself into one
  program, named after the first source unless `-o` names it.
- `--cpu=8086` (the default) uses only the 8086's instructions. `--cpu=386`
  adds those a 386 has in real mode - `SETcc`, `MOVZX` and `MOVSX`, near
  conditional branches, the two- and three-operand `IMUL`, shifts by a
  constant, `SHLD`/`SHRD` and pushes of an immediate - in still 16-bit code.
- `--stack` sets the bytes of stack, from 256 to 61440; 2048 unless given.
- `--map` lists the sizes, and each function kept with its address and size.
- `-D`, `-I`, `-O`, `--std`, the warning options and `--diagnostics=json` work
  as they do for Windows; `-c`, `-S`, `--direct-coff`, `--emit-ast` and object
  files as inputs do not apply.

## The program

A program is the tiny model: code, data and stack share one 64 KiB segment,
loaded at 100h. The file holds the startup, the code and the initialised data;
storage that starts zeroed and the stack lie above it and take no room in the
file. Code, data, zeroed storage and stack together have to fit below FFF0h
(`ddc.dos.image-too-large`).

The startup

1. points SP at the top of the stack;
2. shrinks the program's memory block to what the program keeps, with INT 21h
   AH=4Ah, so that a program it starts with AH=4Bh has somewhere to load;
3. clears the direction flag, and clears the zeroed storage if there is any;
4. calls `main` with no arguments - the command line is in the PSP, at 80h;
5. exits with INT 21h AH=4Ch, `main`'s return value the exit code.

## Data model

| Type | Size | Notes |
| --- | --- | --- |
| `char` | 1 | signed |
| `short`, `int` | 2 | |
| `long` | 4 | |
| `long long` | 8 | |
| pointers | 2 | near: an offset in the program's segment |
| `size_t`, `ptrdiff_t` | 2 | `unsigned int` and `int` |
| `float`, `double` | - | refused at run time; see [below](#floating-point) |

Nothing is aligned beyond a word, and a structure's members are packed to the
byte, as `-zp1` packs them, so `struct { char c; int i; }` takes three bytes;
`alignas` raises a member's alignment up to 2 (`ddc.limit.over-alignment`
beyond). The usual conversions follow from the sizes: `unsigned short`
promotes to `unsigned int`, a decimal constant too big for `int` is a `long`,
and `0x8000` is an `unsigned int`.

## Calling convention

- Arguments are pushed right to left, each as whole words: one for `char`,
  `int` and a pointer, two for `long` (the low word at the lower address) and
  four for `long long`. The caller removes them.
- `char`, `int` and pointers come back in AX, `long` in DX:AX, and `long long`
  in DX:CX:BX:AX, AX holding the lowest word.
- A function keeps BP, SI, DI, DS, ES and SS, and leaves the direction flag
  clear; AX, BX, CX, DX and the flags are the caller's to lose. BP frames the
  function, its first argument at [BP+4].
- A variadic function finds the arguments after its last named one through the
  `__args` builtin, so libdos's `<stdarg.h>` works unchanged:
  `va_start(ap, last)` is `ap = __args(last)`, and `va_arg` steps `ap` on by
  the size of the type.

Structures and unions are not passed or returned by value, on any target
(`ddc.limit.aggregate-argument`, `ddc.limit.aggregate-return`).

## Builtins and the runtime

ddc supplies no C library ([runtime-headers.md](./runtime-headers.md)). Every
DOS translation unit has these declared:

| Builtin | What it does |
| --- | --- |
| `int __int21(ax, bx, cx, dx)` | INT 21h with those registers, returning AX |
| `int __int21si(ax, bx, cx, dx, si)` | the same with SI |
| `int __int10(ax, bx, cx, dx)` | INT 10h |
| `int __int13(ax, bx, cx, dx)`, `int __int13si(ax, bx, cx, dx, si)` | INT 13h |
| `extern int __cf, __bx, __cx, __dx` | after any of those, the carry flag (0 or 1) and the registers the service left |
| `unsigned int __seg(void)` | the program's segment, for handing DOS a far pointer |
| `char *__args(last)` | the address of the arguments after the parameter `last` (`ddc.sema.invalid-args-builtin` for anything else) |

The INT builtins put SI, DI and ES back, so a function may keep a value in SI
or DI across them. The runtime also holds the startup and the helpers that
32-bit division and remainder, and 64-bit multiplication, division, remainder
and shifts call; 32-bit multiplication and shifts and all addition, subtraction
and logic are inline. A routine the program never reaches is left out.

`__far`, `__near`, `__huge`, `__interrupt` and `__cdecl`, and their
one-underscore forms, are accepted and mean nothing; `__attribute__(...)`
disappears. `__DOS__`, `_M_I86` and `__LIBDOS__` are defined as 1, alongside
`__ddc__`; `_WIN32`, `_WIN64` and `__x86_64__` are not.

## Floating point

There is no floating point at run time: an expression that would compute in
`float` or `double` is `ddc.limit.floating-point`. A floating constant
expression converted to an integer is folded where it is written, so
`(int32_t)(1.02*FRACUNIT)` works in a function as in an initialiser.

## Linking

ddc links each translation unit's object with the runtime in memory
([how](./design.md#the-dos-backend)). An external name means the same thing in
every unit and a `static` one stays in its own; two units defining a name are
`ddc.dos.duplicate-symbol`, and a name the program reaches that nothing defines
is `ddc.dos.undefined-symbol`. Only what the startup reaches is kept: the
startup first at 100h, then the code, then the initialised data. An address
stored in data narrower than a word is `ddc.dos.invalid-relocation`.

## The library

[include/ddc.h](../include/ddc.h) declares it, and the CMake target `ddc::core`
(`ddc_core`, the static library the `ddc` executable is built on) provides it:

```c
void ddc_dos_options_init(DdcDosOptions *options);
int ddc_dos_compile(const char *const *sources, int source_count, DdcSources *files,
                    const DdcDosOptions *options, DdcDosResult *result);
void ddc_dos_result_free(DdcDosResult *result);
```

- It opens no files and starts no processes. Every source - the translation
  units and what they `#include` - comes through `files->load`, which the
  caller implements, and the image and the diagnostics come back in the result,
  the diagnostics both as ddc prints them and as JSON.
- An `#include` is looked for beside the including file, then in each include
  directory, joined with `/`, then as written; a file is the same file for
  `#pragma once` whatever its case or slashes.
- The options carry what the command line does - include directories, defines,
  warnings, `-O`, the processor, the standard, the stack - and `emit_ir`
  returns the optimised IR instead of linking.
- A process may compile any number of times, one compilation at a time.

Another CMake project takes it with `add_subdirectory` or `FetchContent`, with
MSVC on Windows or GCC on Linux, and links `ddc::core`; built that way, ddc
leaves that project's output directories, runtime library and tests alone, and
builds its `ddc` executable only when asked.

## libdos

libdos's C - its shell, benchmark and C library - is built with ddc, and
libdos's emulator `demu` compiles through ddc's library (`demu --cc`). Its
`<stdbool.h>` makes `bool` an `int`: under `--std=c23`, the default, `bool`,
`true` and `false` are keywords, but a macro may still take their names. Code
written for DOS compilers that bend C should expect C here: `long long` is 64
bits; constant expressions are evaluated at their type's width, so
`(unsigned short)65535 + 1` is 0; a `switch` compares every bit of its operand;
a `static` name is private to its unit; a call is checked against its
prototype; and nothing is inlined across functions.

## Tests

`tests/dos` holds programs that check their own results, compiled at `-O0` and
`-O2` for both processors and run in libdos's emulator `demu`, on its strict
8086 and on its 386: arithmetic at every width, generated with every expected
value worked out under this data model, conversions, control flow, memory,
calls and variadic functions, register pressure, the builtins, and two units
linked together. `tests/run_dos_libdos_tests.cmake` builds libdos's hello,
benchmark, file round trip and shell, and a program on its C library, with
ddc's driver and with libdos's `demu --cc`, which compiles through
`ddc::core`, and requires the same output and exit status. The unit tests
check instruction bytes, branch layout, the data model and the library.

The CTest tests `ddc_dos` and `ddc_dos_libdos` find `demu` in a sibling
checkout of libdos, or where `-DDDC_DEMU` points, and report themselves skipped
without it; they run on Windows and Linux alike.
