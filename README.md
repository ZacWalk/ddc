# ddc

[![Build and test](https://github.com/ZacWalk/ddc/actions/workflows/ci.yml/badge.svg)](https://github.com/ZacWalk/ddc/actions/workflows/ci.yml)

An optimising C compiler, written in C, that produces native Windows x86-64
executables and 16-bit DOS programs. Its source keeps to a conservative subset
of C11 that ddc itself is meant to compile ([docs/bootstrap.md](docs/bootstrap.md)).

The goal is not to reimplement GCC or Clang. Production compilers are pipelines
of greedy, destructive passes, because compile time matters more to them than
optimality; ddc explores what is recoverable by treating code generation as a
search problem instead: rewrites only ever add to an e-graph, and nothing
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
the executed-program, multi-file driver, direct-COFF and synthetic-IR suites
([AGENTS.md](AGENTS.md#testing)). CI runs them on Windows and also builds the
compiler as strict C11 with GCC and Clang
([docs/bootstrap.md](docs/bootstrap.md#enforcement)). The DOS suites run on any
host where libdos's emulator is found, and report themselves skipped elsewhere
([docs/dos.md](docs/dos.md#tests)).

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
& $ddc --target=dos --cpu=386 -O2 main.c util.c -o program.com
```

`--help` lists every option except `-fno-defer`, the default that cancels an
earlier `-fdefer` ([docs/c23-conformance.md](docs/c23-conformance.md#defer-n3199)).

- `-O0` disables the optimiser, `-O1` and `-O2` (the default) enable it, and
  `-O3` raises the saturation budget.
- Each source file is a separate translation unit, compiled with the same
  language, include, warning and backend options; `.obj` and `.o` inputs are
  linked directly.
- With `-c` or `-S`, several sources produce separate outputs beside their
  inputs. A single `-o` with several inputs is rejected in those modes and with
  `--emit-ir`, which prints each source's IR in input order.
- Intermediate files get collision-safe names, so existing inputs and unrelated
  intermediates are preserved. An output that would overwrite an input is
  rejected, and a failed compilation or link leaves an existing executable
  alone. `--save-temps` keeps the intermediate files; `-v` echoes the assembler
  and linker commands and names the files it kept.
- Warnings belong to groups controlled by `-W<group>`, `-Wno-<group>`,
  `-Werror[=<group>]` and `-w`; `-Wall` and `-Wextra` turn on groups that are
  otherwise off ([docs/diagnostic-codes.md](docs/diagnostic-codes.md#warning-groups)).
- `--direct-coff` selects the experimental backend that writes COFF objects
  without `ml64` ([docs/design.md](docs/design.md#direct-coff-output)).
- `--target=dos` builds a DOS `.COM` instead, on any host and with no other
  tools, and `include/ddc.h` does the same in memory for a program that embeds
  ddc through the CMake target `ddc::core` ([docs/dos.md](docs/dos.md)).

## Where it stands

AMD Ryzen 9 5900XT, medians of 15 runs, alternating the ddc and MSVC
executables to limit run-order bias. `ddc -O2` against `cl /O2`; lower is better
and 1.00 is parity. Every executed checksum matches MSVC's.

| Benchmark | ddc | cl | ratio | stresses |
| --- | --- | --- | --- | --- |
| hashmix | 116.6 ms | 116.6 ms | **1.00** | scalar integer and bit manipulation |
| matmul | 47.4 ms | 55.3 ms | **0.86** | loop nests, array addressing |
| reduce | 30.1 ms | 17.6 ms | 1.71 | loop invariant work, array reduction |

[docs/performance.md](docs/performance.md) explains the gap and how these
numbers are measured. To compare on your machine:

```powershell
pwsh -NoProfile -File bench/run_bench.ps1 -Ddc ./build/x64-windows/release/bin/ddc.exe
```

For DOS, libdos's benchmark `dos/bench/bench.c`, counted in emulated cycles by
libdos's `demu --run PROGRAM --state` (the same on every run), takes 26,887,118
cycles with 2,039 bytes of code at `ddc -O2`.

## Layout

`src/` is mapped in [docs/design.md](docs/design.md#source-layout); `tests/`
and `bench/` in [AGENTS.md](AGENTS.md#testing); `docs/`, one document per
subject, in [AGENTS.md](AGENTS.md#where-things-are-decided).

ddc is an independent implementation; no code is taken from any other compiler.
Licensed under the MIT License; see [LICENSE](LICENSE).
