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

Requires CMake 3.24+, Ninja, and MSVC with a Windows SDK on Windows (Windows
PowerShell 5.1 or PowerShell 7+ for `.\dd.ps1`), or GCC on Linux and Clang on
macOS (POSIX `sh` for `./dd`).

```powershell
.\dd.ps1 build    # Debug and Release (./dd build on Linux/macOS)
.\dd.ps1 test     # every CTest suite, Debug and Release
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
& $ddc -O2 -msse2 hello.c -o hello.exe
& $ddc -O2 --opt-stats -S hello.c   # e-graph size, saturation, modelled cost
& $ddc --diagnostics=json -c broken.c
& $ddc --target=dos --cpu=386 -O2 main.c util.c -o program.com
```

`--help` lists every option except `-fno-defer`, the default that cancels an
earlier `-fdefer` ([docs/c23-conformance.md](docs/c23-conformance.md#defer-n3199)).

- `-O0` disables the optimiser, `-O1` and `-O2` (the default) enable it, and
  `-O3` raises the saturation budget.
- `-msse2` enables opt-in 128-bit baseline SSE2 loop auto-vectorisation on
  `win64` at `-O2` and `-O3` (`-mno-sse2` disables it again; off by default).
  It uses only baseline SSE2 instructions and works with both the MASM and
  `--direct-coff` backends ([docs/optimisation.md](docs/optimisation.md#4-opt-in-sse2-auto-vectorisation-vectorize_loops)).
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
- `--target=dos` builds a DOS `.COM` or small-model MZ `.EXE` instead, on any
  host and with no other tools, and `include/ddc.h` does the same in memory for
  a program that embeds ddc through the CMake target `ddc::core`
  ([docs/dos.md](docs/dos.md)).

## Where it stands

AMD Ryzen 9 5900XT, medians of 15 runs, alternating the ddc and MSVC
executables to limit run-order bias. Lower is better and 1.00 is parity; every
executed checksum matches MSVC's.

Default `ddc -O2` (scalar) against `cl /O2`:

| Benchmark | ddc `-O2` | `cl /O2` | ratio | stresses |
| --- | --- | --- | --- | --- |
| hashmix | 112.6 ms | 111.6 ms | 1.01 | scalar integer and bit manipulation |
| matmul | 35.4 ms | 47.1 ms | **0.75** | loop nests, array addressing |
| reduce | 27.8 ms | 16.7 ms | 1.66 | loop invariant work, array reduction |

Opt-in `ddc -O2 -msse2` (baseline SSE2) against `cl /O2`:

| Benchmark | ddc `-O2 -msse2` | `cl /O2` | ratio | stresses |
| --- | --- | --- | --- | --- |
| hashmix | 111.5 ms | 111.0 ms | **1.00** | scalar integer and bit manipulation |
| matmul | 35.3 ms | 47.7 ms | **0.74** | loop nests, array addressing |
| reduce | 13.9 ms | 16.9 ms | **0.82** | loop invariant work, array reduction |

[docs/performance.md](docs/performance.md) explains the differences and how
these numbers are measured; [docs/optimisation.md](docs/optimisation.md)
describes the optimisation passes behind them. To compare on your machine:

```powershell
pwsh -NoProfile -File bench/run_bench.ps1 -Ddc ./build/x64-windows/release/bin/ddc.exe
pwsh -NoProfile -File bench/run_bench.ps1 -Ddc ./build/x64-windows/release/bin/ddc.exe -DdcFlags "-O2 -msse2"
```

For DOS, libdos's benchmark `examples/bench/bench.c`, counted in emulated cycles by
libdos's `demu --run PROGRAM --state` (the same on every run), takes 26,833,440
cycles with 2,038 bytes of code at `ddc -O2`.

## Layout

`src/` is mapped in [docs/design.md](docs/design.md#source-layout); `tests/`
and `bench/` in [AGENTS.md](AGENTS.md#testing); `docs/`, one document per
subject, in [AGENTS.md](AGENTS.md#where-things-are-decided).

ddc is an independent implementation; no code is taken from any other compiler.
Licensed under the MIT License; see [LICENSE](LICENSE).
