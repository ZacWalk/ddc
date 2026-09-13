# ddc

[![Build and test](https://github.com/ZacWalk/ddc/actions/workflows/ci.yml/badge.svg)](https://github.com/ZacWalk/ddc/actions/workflows/ci.yml)

An optimising C compiler, written in C, that produces native Windows x86-64
executables. It is written in C so that it can eventually compile itself.

The goal is not to reimplement GCC or Clang. Production compilers are built as a
pipeline of greedy, destructive passes because compile time matters more to them
than optimality. ddc explores what is recoverable by treating code generation as
a search problem instead.

## What works

Enough C for real programs: structs, unions, enums, typedefs, arrays, pointers,
function pointers and nested declarators; the full expression grammar with C
conversion rules; every statement form including `switch` fall-through and
`goto`; nested initialisers, designated initialisers, compound literals,
`_Generic` and `static` at file and function scope; `float` and
`double`; and the Windows x64 ABI, so `printf` and the rest of the CRT work.

A C preprocessor: object-like and function-like macros, `#` stringification,
`##` pasting, variadic macros with `__VA_ARGS__` and `__VA_OPT__`, the full
conditional family including `#elifdef`, `#include` with `-I` search paths, and
`#error`/`#warning`. `#pragma once` recognizes physical-file aliases, and
`#line` remaps predefined macros and diagnostic locations while preserving
physical source offsets and fix-its.

Some C23 too, selected with `--std=c23` (the default): `bool`/`true`/`false`,
`static_assert`, `alignof`, `alignas`, `typeof`/`typeof_unqual`, `auto` type
inference, `nullptr`, `constexpr`, `unreachable()`, `[[attributes]]`,
enumerations with a fixed underlying type, binary literals, digit separators,
empty initialisers `= {}` and labels at the end of a compound statement.
Character constants and string literals take the `u8`, `u`, `U` and `L`
encoding prefixes, including `\u`/`\U` universal character names. `--std=c11`
keeps those spellings as ordinary identifiers. The `defer` statement
([N3199](https://www.open-std.org/jtc1/sc22/wg14/www/docs/n3199.htm), a C2y
technical specification rather than C23) is available with `-fdefer`. See
[docs/todo.md](docs/todo.md) for the full checklist.

`[[noreturn]]` and `_Noreturn` propagate through function redeclarations and
terminate direct-call paths without removing reachable expression alternatives.
The annotation belongs to the function, not to ordinary function-pointer types.

The public conformance claim is the
[tested feature checklist](docs/todo.md), not full ISO C23 compliance. It
records partial implementations and remaining limitations separately from
supported features.

## What makes it different

Conventional optimisers rewrite the IR in place. If instruction combining
destroys the shape the vectoriser needed, that opportunity is gone permanently —
the phase ordering problem.

ddc uses **equality saturation** instead. Rewrites only ever *add* to an
e-graph, never overwrite:

- an **e-node** is an operator with child *classes*, hash-consed so identical
  expressions share a class (global value numbering comes for free);
- an **e-class** is a set of e-nodes known to be equal;
- `x * 8`, `x << 3` and shift-add forms all coexist in one class.

Nothing commits to a representation until extraction, which picks the globally
cheapest node in every class using a cost model tuned for Zen 3, iterated to a
fixed point. Constant folding is an e-class analysis, so it propagates through
merges without a separate pass.

Extraction produces expressions with no location. Each is then pushed as **early**
as its operands allow, sunk to the dominator-tree meet of its uses, and hoisted
back to the **shallowest loop depth** on that path. Loop invariant code motion,
partial redundancy elimination and common subexpression elimination all fall out
of that one placement rule rather than three passes.

Because extraction merges expressions found in unrelated blocks, the result is
verified: every operand must be defined in a block dominating its use. On failure
the function is restored from a snapshot, so a bad extraction costs optimisation
quality, never correctness.

## Pipeline

```
source -> lex.c -> parse.c -> lower.c -> egraph.c + opt.c -> x64.c -> ml64 + link
          tokens   typed AST   SSA IR    equality saturation  assembly
```

Two design choices matter downstream:

- **IR instructions are integer ids, not pointers**, because the optimiser
  hash-conses them and wants dense indices for union-find and cost tables.
- **Pure and effectful instructions are separated.** Pure ones carry no ordering
  constraints and may float anywhere their operands dominate; loads, stores,
  calls and terminators stay pinned. This is what makes code motion cheap.

SSA is built during the AST walk (Braun et al.) rather than by emitting loads and
stores and cleaning up, so the optimiser sees a clean graph immediately.

The backend splits critical edges, turns phis into parallel copies, selects
`base + index*scale + disp` memory operands and 64-bit `lea` arithmetic, and
allocates registers with a linear scan that understands **clobber constraints**: a register
is unavailable to an interval spanning a point that requires it (`rax`/`rdx` at a
division, `rcx` at a variable shift, all volatiles at a call). `r10`, `r11`,
`xmm4` and `xmm5` are reserved so spilled operands always have a landing place.
For supported two-address arithmetic, the allocator reuses a dying operand's
register for the result when the result's full interval allows it. Integer
commutative operations can reuse either operand; floating-point operations and
noncommutative operations keep their operand order. Phi and ABI copies remain
separate.

Assembly targets `ml64`. MASM reserves its directives and mnemonics, so C
identifiers that collide (`name`, `size`, `add`, ...) are rewritten
deterministically to `__ddc_k_<name>` in assembly. Linker aliases preserve their
original C linkage for CRT imports and objects from either backend. Procedures
are private by default; only non-static C functions are exported.

## Build and test

Requires PowerShell 7.4+, CMake 3.24+, Ninja, and MSVC with a Windows SDK.

```powershell
pwsh -NoProfile -File ./dd.ps1 doctor   # check the toolchain
pwsh -NoProfile -File ./dd.ps1 build    # Debug and Release
pwsh -NoProfile -File ./dd.ps1 test     # unit tests and end-to-end programs
```

The Windows suite runs 2,981 unit checks plus twenty-eight programs that are
compiled, linked and run.
Each program is built at both `-O0` and `-O2` and the outputs compared;
differential testing like that caught two real backend bugs during development.
Additional direct-COFF suites compare all twenty-eight programs against the MASM
backend at each optimisation level, including standard output and standard
error. Both backends' objects also link to the same MSVC-built ABI harness;
unwind checks remain direct-only because MASM does not emit unwind metadata.
Synthetic IR fixtures exercise operations that
source lowering does not currently produce, through both backends at `-O0`
and `-O2`.

Multi-translation-unit tests cover source/object linking, mixed-backend objects,
static-symbol isolation, reserved C symbol names, per-input options and
failure-path output preservation. CI also builds strict C11 with GCC and Clang
and runs the portable tests.

Using the compiler:

```powershell
$ddc = "./build/x64-windows/release/bin/ddc.exe"
& $ddc hello.c -o hello.exe
& $ddc main.c helpers.c -o program.exe
& $ddc -c helpers.c -o helpers.obj
& $ddc main.c helpers.obj -o program.exe
& $ddc -O2 --emit-ir hello.c        # optimised SSA
& $ddc -O2 --opt-stats -S hello.c   # e-graph size, saturation, modelled cost
```

`-O0` disables the optimiser, `-O1`/`-O2` enable it, `-O3` raises the saturation
budget. `--help` lists the rest.

Source files are compiled as separate translation units; `.obj` and `.o`
inputs are linked directly. The language, include, warning and backend options
apply to every source input. With `-c` or `-S`, multiple sources produce
separate outputs beside their inputs; combining a single `-o` with multiple
inputs in these modes or `--emit-ir` is rejected. `--emit-ir` prints each
source's IR in input order.

Intermediate files use collision-safe names. Existing inputs and unrelated
intermediates are preserved, and a failed compilation or link does not replace
an existing executable. `--save-temps` retains generated intermediate files;
`-v` reports their paths.

Diagnostics are accumulated and rendered once, in deterministic order. Every
diagnostic carries a stable code such as `ddc.type.invalid-comparison`, listed in
[docs/diagnostic-codes.md](docs/diagnostic-codes.md). Warnings belong to groups
controlled by `-W<group>`, `-Wno-<group>`, `-Werror[=<group>]` and `-w`. Some
groups are off until asked for: `-Wall` adds `unused`, `-Wextra` adds
`unused-parameter`, and `shadow` waits for `-Wshadow`. Passing
`--diagnostics=json` emits one JSON object per diagnostic, each carrying the
code, severity, group, and both line/column and byte offsets:

```powershell
& $ddc --diagnostics=json -c broken.c
```

Some diagnostics also carry a fix: a description and the byte-range edits that
apply it, shown as a `help:` line in text output and as the `fixes` array in
JSON. A missing `;` is offered as an insertion after the token it belongs to,
and `.` or `->` used on the wrong side of a pointer is offered as the other
operator — but only once the member is known to exist there. Fixes are declined
for text ddc cannot safely edit, such as a token that came out of a macro
expansion.

A fault inside a macro is reported where the macro was used, with notes naming
each macro in the expansion chain and where it was defined:

```
sample.c(5,12): error: operand of shift operator is not an integer
      return OUTER(a);
             ^
  sample.c(5,12): note: in expansion of macro 'HEADER_BAD'
  header.h(1,9): note: 'HEADER_BAD' is defined here
  sample.c(5,12): note: in expansion of macro 'OUTER'
  sample.c(2,9): note: 'OUTER' is defined here
```

### Experimental direct COFF output

The default backend still writes MASM assembly and invokes `ml64`. An opt-in
path now writes AMD64 instructions and COFF objects directly:

```powershell
& $ddc --direct-coff -c leaf.c -o leaf.obj
& $ddc --direct-coff main.c -o main.exe
```

The staged backend supports scalar functions with control flow and calls: integer
arguments (including stack arguments), constants, addition/subtraction,
multiplication, signed/unsigned division and remainder, bitwise and unary
operations, constant and variable shifts, integer width conversions,
loads/stores, local addresses, signed/unsigned comparisons,
branches, loops, switch/goto, phi copies and multiple returns. Scalar `float`
and `double` arithmetic, comparisons, negation, loads/stores and width conversions
use SSE/SSE2. Integer/floating-point conversions include unsigned 32- and 64-bit
values; floating-to-integer conversions truncate toward zero, and `_Bool`
conversions compare against zero (including NaNs and fractional values).
Direct and indirect calls support recursion, external functions, mixed
integer/floating-point and stack arguments, and calls to variadic functions such
as `printf`. It shares
instruction selection, register allocation and ABI copies with the default backend.
Initialized global data, pointers and function pointers use COFF relocations; symbols retain their
C spellings, including MASM keywords. Stack frames and nonvolatile register
saves include Windows unwind records in `.pdata` and `.xdata`, including aligned
full-width saves of nonvolatile XMM registers.

Struct/union assignment and copy initialization use byte-copy instructions.
Partially initialized local aggregates and string tails are zero-filled before
their explicit initializers. Both backends stage fixed-register memory operands
as parallel copies to preserve overlapping register assignments.

Frames of 4096 bytes or more are probed with the CRT's `__chkstk` helper before
allocation in both backends. Direct objects include compact and full-size unwind
allocation records, including frames of 512 KiB and above. Stack layouts that
cannot fit the backend's signed 32-bit offsets fail explicitly.

Internal scalar `select` instructions work in both backends with integer
conditions of any width and integer or floating-point results. Branch-local
moves preserve floating-point bit patterns and avoid scratch-register conflicts
when the condition, either value, or the result spills. Same-width bitcasts
preserve bits across the integer and floating-point register classes.

Variadic function definitions are not supported by the direct path yet.
Aggregate arguments/returns by value remain unsupported by the compiler as a whole.
Unsupported IR produces a diagnostic and a nonzero exit;
there is **no fallback to MASM**. `-S` cannot be combined with `--direct-coff`.
`--save-temps` keeps the object when linking, but this path does not create an
assembly file. Executables still use Microsoft's linker and CRT.

COFF output is deterministic (including a zero timestamp). Tests check encoder
bytes, object structure and relocations, link emitted objects to an MSVC-built
harness, and exercise ABI behavior and `RtlVirtualUnwind`, including unwinding a
live native-to-ddc-to-native call chain. Regression coverage includes recursive
and indirect calls, narrow arguments, stack alignment, spilled call operands,
phi cycles and loops with more than 64 live phis. Integer arithmetic is compared
against MSVC over 10,577 input cases, including signed/unsigned 32- and 64-bit
division/remainder, every valid shift count and high-bit/boundary values. The
reference cases exclude undefined C division and shift inputs. Fixed-register
regressions cover RAX/RDX/RCX conflicts and spilled operands/results. Floating-point
checks compare 1,392 results against MSVC, covering NaNs, infinities, signed zero,
subnormals, signed/unsigned conversion
boundaries, mixed/variadic calls, phi cycles, spills and XMM unwinding. Memory and
stack tests check odd-sized and self-copies, implicit zero initialization,
4 KiB/512 KiB frame boundaries, unwinding before and after stack allocation,
and 600,000-byte frames on a fresh small-commit thread stack. Synthetic IR
checks cover scalar selects, same-width bitcasts, spill pressure and unreachable
trap emission. They compare floating-point selections as raw bits, including
NaN payloads and signed zero, rather than relying on floating-point equality.
Each backend/optimization combination runs 312,979 synthetic IR checks.
Native parity also checks relocations embedded among ordinary aggregate bytes;
MASM byte-data runs stop at relocation boundaries instead of emitting pointer
placeholders as zeros.
This is an object emission milestone, not a claim of further runtime benchmark
improvements.

Benchmarks build the same sources with ddc and `cl /O2`, check the outputs match,
and report the ratio:

```powershell
pwsh -NoProfile -File bench/run_bench.ps1 -Ddc ./build/x64-windows/release/bin/ddc.exe
```

## Where it stands

AMD Ryzen 9 5900XT, medians of 15 runs in the latest coalescing experiment,
alternating the before/after/MSVC executables to limit run-order bias.
`ddc -O2` against `cl /O2`; lower is better and 1.00 is parity.

| Benchmark | ddc | cl | ratio | stresses |
| --- | --- | --- | --- | --- |
| hashmix | 143.2 ms | 122.0 ms | **1.17** | scalar integer and bit manipulation |
| matmul | 126.9 ms | 57.4 ms | 2.21 | loop nests, array addressing |
| reduce | 66.4 ms | 17.4 ms | 3.82 | loop invariant work, array reduction |

These numbers are the point of the exercise. On straight-line scalar code, where
the e-graph does the work, ddc is already close to MSVC. Addressing-mode selection
has reduced array-kernel overhead: in a same-machine before/after run, matmul
dropped from 161.8 to 128.7 ms (20.5%) and reduce from 80.8 to 65.7 ms (18.7%).
Hashmix was essentially unchanged (133.8 to 133.3 ms).

The subsequent coalescing experiment reduced median hashmix time from 149.1 to
143.2 ms (4.0%) and matmul from 135.4 to 126.9 ms (6.3%). Reduce was essentially
unchanged (66.9 to 66.4 ms). The emitted register-to-register `mov`/`movaps` counts
fell from 43 to 26, 40 to 26 and 46 to 32 respectively. All executed checksums
matched MSVC. Short-run timings vary with machine load; these median measurements
are not directly comparable with the earlier best-of-three addressing results.

Previously, an indexed load such as `c[i]` needed seven instructions:

```asm
lea     rcx, c
movsxd  rdx, eax
mov     rax, rdx
shl     rax, 2
mov     rdx, rax
add     rdx, rcx
mov     eax, DWORD PTR [rdx+0]
```

The backend now folds the scaling and addition into the memory operand:

```asm
lea     rcx, c
movsxd  rdx, eax
mov     eax, DWORD PTR [rcx+rdx*4]
```

Global bases still use a separate `lea`: x86-64 cannot combine RIP-relative
addressing with an index register. Signed index extensions and narrow integer
wrapping remain explicit. Selection supports scales 1, 2, 4 and 8 and signed
32-bit displacements for integer and floating-point loads and stores; unsupported
expressions retain their explicit arithmetic. Live intervals track the selected
operands, including across calls and control flow, and stores handle the case
where the base, index and value all spill.

The remaining gap still includes phi/ABI moves, conservative allocation and
scalar loop kernels.

## What is next

The ordered checklist of everything done and still to do is
[docs/todo.md](docs/todo.md). The largest remaining levers on generated code are
memory optimisation and auto-vectorisation; see
[docs/performance.md](docs/performance.md) for why.

## Layout

| Path | Contents |
| --- | --- |
| `src/util.c`, `src/diag.c` | arena, vectors, string building, diagnostics |
| `src/lex.c` | tokeniser |
| `src/pp.c` | preprocessor: macros, conditionals, includes |
| `src/type.c`, `src/ast.h` | C type system, layout and AST |
| `src/parse.c` | parser and semantic analysis |
| `src/ir.c` | SSA IR, dominators, loop depth, verifier, printer |
| `src/lower.c` | AST to SSA |
| `src/egraph.c` | e-graph engine |
| `src/opt.c` | rewrite rules, cost model, extraction, code motion |
| `src/x64.c` | register allocation and code emission |
| `src/x64_encode.c`, `src/coff.c` | typed instruction encoding and COFF serialization |
| `src/driver.c`, `src/main.c` | pipeline, assembler and linker, CLI |
| `tests/unit`, `tests/exec` | unit tests and executed programs |
| `tests/coff` | direct-object fixtures and native interoperability harness |
| `bench` | benchmarks compared against `cl` |
| `docs` | strategy, the TODO checklist and design documents |

ddc is an independent implementation. No code is taken from any other compiler.
Licensed under the MIT License; see [LICENSE](LICENSE).
