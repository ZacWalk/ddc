# The DOS target

`--target=dos` compiles C for 16-bit real-mode DOS into a `.COM` or small-model
MZ `.EXE` program, and [include/ddc.h](../include/ddc.h) does the same in
memory for a program that embeds ddc. The language is ddc's own, the same for
every target ([c23-conformance.md](./c23-conformance.md)); this document says
what the target adds to it, changes in it and refuses. How the backend works is
in [design.md](./design.md#the-dos-backend).

```powershell
& $ddc --target=dos hello.c -o hello.com
& $ddc --target=dos --format=exe main.c util.c -o program.exe
& $ddc --target=dos --cpu=386 -I include main.c util.c -o program.com
& $ddc --target=dos --map --stack=4096 program.c
& $ddc --target=dos --emit-ir program.c
```

- Every source is a translation unit, and ddc links them itself into one
  program, named after the first source with `.com` (or `.exe` with
  `--format=exe`) unless `-o` names it.
- `--format=com` (the default) writes a tiny-model `.COM`; `--format=exe`
  writes a small-model MZ `.EXE`. Without `--format`, an output named `*.exe`
  also selects `.EXE`.
- `--cpu=8086` (the default) uses only the 8086's instructions. `--cpu=386`
  adds those a 386 has in real mode - `SETcc`, `MOVZX` and `MOVSX`, near
  conditional branches, the two- and three-operand `IMUL`, shifts by a
  constant, `SHLD`/`SHRD` and pushes of an immediate - in still 16-bit code.
- `--stack` sets the bytes of stack, from 256 to 61440; 2048 unless given.
- `--map` lists the sizes, and each function kept with its address and size.
- `-D`, `-I`, `-O`, `--std`, the warning options and `--diagnostics=json` work
  as they do for Windows; `-c`, `-S`, `--direct-coff`, `--emit-ast`, `-msse2`
  and object files as inputs do not apply.

## The program

In the default tiny model (`.COM`), code, data and stack share one 64 KiB
segment, loaded at 100h. The file holds the startup, the code and the
initialised data; storage that starts zeroed and the stack lie above it and
take no room in the file. Code, data, zeroed storage and stack together have to
fit below FFF0h (`ddc.dos.image-too-large`).

In the small model (`--format=exe`, MZ `.EXE`), code has its own 64 KiB
segment (`CS`, from 0) and initialised data, zeroed storage and stack share a
separate 64 KiB segment (`DS = SS = ES`, starting at offset 2 so no valid
object address is ever zero). Both code and the data-plus-stack segment must
individually fit below FFF0h (`ddc.dos.image-too-large`). Because DOS
relocates `SS` on load from the MZ header's `initial_ss`, the executable needs
no relocation table entries.

The startup

1. sets `SP` (for `.COM`; DOS sets `SS:SP` from the MZ header for `.EXE`) and,
   for `.EXE`, points `DS` at `SS`;
2. shrinks the program's memory block to what the program keeps, with INT 21h
   AH=4Ah, so that a program it starts with AH=4Bh or an AH=48h allocation has
   somewhere to load;
3. points `ES` at `DS` (for `.EXE`), clears the direction flag, clears the
   zeroed storage if there is any, and saves the PSP segment if `__psp` is
   used;
4. calls `main` with no arguments - the command line is at offset 80h of the
   PSP segment (`__psp()`);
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
| `int __int21di(ax, bx, cx, dx, di)` | the same with DI (for example AH=56h rename, ES:DI) |
| `int __int10(ax, bx, cx, dx)` | INT 10h |
| `int __int13(ax, bx, cx, dx)`, `int __int13si(ax, bx, cx, dx, si)` | INT 13h |
| `int __int16(ax, bx, cx, dx)` | INT 16h, also recording the zero flag in `__zf` |
| `extern int __cf, __zf, __bx, __cx, __dx` | after an INT call, the carry flag (0 or 1), the zero flag (`__int16`), and what the service left in BX, CX and DX |
| `unsigned int __seg(void)` | the program's data segment (`DS`), for handing DOS a far pointer |
| `unsigned int __psp(void)` | the program's PSP segment (equals `__seg()` in a `.COM`, saved by startup in an `.EXE`) |
| `void __far_copy(dst_seg, dst_off, src_seg, src_off, count)` | copies `count` bytes between real-mode `seg:off` addresses (`REP MOVSW` + odd `MOVSB`) |
| `int __inb(port)`, `void __outb(port, value)` | reads or writes one byte on an x86 I/O port |
| `char *__args(last)` | the address of the arguments after the parameter `last` (`ddc.sema.invalid-args-builtin` for anything else) |

The INT builtins put SI, DI, DS and ES back, so a function may keep a value in
SI or DI across them and services that clobber DS or ES remain safe. The
runtime also holds the startup and the helpers that 32-bit division and
remainder, and 64-bit multiplication, division, remainder and shifts call;
32-bit multiplication and shifts and all addition, subtraction and logic are
inline. A routine the program never reaches is left out.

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
is `ddc.dos.undefined-symbol`. Only what the startup reaches is kept, laid out
for `.COM` or small-model `.EXE` as described [above](#the-program). An address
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
  warnings, `-O`, the processor, the `.COM`/`.EXE` format, the standard,
  `-fdefer` and the stack - and `emit_ir` returns the optimised IR instead of
  linking.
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
calls and variadic functions, register pressure, the builtins, small-model
`.EXE` builds, and two units linked together; `ddc_dos_map` also checks
`--map`. `tests/run_dos_libdos_tests.cmake` builds libdos's hello,
benchmark, file round trip and shell, and a program on its C library, with
ddc's driver and with libdos's `demu --cc`, which compiles through
`ddc::core`, and requires the same output and exit status. The unit tests
check instruction bytes, branch layout, the data model and the library.

The CTest tests `ddc_dos` and `ddc_dos_libdos` find `demu` in a sibling
checkout of libdos, or where `-DDDC_DEMU` points, and report themselves skipped
without it; they run on Windows and Linux alike.
