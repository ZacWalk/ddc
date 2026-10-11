# ddc

[![Build and test](https://github.com/ZacWalk/ddc/actions/workflows/ci.yml/badge.svg)](https://github.com/ZacWalk/ddc/actions/workflows/ci.yml)

ddc is an optimising C compiler written in C. It explores
[e-graph optimisation](docs/design.md) and provides
[diagnostics](docs/diagnostics.md) with stable codes, JSON Lines with byte
offsets, and machine-applicable fixes where available.

| Target | Output | Build host |
| --- | --- | --- |
| `win64` (default) | Windows x86-64 executables and COFF objects | Windows; uses the MSVC linker and, by default, MASM |
| `dos` | 16-bit `.COM` or small-model MZ `.EXE` for 8086 or 386 | Windows, Linux or macOS; no external assembler or linker |

ddc implements a [documented subset of C](docs/c23-conformance.md), with
`--std=c11`, `--std=c17` and `--std=c23` (default). The `defer` statement is
an opt-in extension (`-fdefer`), not part of C23. For Windows, ddc supplies the
[C library, SDK and SIMD intrinsic headers](docs/runtime-headers.md) that its
own source and tests use, and it [compiles itself](docs/bootstrap.md#enforcement).

## Quick start

From the repository root, use CMake 3.24+ and Ninja. On Windows, install the
MSVC C++ build tools and Windows SDK, then use PowerShell 5.1 or later:

```powershell
.\dd.ps1 run .\examples\hello.c -o hello.exe
.\hello.exe
.\dd.ps1 run --target=dos .\examples\hello.c -o hello.com
```

On Linux (GCC) or macOS (Clang), build the DOS example with:

```sh
./dd run --target=dos examples/hello.c -o hello.com
```

Both programs print `Hello from ddc!`. Run `hello.com` in DOS or in libdos's
emulator, `demu`. The wrappers' `run` command builds Release before running
the compiler.

## Using the compiler

Run `ddc --help` for command-line options. Pass multiple C files to compile
and link them as separate translation units. `--emit-ir` prints optimised SSA
without linking, and `--diagnostics=json` selects structured diagnostics.

`-O2` is the default. On Windows, `-msse2` opts into
[loop auto-vectorisation](docs/optimisation.md#5-opt-in-sse2-auto-vectorisation-vectorize_loops)
at `-O2` and `-O3`; `--direct-coff` selects the
[experimental object emitter](docs/design.md#direct-coff-output) instead of
MASM. For DOS builds, use `--cpu=386` or `--format=exe` to change the target
defaults, or link [`ddc::core`](docs/dos.md#the-library) to compile in memory
from your own source loader.

## Tests

Run `.\dd.ps1 test` on Windows or `./dd test` on Linux and macOS for Debug and
Release. Use `asan` in place of `test` for an isolated sanitizer build; GCC
also enables UBSan. CI makes one Release build on Windows, Linux x64 and Linux
ARM64, with strict C11 on Linux; sanitizers are local. The
[DOS emulator suites](docs/dos.md#tests) skip without their prerequisites, as
they do in CI, unless configured with `-DDDC_REQUIRE_DEMU=ON`.

## Where it stands

Measured on an AMD Ryzen 9 5900XT: medians of 15 runs, alternating ddc and MSVC.
Lower is better and 1.00 is parity; all checksums matched.

Default `ddc -O2` (scalar) against `cl /O2`:

| Benchmark | ddc `-O2` | `cl /O2` | ratio | stresses |
| --- | --- | --- | --- | --- |
| hashmix | 111.0 ms | 113.3 ms | **0.98** | scalar integer and bit manipulation |
| matmul | 34.7 ms | 48.2 ms | **0.72** | loop nests, array addressing |
| reduce | 27.7 ms | 16.2 ms | 1.71 | loop invariant work, array reduction |

Opt-in `ddc -O2 -msse2` (baseline SSE2) against `cl /O2`:

| Benchmark | ddc `-O2 -msse2` | `cl /O2` | ratio | stresses |
| --- | --- | --- | --- | --- |
| hashmix | 113.4 ms | 109.6 ms | 1.03 | scalar integer and bit manipulation |
| matmul | 35.7 ms | 47.8 ms | **0.75** | loop nests, array addressing |
| reduce | 13.2 ms | 16.5 ms | **0.80** | loop invariant work, array reduction |

[docs/performance.md](docs/performance.md) explains the differences and how
these numbers are measured; [docs/optimisation.md](docs/optimisation.md)
describes the optimisation passes behind them. To compare on your machine:

```powershell
pwsh -NoProfile -File bench/run_bench.ps1 -Ddc ./build/x64-windows/release/bin/ddc.exe
pwsh -NoProfile -File bench/run_bench.ps1 -Ddc ./build/x64-windows/release/bin/ddc.exe -DdcFlags "-O2 -msse2"
```

### Compiling itself

ddc's own source, 24 files and about 36,000 lines, compiled to objects by one
process on one thread. The same machine, medians of 15 runs, against
`cl` 19.52:

| Compiler | Optimised | Unoptimised |
| --- | --- | --- |
| `cl` (`/O2`, `/Od`) | 4.48 s | 1.24 s |
| `ddc --direct-coff` (`-O2`, `-O0`) | 3.82 s | 1.03 s |
| `ddc` through MASM (`-O2`) | 4.55 s | not measured |

How fast the resulting ddc runs, compiling that source again at
`-O2 --direct-coff`. Every build writes the same objects, byte for byte:

| ddc built by | Time | ratio | Size |
| --- | --- | --- | --- |
| `cl /O2` | 3.91 s | 1.00 | 780 KB |
| `ddc -O2` | 4.84 s | 1.24 | 1,026 KB |
| `ddc -O0` | 5.99 s | 1.53 | 960 KB |
| `cl /Od` | 7.75 s | 1.98 | 896 KB |

ddc compiles in 15% less time than `cl`, helped by much smaller headers; its
code is slower on this program. [How this is measured](docs/performance.md#compiling-ddc).

### DOS

For DOS, libdos's benchmark `examples/bench/bench.c`, counted in emulated cycles by
libdos's `demu --run PROGRAM --state` (the same on every run), takes 26,833,440
cycles with 2,038 bytes of code at `ddc -O2`.

## Layout

`src/` is mapped in [docs/design.md](docs/design.md#the-parts) and `tests/` in
[AGENTS.md](AGENTS.md#layout); `bench/` in
[docs/performance.md](docs/performance.md#methodology); `docs/`, one document per
subject, in [AGENTS.md](AGENTS.md#documents).

ddc is an independent implementation; no code is taken from any other compiler.
Licensed under the MIT License; see [LICENSE](LICENSE).
