# Strategy

## Goals

1. **Agent-friendly diagnostics and static analysis** - machine-readable errors and warnings that report only what ddc
   can prove, designed for an automated write/compile/fix loop ([diagnostics.md](./diagnostics.md)).
2. **C23 conformance, plus `defer`** - a modern C front end, measured against a public list of what is supported rather
   than asserted ([c23-conformance.md](./c23-conformance.md)).
3. **The compiler itself written in C11** - in a conservative, self-imposed subset ([bootstrap.md](./bootstrap.md)).
4. **Windows x86-64 first, plus the self-contained DOS target** - the native Win64 ABI and, with `--direct-coff`, COFF
   objects with unwind records on Windows, alongside the 16-bit DOS backend and the in-memory library built for libdos
   ([dos.md](./dos.md)).
5. **Generated code competitive with or faster than `cl /O2`** - a target tracked against a defined benchmark set
   ([performance.md](./performance.md), [README.md](../README.md#where-it-stands)), not a blanket claim across all C.

This document explains why; [AGENTS.md](../AGENTS.md#documents) maps each topic to the document that owns it.

## The observation

C is unusually well suited to machine-generated code:

- The language surface is small enough to hold entirely in context: no template metaprogramming, trait resolution or
  inheritance graph.
- There is **no hidden control flow** - no exceptions, destructors, operator overloading or coroutines. What the text
  says is what executes, and reasoning about a C function requires only that function.
- Compilation is fast, which matters when the edit/build/test loop runs thousands of times unattended.
- There is no package-manager archaeology to perform before code can build.

C's weakness for the same use is as sharp: a plausible-looking program can be silently wrong. Undefined behaviour,
uninitialised reads and out-of-bounds indices produce no diagnostic. **An automated author cannot correct a fault the
compiler never reported.** That asymmetry is the opportunity.

## Positioning

"A C23 compiler with good optimisation" is not a position on its own: matching GCC and Clang feature for feature is a
race against the projects strongest on exactly that axis. Three narrower claims are defensible together.

### 1. Native Windows

ddc follows the Windows x64 ABI, links with Microsoft's linker and CRT ([runtime-headers.md](./runtime-headers.md)),
and with `--direct-coff` writes COFF objects whose `.pdata` and `.xdata` unwind records the Windows unwinder
(`RtlVirtualUnwind`) follows through ddc's frames: a small, winnable beachhead rather than a global claim.

### 2. The compiler as the agent's feedback channel

In an automated loop the cycle is *write, compile, read the diagnostic, fix*. The compiler's output **is** the
correction signal, which makes diagnostic quality a primary product surface, not developer-experience polish
([diagnostics.md](./diagnostics.md)):

- structured, machine-readable output (`--diagnostics=json`) with stable codes;
- precise spans and, where possible, mechanical fixes;
- the `ddc.ub.*` namespace for provable undefined behaviour in constant operations, which the compiler reports
  ([diagnostic-codes.md](./diagnostic-codes.md#undefined-behaviour)).

### 3. Equality saturation as the optimiser

This is the part that is hard to copy. The scalar optimiser is an e-graph (`src/egraph.c`): a rewrite adds an equal form
rather than replacing one, constant folding is an e-class analysis that propagates through merges, a cost model
extracts the cheapest form, and placement gives it a block ([optimisation.md](./optimisation.md#equality-saturation)).
One structure does the work of algebraic simplification, value numbering and code motion.

## What this means in practice

| Claim | Role |
| --- | --- |
| C23 conformance | Table stakes - gets ddc considered at all |
| Native Windows (+ standalone DOS) | Beachhead - the reason to try it |
| Actionable diagnostics | Moat - the reason to keep it |
| Matching or beating MSVC on code quality | Credibility - proves the research thesis works |

C23 is necessary but not sufficient: the entry ticket, not the product.

## Non-goals

- **Replacing GCC or Clang.** ddc explores code generation as a search problem; breadth of target and platform support
  is not the objective.
- **C++.** ddc compiles C and nothing else.
- **Broad cross-platform code generation** (Linux ELF, macOS Mach-O, ARM64). The 16-bit DOS target is a narrow,
  self-contained companion for libdos ([dos.md](./dos.md)).
- **Heuristic bug-finding.** ddc reports proofs, not suspicions
  ([diagnostics.md](./diagnostics.md#1-proofs-not-suspicions)).
- **Decimal floating point** (`_Decimal32`, `_Decimal64` and `_Decimal128`;
  [c23-conformance.md](./c23-conformance.md#not-supported)).

## Where this lives

| Goal | Where |
| --- | --- |
| Diagnostics | `src/diag.c`: `diag_report`, `diag_render`; `--diagnostics=` in `src/main.c` |
| C23 and `defer` | `src/lex.c`, `src/pp.c`, `src/parse.c`, `src/lower.c`; `tests/unit/conformance_tests.c` |
| The C11 floor | `CMakeLists.txt`: `CMAKE_C_STANDARD`, `DDC_PEDANTIC` |
| Windows and its unwind records | `src/x64.c`: `direct_function`; `src/coff.c`; `tests/coff/harness.c` |
| The DOS target and library | `src/i86.c`, `src/dos_link.c`; `include/ddc.h`: `ddc_dos_compile` |
| The e-graph | `src/egraph.c`: `egraph_rebuild`; `src/opt.c`: `saturate`, `extract_best` |
| The benchmark set | `bench/run_bench.ps1`, `bench/*.c` |
