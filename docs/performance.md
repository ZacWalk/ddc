# Performance

> **Target:** generated code at least as fast as `cl /O2` on the benchmark set.

The measured figures are in the [top-level README](../README.md#where-it-stands), and each optimisation pass is in
[optimisation.md](./optimisation.md). This document owns how performance is measured and what the results depend on.

## Methodology

`bench/run_bench.ps1` builds each program in `bench/` with the ddc given as `-Ddc`, using `-DdcFlags` (`-O2` by
default), and with `cl`, using `-ReferenceFlags` (`/O2` by default); it finds `cl` through `vswhere` and
`vcvars64.bat`, and without it compares ddc with nothing. Given `-Baseline`, it also builds with a second ddc. It
works in `-WorkDir`, a `ddc-bench` folder in the temporary directory by default, and `-Name` limits it to the named
benchmarks.

It runs the executables in turn, rotating which goes first, `-Runs` times (15 by default). A benchmark stops at the
first nonzero exit code, or at an output that differs from the first run's. The report gives each executable's median
wall-clock time, and `vs_cl` and `vs_base`: ddc's time divided by the other's, so below 1.0 means ddc is faster.

Every program prints a checksum, so a mismatch shows that one compiler produced wrong code. The check is never
skipped: an optimiser that produces fast wrong answers is trivially constructible.

The time is the whole process's, start-up included, which compresses the ratio of a short run. Numbers that are
reported, or that justify optimisation work, follow these rules:

1. **Medians of at least 15 runs.** Short-run timings vary with machine load; best-of-three is not stable enough to
   justify an optimisation decision.
2. **Rotate the executables** to limit run-order bias.
3. **Same machine, same session** for any before/after comparison, with `-Baseline` naming the earlier ddc. Numbers
   from different sessions are not comparable and are not presented as such.
4. **Record the machine.** The cost model approximates AMD Zen 3; results elsewhere differ.
5. **Verify the checksums every time.**

The script applies the first rule by default, and the second and fifth always.

## Compiling ddc

`bench/run_self_bench.ps1` compares ddc with `cl` on a real program, ddc's own source, and answers two questions:

- **How fast does each compile?** Each compiler turns every file into an object, in one process on one thread, with
  the same definitions and include folders.
- **How fast is the code each makes?** The same linker and libraries turn each set of objects into a ddc, and each of
  those compiles the source again at `-O2 --direct-coff`. The work is the same, so only the generated code differs.

It follows the rules above. In place of a checksum, every ddc must write the same objects on every run. One run of each
command comes first and is not counted. The MSVC environment is loaded once, outside the timings:

```powershell
pwsh -NoProfile -File bench/run_self_bench.ps1 -Ddc ./build/x64-windows/release/bin/ddc.exe `
  -GeneratedDir ./build/x64-windows/release/generated
```

Three things to know when reading the [results](../README.md#compiling-itself):

- **The headers are not the same.** `cl` reads the Windows SDK's and the C library's, which bring its input to about
  254,000 lines; ddc reads [its own](./runtime-headers.md), about 1,500 lines in all. Parsing alone (`cl /Zs`) takes
  `cl` about 1.1 s, a quarter of its `/O2` time, so equal times do not mean equal speed per line.
- **ddc's optimiser gains less here than on the benchmark set.** A ddc built at `-O2` takes 19% less time than one
  built at `-O0`, where `cl /O2` takes 50% less than `cl /Od`. The compiler is mostly
  branches, calls and memory accesses, not the arithmetic loops the benchmark set measures.
- **`--direct-coff` saves the assembler's time**, about 0.7 s of the 4.5 s that `-O2` takes through MASM.

## What the results depend on

- **Vectorisation is opt-in.** `-O2` emits scalar code, and `-msse2` vectorises loops in baseline SSE2 alone, so the
  code runs on every x86-64 processor
  ([optimisation.md](./optimisation.md#5-opt-in-sse2-auto-vectorisation-vectorize_loops)). SSE2 has no single
  instruction for a 32-bit lane multiply, or for a signed 32-bit lane minimum or maximum, so ddc builds each from
  several ([optimisation.md](./optimisation.md#backend-optimisations)).
- **Alias analysis is conservative.** Loads stay out of the e-graph. `forward_loads` forwards a load only from a small
  per-block cache, which any call or store empties, and a vectorised store loop needs addresses it can prove apart, or
  a run-time overlap test that falls back to the scalar loop
  ([optimisation.md](./optimisation.md#2-load-forwarding-forward_loads)).
- **The cost model approximates AMD Zen 3** ([optimisation.md](./optimisation.md#equality-saturation)), so extraction
  chooses for that processor.

## Benchmark set

The set in `bench/` is too small to justify general claims. A benchmark is a program whose output can be checked, not
a microbenchmark.

| Program | What it stresses |
| --- | --- |
| `hashmix.c` | A serial chain of shifts, xors, multiplies and rotations: algebraic rewriting, strength reduction |
| `matmul.c` | A 64x64 integer matrix multiply, repeated: loop nests, address arithmetic, register pressure |
| `reduce.c` | A reduction whose inner expression depends only on values fixed before the loop: hoisting |

## Where this lives

| Subject | Where |
| --- | --- |
| The harness | `bench/run_bench.ps1`: `Find-Cl`, `Build-WithDdc`, `Build-WithCl`, `Invoke-Once`, `Get-Median` |
| Compiling ddc | `bench/run_self_bench.ps1`: `Measure-Entries`, `New-Entry` |
| The benchmarks | `bench/hashmix.c`, `bench/matmul.c`, `bench/reduce.c` |
| The cost model | `src/opt.c`: `opt_op_cost` |
| Load forwarding and vectorisation | `src/opt.c`: `forward_loads`, `vectorize_loops`; `src/x64.c`: `emit_vector` |
