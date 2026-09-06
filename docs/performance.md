# Performance

> **Target:** generated code at least as fast as `cl /O2` on the benchmark set.

This is a target, not the current position, and no document should imply
otherwise. The measured figures are in the
[top-level README](../README.md#where-it-stands), and the mechanics of each
optimisation pass are in [optimisation.md](./optimisation.md); this document
owns how performance is measured and why the benchmark results are what they
are.

## Why the results are what they are

The benchmarks stress different parts of the compiler:

1. **Scalar default vs opt-in `-msse2`.** Default `-O2` emits scalar code, so
   on `reduce` MSVC wins by vectorising the loop with SSE4.1 `pmulld` behind a
   run-time CPU check. With `-msse2`, ddc emits baseline 128-bit SSE2 code
   (no SSE3/SSSE3/SSE4.1), factoring loop-invariant multipliers and additive
   biases out of integer sum reductions and unrolling across independent XMM
   accumulators ([optimisation.md](./optimisation.md#4-opt-in-sse2-auto-vectorisation-vectorize_loops)).
2. **Baseline SSE2 vs SSE4.1 on general vector loops.** Staying strictly within
   baseline SSE2 keeps `-msse2` compatible with every x86-64 processor. Loops
   that need 32-bit lane-by-lane products (`a[i] * b[i]`) or signed 32-bit lane
   min/max lower to multi-instruction SSE2 sequences where `cl /O2` uses single
   SSE4.1 instructions (`pmulld`, `pmaxsd`, `pminsd`). Element-wise
   `i32`/`i64`/`f32`/`f64` loops and additive/bitwise reductions map directly
   to native SSE2 instructions.
3. **Conservative memory alias analysis.** Load forwarding invalidates
   conservatively on any store or call without general inter-statement alias
   analysis; vectorised store loops rely on static object disjointness, exact
   in-place matching, or a run-time non-overlap guard that falls back to the
   scalar loop.

`hashmix` is one serial chain of dependent operations through inlined helpers,
a rotation and the hash's multiplications. Both compilers emit the same
critical-path dependency length, so wall-clock time sits at the processor's
latency floor.

`matmul` is where ddc's scalar pipeline does best. Its inner loop steps two
pointers via strength reduction, unrolls four times, folds the column load
directly into `imul reg, DWORD PTR [...]`, and sums the products as they
arrive, while MSVC computes each element's column address from loop counters.

## Methodology

`bench/run_bench.ps1` builds each program in `bench/` with ddc and `cl /O2`
and, given `-Baseline`, with a second ddc. It runs the executables in turn,
alternating which goes first, `-Runs` times (15 by default), checks every
run's output against the first, and reports the median wall clock time of
each and their ratios. Every program prints a checksum, so a mismatch shows
that one compiler produced wrong code; output verification is not optional,
since an optimiser that produces fast wrong answers is trivially
constructible.

The time is the whole process's, start-up included, which compresses the ratio
of a short run. Numbers that are reported, or that justify optimisation work,
follow these rules:

1. **Medians of at least 15 runs.** Short-run timings vary with machine load;
   best-of-three is not stable enough to justify optimisation decisions.
2. **Alternate the executables** to limit run-order bias.
3. **Same machine, same session** for any before/after comparison, with
   `-Baseline` naming the earlier ddc. Numbers from different sessions are not
   comparable and are not presented as such.
4. **Record the machine.** The cost model is tuned for Zen 3; results elsewhere
   differ.
5. **Verify checksums every time.**

The script applies the first, second and fifth rules itself.

## Benchmark set

The set in `bench/` is too small to justify general claims. A benchmark is a
program whose output can be checked, not a microbenchmark.
