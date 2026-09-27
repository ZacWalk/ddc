# The DOS target

`--target=dos` compiles C for 16-bit real-mode DOS into a `.COM` or small-model MZ `.EXE` program, and
[include/ddc.h](../include/ddc.h) does the same in memory for a program that embeds ddc. The language is ddc's own, the
same for every target ([c23-conformance.md](c23-conformance.md)); this document says what the target adds to it,
changes in it and refuses. How the backend works is in [design.md](design.md#the-dos-backend).

```powershell
.\dd.ps1 run --target=dos .\examples\hello.c -o hello.com
.\dd.ps1 run --target=dos --format=exe main.c util.c -o program.exe
.\dd.ps1 run --target=dos --cpu=386 -I include main.c util.c -o program.com
.\dd.ps1 run --target=dos --map --stack=4096 program.c
.\dd.ps1 run --target=dos --emit-ir program.c
```

- Every source is a translation unit, and ddc links them itself into one program, named after the first source with
  `.com` (or `.exe` with `--format=exe`) unless `-o` names it.
- `--format=com` (the default) writes a tiny-model `.COM`; `--format=exe` writes a small-model MZ `.EXE`. Without
  `--format`, an output named `*.exe` also selects `.EXE`.
- `--cpu=8086` (the default) uses only the 8086's instructions. `--cpu=386` adds those a 386 has in real mode -
  `SETcc`, `MOVZX` and `MOVSX`, near conditional branches, the two- and three-operand `IMUL`, shifts by a constant,
  `SHLD`/`SHRD` and pushes of an immediate - in code that stays 16-bit.
- `--stack` sets the bytes of stack, from 256 to 61440; 2048 unless given.
- `--map` lists the sizes, and each function kept with its address and size.
- `-D`, `-I`, `-O`, `--std`, `-fdefer`, the warning options and `--diagnostics=json` work as they do for Windows; `-c`,
  `-S`, `--direct-coff`, `--emit-ast`, `-msse2`, `--opt-stats` and object files as inputs are refused (exit status 2).

## The program

In the default tiny model (`.COM`), code, data and stack share one 64 KiB segment, loaded at 100h. The file holds the
startup, the code and the initialised data; storage that starts zeroed and the stack lie above it and take no room in
the file. Code, data, zeroed storage and stack together must end by FFF0h (`ddc.dos.image-too-large`).

In the small model (`--format=exe`, MZ `.EXE`), code has its own 64 KiB segment (`CS`, from 0), and initialised data,
zeroed storage and stack share another (`DS = SS = ES`, from offset 2, so no valid object address is zero). Each of the
two must end by FFF0h (`ddc.dos.image-too-large`). The header gives `SS` relative to the load segment, which DOS adds on
loading, so the executable has no relocation entries.

The startup:

1. In a `.COM`, sets `SP`; in an `.EXE`, where DOS sets `SS:SP` from the header and `ES` holds the PSP segment, points
   `DS` at `SS` and, when `__psp` is used, pushes `ES`.
2. Shrinks the program's memory block to what the program keeps, with INT 21h AH=4Ah, so that memory is left for a
   program it starts (AH=4Bh) or allocates (AH=48h).
3. In an `.EXE`, points `ES` at `DS`. Clears the direction flag, and the zeroed storage when there is any.
4. In an `.EXE` that uses `__psp`, pops the PSP segment into its variable.
5. Calls `main` with no arguments; the command line is at offset 80h of the PSP segment (`__psp()`).
6. Exits with INT 21h AH=4Ch, the low byte of `main`'s return value the exit code.

## Data model

| Type | Size | Notes |
| --- | --- | --- |
| `char` | 1 | signed |
| `short`, `int` | 2 | |
| `long` | 4 | |
| `long long` | 8 | |
| pointers | 2 | near: an offset into the data segment, or the code segment for a function |
| `size_t`, `ptrdiff_t` | 2 | `unsigned int` and `int` |
| `float`, `double` | - | refused at run time; see [below](#floating-point) |

Nothing is aligned beyond a word, and a structure's members are packed to the byte, so `struct { char c; int i; }`
takes three bytes; `alignas` raises a member's alignment up to 2 (`ddc.limit.over-alignment` beyond). The usual
conversions follow from the sizes: `unsigned short` promotes to `unsigned int`, a decimal constant too big for `int` is
a `long`, and `0x8000` is an `unsigned int`. Constant operations are checked at these sizes, so `1 << 15` and
`(int)-32768 / -1` are faults, while `-32768 / -1` is a `long` quotient, and `'RIFF'` is a warning that keeps `0x4646`
([constant operations](c23-conformance.md#constant-operations), [character constants](c23-conformance.md#character-constants-and-literals)).
A shift by a count held in a variable is the processor's: an 8086 does not mask `CL`, where a 186 or later masks it to
5 bits, and ddc relies on neither.

## Calling convention

- Arguments are pushed right to left, each as whole words: one for `char`, `int` and a pointer, two for `long` (the low
  word at the lower address) and four for `long long`. The caller removes them.
- `char`, `int` and pointers come back in AX, `long` in DX:AX, and `long long` in DX:CX:BX:AX, AX holding the lowest
  word.
- A function keeps BP, SI, DI, DS, ES and SS, and leaves the direction flag clear; AX, BX, CX, DX and the flags are the
  caller's to lose. A function that reads an argument or keeps anything in its frame sets up BP, its first argument at
  [BP+4]; one that does neither leaves BP alone.
- A variadic function finds the arguments after its last named one through the `__args` builtin, so libdos's
  `<stdarg.h>` works unchanged: `va_start(ap, last)` is `ap = __args(last)`, and `va_arg` steps `ap` on by the size of
  the type.

Structures and unions are not passed or returned by value, on any target (`ddc.limit.aggregate-argument`,
`ddc.limit.aggregate-return`). ddc inlines no call on this target, so every call keeps this convention.

## Builtins and the runtime

ddc supplies no C library ([runtime-headers.md](runtime-headers.md)). Every DOS translation unit has these declared:

| Builtin | What it does |
| --- | --- |
| `__int21(ax, bx, cx, dx)` | INT 21h with those registers, returning AX |
| `__int21si(ax, bx, cx, dx, si)` | the same with SI |
| `__int21di(ax, bx, cx, dx, di)` | the same with DI (for example AH=56h rename, ES:DI) |
| `__int10(ax, bx, cx, dx)` | INT 10h |
| `__int13(ax, bx, cx, dx)`, `__int13si(ax, bx, cx, dx, si)` | INT 13h |
| `__int16(ax, bx, cx, dx)` | INT 16h, also recording the zero flag in `__zf` |
| `__cf`, `__bx`, `__cx`, `__dx` | after an INT builtin, the carry flag (0 or 1) and the service's BX, CX and DX |
| `__seg()` | the program's data segment (`DS`), for handing DOS a far pointer |
| `__psp()` | the program's PSP segment: `__seg()` in a `.COM`, saved by the startup in an `.EXE` |
| `__far_copy(dst_seg, dst_off, src_seg, src_off, count)` | copies `count` bytes between real-mode `seg:off` pairs |
| `__inb(port)`, `__outb(port, value)` | reads or writes one byte on an x86 I/O port |
| `__args(last)` | a `char *` to the arguments after `last`, a parameter of the enclosing function |

`__args` refuses anything but a parameter (`ddc.sema.invalid-args-builtin`). The INT builtins put SI, DI, DS and ES
back, so a function may keep a value in SI or DI across them, and services that clobber DS or ES stay safe. The runtime
also holds the startup and the helpers that 32-bit division and remainder, and 64-bit multiplication, division,
remainder and shifts, call; 32-bit multiplication and shifts and all addition, subtraction and logic are inline. A
routine the program never reaches is left out.

`__far`, `__near`, `__huge`, `__interrupt` and `__cdecl`, and their one-underscore forms, are accepted and mean
nothing; `__attribute__(...)` disappears. `__DOS__`, `_M_I86` and `__LIBDOS__` are defined as 1, alongside `__ddc__`;
`_WIN32`, `_WIN64` and `__x86_64__` are not.

## Floating point

There is no floating point at run time: an expression that would compute in `float` or `double` is
`ddc.limit.floating-point`. A floating constant expression converted to an integer is folded where it is written, so
`(long)(1.02 * 65536)` works in a function as in an initialiser.

## Linking

ddc links each translation unit's object with the runtime in memory ([how](design.md#the-dos-backend)). An external
name means the same thing in every unit and a `static` one stays in its own; two units defining a name are
`ddc.dos.duplicate-symbol`, and a name the program reaches that nothing defines is `ddc.dos.undefined-symbol`. Only what
the startup reaches is kept, laid out for `.COM` or small-model `.EXE` as described [above](#the-program). An address
stored in data narrower than a word is `ddc.dos.invalid-relocation`.

## The library

[include/ddc.h](../include/ddc.h) declares it and documents each type and status; the CMake target `ddc::core`
(`ddc_core`, the static library the `ddc` executable is built on) provides it. Its interface speaks `dd.h`'s
vocabulary ([dd-h.md](../../dd/docs/dd-h.md#what-it-holds)): text and bytes as `dd_string` and `dd_view_u8`, memory as
a `dd_allocator`, and a failure as a `dd_status` with a `dd_error`.

- `ddc_dos_options_init` fills a `ddc_dos_options` with the defaults, `ddc_dos_compile` compiles and links, and
  `ddc_dos_result_free` gives the result back.
- It opens no files and starts no processes. Every source - the translation units and what they `#include` - comes
  through the caller's `ddc_sources` loader, which returns `DD_OK` with the file's bytes or `DD_NOT_FOUND`; any other
  status stops the compilation and is returned with the loader's words. The loader receives each path exactly as
  spelled.
- An `#include "name"` is looked for beside the including file, then in each include directory, joined with `/`, then
  as written; `<name>` skips the first of those. For `#pragma once`, ASCII case, slash direction, redundant separators
  and `.` path components do not change a file's identity.
- The options carry what the command line does - include directories, defines, warnings, `-O`, the processor, the
  `.COM`/`.EXE` format, the standard, `-fdefer` and the stack - and `emit_ir` returns the optimised IR instead of
  linking.
- The result is one block from the caller's allocator ([packed blocks](../../dd/docs/memory.md#packed-blocks)): the
  image, the functions kept, and the diagnostics, both as ddc prints them and as JSON. ddc's working memory during the
  call is its own, freed before the call returns ([design.md](design.md#data)).
- It returns `DD_OK` when the program built, `DD_MALFORMED` when it has errors, the first of them in the `dd_error`,
  `DD_NOT_FOUND` when a translation unit is not among the sources, `DD_INVALID_ARGUMENT` for no units, a malformed
  argument or a recursive call, and `DD_NO_MEMORY` when memory ran out; whenever a result could be made it is
  returned, to be freed, whatever the status.
- A process may compile any number of times, but callers serialise their calls and never compile from inside a loader
  or allocator callback.

Another CMake project takes it with `add_subdirectory` or `FetchContent` and links `ddc::core`; built that way, ddc
leaves that project's output directories, runtime library and tests alone, and builds its `ddc` executable only when
asked.

## libdos

libdos builds its DOS test programs and its xtree example with the `ddc` executable, and its emulator `demu` links
`ddc::core` to compile C itself (`demu --cc`); ddc's own tests build libdos's shell, benchmark and C library
([below](#tests)). libdos's `<stdbool.h>` makes `bool` an `int`: under `--std=c23`, the default, `bool`, `true` and
`false` are keywords, but a macro may still take their names. Code written for DOS compilers that bend C should expect
C here: `long long` is 64 bits; constant expressions are evaluated at their type's width, so
`(unsigned short)65535 + 1` is 0; a `switch` compares every bit of its operand; a `static` name is private to its unit;
and a call is checked against its prototype.

## Tests

- `tests/dos` holds programs that check their own results, each compiled at `-O0` and `-O2` for both processors and
  run in libdos's emulator `demu`, on its strict 8086 and on its 386: arithmetic at every width and conversions,
  generated with every expected value worked out under this data model, control flow, memory, calls and variadic
  functions, register pressure, the builtins, small-model `.EXE` builds, and two units linked together.
- `tests/run_dos_libdos_tests.cmake` builds libdos's hello, benchmark, file round trip and shell, and a program on its
  C library, with ddc's driver and with `demu --cc`, which compiles through `ddc::core`, and requires the same output
  and exit status.
- `ddc_dos_driver` checks the driver's refusals, that it never overwrites an input, and that a failed compile leaves
  the previous output and no temporary files; `ddc_dos_map` checks `--map`.
- The unit tests (`tests/unit/dos_tests.c`) check instruction bytes, branch layout, the data model and the library.

The CTest tests `ddc_dos` and `ddc_dos_libdos` find `demu` in a sibling checkout of libdos, or where `-DDDC_DEMU`
points, and report themselves skipped without it; they run on Windows and Linux alike. `-DDDC_REQUIRE_DEMU=ON` makes
missing test prerequisites a failure. CI has no `demu` and skips both tests, so run them before pushing a change to the
DOS target.

## Where this lives

| Part | File | Symbols |
| --- | --- | --- |
| The command line | `src/main.c`, `src/driver.c` | `driver_run_dos` |
| The library | `include/ddc.h`, `src/api.c` | `ddc_dos_options_init`, `ddc_dos_compile`, `ddc_dos_result_free` |
| The data model | `src/target.c`, `src/type.c` | `target_select`, `types_init`, `type_finish_record` |
| Builtins, keywords and macros | `src/pp.c`, `src/parse.c` | `dos_prelude`, `define_target`, `parse_args_builtin` |
| Floating point and aggregates | `src/lower.c` | `refuse_floating` |
| Code generation | `src/i86.c`, `src/i86_encode.c` | `i86_generate`, `emit_call` |
| Runtime and startup | `src/dos_link.c` | `dos_runtime_build`, `assemble_startup`, `assemble_exe_startup` |
| Linking and the images | `src/dos_link.c` | `dos_link` |
| Program tests | `tests/dos`, `tests/run_dos_tests.cmake` | `ddc_dos` |
| libdos's programs | `tests/run_dos_libdos_tests.cmake` | `ddc_dos_libdos` |
| Driver tests | `tests/dos_driver_tests.cmake`, `CMakeLists.txt` | `ddc_dos_driver`, `ddc_dos_map` |
| Unit tests | `tests/unit/dos_tests.c` | `run_dos_tests`, `library_tests` |
