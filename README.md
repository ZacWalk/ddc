# ddc

[![Build and test](https://github.com/ZacWalk/ddc/actions/workflows/ci.yml/badge.svg)](https://github.com/ZacWalk/ddc/actions/workflows/ci.yml)

An optimising C compiler, written in C, that produces native Windows x86-64
executables. Its source keeps to a conservative subset of C11 that ddc itself is
meant to compile ([docs/bootstrap.md](docs/bootstrap.md)).

The goal is not to reimplement GCC or Clang. Production compilers are built as a
pipeline of greedy, destructive passes because compile time matters more to them
than optimality. ddc explores what is recoverable by treating code generation as
a search problem instead: rewrites only ever add to an e-graph, and nothing
commits to a representation until extraction picks the cheapest one
([docs/design.md](docs/design.md)). Its other priority is diagnostics an
automated author can act on: stable codes, JSON with byte offsets, and fixes
offered only when they are known to be right
([docs/diagnostics.md](docs/diagnostics.md)).
[docs/strategy.md](docs/strategy.md) explains why.

ddc compiles most of C11 and much of C23, plus the `defer` statement (N3199)
behind `-fdefer`; [docs/c23-conformance.md](docs/c23-conformance.md) lists
exactly what is and is not supported. It ships no C library headers, so a
program declares the C runtime functions it calls
([docs/runtime-headers.md](docs/runtime-headers.md)).

## Build and test

Requires PowerShell 7.4+, CMake 3.24+, Ninja, and MSVC with a Windows SDK.

```powershell
pwsh -NoProfile -File ./dd.ps1 doctor   # check the toolchain
pwsh -NoProfile -File ./dd.ps1 build    # Debug and Release
pwsh -NoProfile -File ./dd.ps1 test     # every CTest suite, Debug and Release
```

The suites are the unit tests and the diagnostic-registry check and, with MSVC,
the programs in `tests/exec`, each compiled at `-O0`, `-O2` and `-O3` by both backends,
run, and its outputs compared; the multi-file driver tests in `tests/link`; and
the direct-COFF and synthetic-IR suites in `tests/coff` and `tests/ir`. CI runs
them on Windows and also builds the compiler as strict C11 with GCC and Clang
([docs/bootstrap.md](docs/bootstrap.md#enforcement)).

## Usage

```powershell
$ddc = "./build/x64-windows/release/bin/ddc.exe"
& $ddc hello.c -o hello.exe
& $ddc main.c helpers.c -o program.exe
& $ddc -c helpers.c -o helpers.obj
& $ddc main.c helpers.obj -o program.exe
& $ddc -O2 --emit-ir hello.c        # optimised SSA
& $ddc -O2 --opt-stats -S hello.c   # e-graph size, saturation, modelled cost
& $ddc --diagnostics=json -c broken.c
```

`-O0` disables the optimiser, `-O1` and `-O2` (the default) enable it, and `-O3`
raises the saturation budget. `--help` lists every option.

Each source file is a separate translation unit, compiled with the same
language, include, warning and backend options; `.obj` and `.o` inputs are
linked directly. With `-c` or `-S`, several sources produce separate outputs
beside their inputs, and a single `-o` with several inputs is rejected in those
modes and with `--emit-ir`, which prints each source's IR in input order.

Intermediate files get collision-safe names, so existing inputs and unrelated
intermediates are preserved; an output that would overwrite an input is
rejected, and a failed compilation or link leaves an existing executable alone.
`--save-temps` keeps the intermediate files, and `-v` echoes the assembler and
linker commands and names the files it kept.

Warnings belong to groups controlled by `-W<group>`, `-Wno-<group>`,
`-Werror[=<group>]` and `-w`; `-Wall` and `-Wextra` turn on groups that are
otherwise off
([docs/diagnostic-codes.md](docs/diagnostic-codes.md#warning-groups)).
`--direct-coff` selects the experimental backend that writes COFF objects
without `ml64` ([docs/design.md](docs/design.md#direct-coff-output)).

## Where it stands

AMD Ryzen 9 5900XT, medians of 15 runs, alternating the ddc and MSVC
executables to limit run-order bias. `ddc -O2` against `cl /O2`; lower is better
and 1.00 is parity. Every executed checksum matches MSVC's.

| Benchmark | ddc | cl | ratio | stresses |
| --- | --- | --- | --- | --- |
| hashmix | 143.2 ms | 122.0 ms | **1.17** | scalar integer and bit manipulation |
| matmul | 126.9 ms | 57.4 ms | 2.21 | loop nests, array addressing |
| reduce | 66.4 ms | 17.4 ms | 3.82 | loop invariant work, array reduction |

[docs/performance.md](docs/performance.md) explains the gap and how these
numbers are measured. To compare on your machine:

```powershell
pwsh -NoProfile -File bench/run_bench.ps1 -Ddc ./build/x64-windows/release/bin/ddc.exe
```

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
| `src/x64_encode.c`, `src/coff.c` | typed instruction encoding and COFF serialisation |
| `src/driver.c`, `src/main.c` | pipeline, assembler and linker, CLI |
| `tests/unit`, `tests/exec` | unit tests and executed programs |
| `tests/link` | multi-file compilation and linking |
| `tests/coff`, `tests/ir` | direct-object fixtures, native harnesses and synthetic IR |
| `bench` | benchmarks compared against `cl` |
| `docs` | one document per subject, mapped in [AGENTS.md](AGENTS.md#where-things-are-decided) |

ddc is an independent implementation. No code is taken from any other compiler.
Licensed under the MIT License; see [LICENSE](LICENSE).
