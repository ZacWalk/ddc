# Performance

> **Target:** generated code at least as fast as `cl /O2` on the benchmark set.

This is a target, not the current position, and no document should imply
otherwise. The measured figures are in the
[top-level README](../README.md#where-it-stands); this document owns how they
are measured and why they are what they are.

## Why the array kernels lose

On straight-line scalar code, where the e-graph does the work, ddc is close to
MSVC. On array kernels it is several times behind, for two specific reasons:

1. **No auto-vectorisation.** MSVC vectorises matmul and reduce; ddc emits
   scalar code. On a reduction over a large array this alone accounts for most
   of a gap close to the vector width.
2. **Loads are opaque to the e-graph.** Loads are pinned effectful nodes with no
   alias information, so `p[i] + p[i]` still issues two loads: there is no
   redundant-load elimination and no store forwarding. In a reduction loop that
   is on the critical path.

The rest of the gap is phi and ABI moves, conservative register allocation and
scalar loop kernels.

## Methodology

`bench/run_bench.ps1` builds each program in `bench/` with ddc and `cl /O2`,
runs each executable `-Runs` times (3 by default), and reports the best time of
each, the ratio, and whether the outputs match. Every program prints a checksum,
so a mismatch shows that one compiler produced wrong code. Output verification
is not optional: an optimiser that produces fast wrong answers is trivially
constructible.

The script's best-of-three is a quick check. Numbers that are reported, or that
justify optimisation work, follow these rules, which the script does not apply
by itself:

1. **Medians of at least 15 runs.** Short-run timings vary with machine load;
   best-of-three is not stable enough to justify optimisation decisions.
2. **Alternate the executables** to limit run-order bias.
3. **Same machine, same session** for any before/after comparison. Numbers from
   different sessions are not comparable and are not presented as such.
4. **Record the machine.** The cost model is tuned for Zen 3; results elsewhere
   differ.
5. **Verify checksums every time.**

## Benchmark set

The set in `bench/` is too small to justify general claims. A benchmark is a
program whose output can be checked, not a microbenchmark.
