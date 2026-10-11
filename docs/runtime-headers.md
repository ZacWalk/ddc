# C runtime headers

For Windows, ddc supplies its own headers, built into `ddc.exe` so that it needs no files beside it. A quoted
`#include` is looked for beside the including file; both forms then try each `-I` directory in order, then the
supplied headers, and finally the name as given. A header found by `-I` therefore replaces the supplied one.

| Headers | What they declare |
| --- | --- |
| The C library's: `assert.h` to `time.h`, with `stdint.h`, `inttypes.h`, `stdarg.h` and `setjmp.h` | The C11 library, without `complex.h`, `fenv.h`, `locale.h`, `stdatomic.h`, `tgmath.h`, `threads.h`, `uchar.h`, `wchar.h` and `wctype.h` |
| `windows.h`, `dbghelp.h`, `crtdbg.h` | The parts of the SDK that ddc, vector-experiments and their tests use, not the whole |
| `emmintrin.h`, `tmmintrin.h`, `smmintrin.h`, `nmmintrin.h`, `immintrin.h`, `intrin.h` | The [intrinsics](#intrinsics) |

Any other name fails with `ddc.pp.include-not-found`, and a function the headers leave out can be declared by hand.
Structures, constants and signatures match Microsoft's, since programs link with Microsoft's libraries. `dbghelp.h`
links `dbghelp.lib` itself, with `#pragma comment(lib)`.

## Microsoft's headers

Pointing `-I` at Microsoft's headers does not work: they are written in Microsoft's C dialect, which ddc does not
implement - `__declspec`, SAL annotations such as `_In_`, `__int64`, `__forceinline`, `__pragma` and
calling-convention keywords such as `__cdecl`. Accepting them would mean implementing that dialect rather than C23
([strategy.md](./strategy.md#goals)). ddc does not define `_MSC_VER`; a program that chooses intrinsics by it can test
`__ddc__` as well.

## Intrinsics

The intrinsics are ordinary declarations that the compiler recognises by name and signature:

- **Vectors:** `__m128i`, `__m256i` and `__m512i`, with integer arithmetic, minimum and maximum, comparison, logic,
  unpacking, shuffles, `sad`, `set1`, loads, stores and conversions in the SSE2 to SSE4.1, AVX2 and AVX-512F/BW forms.
  There are no floating-point vectors (`xmmintrin.h`, `__m128`, `__m256d`), shifts or mask registers.
- **Others:** `_mm_crc32_*`, `__cpuid`, `__cpuidex`, `_xgetbv`, `_ReadWriteBarrier`, and the `_Interlocked` exchange,
  compare-exchange, exchange-add, increment and decrement functions for 32 bits, 64 bits and pointers.

As with MSVC, no option enables an instruction set, and the program checks the processor before it uses one. An
immediate operand must be a constant from 0 to 255 (`ddc.sema.intrinsic-immediate`). To add an intrinsic, add a row to
the table in `src/intrin.c`, its declaration to the header in `crt/`, and a line to `tests/exec/vector_intrinsics.c`.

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
| The supplied headers | `crt/`, compiled in by `cmake/embed_headers.cmake`; `src/crt.c`: `crt_header` |
| The intrinsics | `src/intrin.c`; `src/x64.c`; `src/x64_encode.c` |
| Their tests | `tests/exec/supplied_headers.c`, `tests/exec/vector_intrinsics.c` |
| The link line and the assembler | `src/driver.c`: `link_executable`, `assemble` |
| The recorded paths | `CMakeLists.txt`: `DDC_ML64_PATH`, `DDC_LINK_PATH`, `DDC_LIB_PATHS`; `src/ddc_config.h.in` |
| The DOS runtime | `src/dos_link.c`: `dos_runtime_build` |
| A DOS program on libdos's C library | `tests/dos/libdos/libc_tour.c`, `tests/run_dos_libdos_tests.cmake` |
