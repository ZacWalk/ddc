# Performance

> **Target:** generated code at least as fast as `cl /O2` on the benchmark set.

This is a target, not the current position, and no document should imply
otherwise. The measured figures are in the
[top-level README](../README.md#where-it-stands); this document owns how they
are measured and why they are what they are.

## Why the gap is what it is

The benchmarks stress different things, and the gaps that remain have
different causes:

1. **No vectorisation.** MSVC vectorises reduce's loop with SSE4.1 `pmulld`,
   behind a run-time check of the processor, eight elements per iteration;
   ddc runs a scalar loop, unrolled four times. This is most of what remains
   of reduce's gap.
2. **Unrolling needs a constant trip count.** A loop runs several iterations
   per test only when its trip count is a known multiple of the factor; there
   is no remainder loop, so a loop whose bound is a variable stays rolled and
   pays a counter, a compare and a branch for every element.
3. **Loads are opaque to the e-graph.** Loads are pinned effectful nodes with
   no alias information, so `p[i] + p[i]` still issues two loads: there is no
   redundant-load elimination and no store forwarding.
4. **Loads are not folded into arithmetic.** Each load is a `mov` of its own,
   where MSVC multiplies straight from memory, `imul ecx, DWORD PTR [...]`.

hashmix is one serial chain of dependent operations, through inlined helpers,
a rotation and the hash's multiplications, and the chains both compilers
produce are the same length: scalar code like it is where the two compilers'
output is most alike.

matmul is where ddc does best. Both compilers unroll its inner loop, ddc four
times and MSVC sixteen, but MSVC computes each element's column address from
the counters, four instructions an element, while ddc's two addresses step as
pointers and its products are summed in pairs as they arrive.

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
