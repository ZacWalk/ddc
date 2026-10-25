# Performance

## The goal, stated honestly

> **Target:** generated code at least as fast as `cl /O2` on the benchmark set.

This is a target. It is not the current position, and documents that describe it
should not imply otherwise.

## Where it actually stands

Current measured figures live in the
[top-level README](../README.md#where-it-stands) — one table, one owner.

The *shape* of the result is what matters here, and it is encouraging rather
than discouraging:

- **On straight-line scalar code, ddc is close to MSVC.** That is the case where
  the e-graph does the work, and it validates the central thesis.
- **On array kernels, ddc is several times behind.** This is not a subtle
  instruction-selection deficit; it is dominated by two specific, known gaps,
  both tracked in [todo.md](./todo.md#phase-9--optimiser).

## Why the array kernels lose

### 1. No auto-vectorisation

MSVC vectorises both matmul and reduce. ddc emits scalar code. On a reduction
over a large array this alone accounts for most of a 4× gap — it is close to the
vector width.

Auto-vectorisation is the single largest lever on these two benchmarks. It is
also the one most likely to benefit from the e-graph approach rather than being
a straight port of conventional techniques: vectorisation decisions interact
badly with instruction selection in a pass pipeline, which is exactly the
phase-ordering problem equality saturation exists to attack.

### 2. Loads are opaque to the e-graph

`p[i] + p[i]` still issues two loads. There is no redundant-load elimination and
no store forwarding, because loads are pinned effectful nodes with no alias
information. For a reduction loop this is directly on the critical path.

It is also a prerequisite for vectorisation being worthwhile: there is little
point vectorising loads that should not exist.

## Milestones

Rather than a single "beat MSVC" goal, which is unfalsifiable until it happens:

| Milestone | Definition |
| --- | --- |
| M1 | No benchmark worse than 2.00× |
| M2 | Geometric mean under 1.50× |
| M3 | At least one benchmark under 1.00× |
| M4 | Geometric mean under 1.00× |
| M5 | No benchmark worse than 1.00× |

M1 requires closing reduce; M2 requires vectorisation.

## Methodology

`bench/run_bench.ps1` builds the same sources with ddc and `cl /O2`, **verifies
the outputs match**, and reports the ratio. Output verification is not optional
— an optimiser that produces fast wrong answers is trivially constructible.

Rules for reported numbers:

1. **Medians of at least 15 runs.** Short-run timings vary with machine load;
   best-of-three is not stable enough to justify optimisation decisions.
2. **Alternate the executables** within a run to limit run-order bias.
3. **Same machine, same session** for any before/after comparison. Numbers from
   different sessions are not comparable and should not be presented as such.
4. **Record the machine.** Cost models are tuned for Zen 3; results elsewhere
   will differ.
5. **Verify checksums every time.**

## Recorded experiments

Same-machine comparisons behind the current figures in the README.

| Change | hashmix | matmul | reduce | Notes |
| --- | --- | --- | --- | --- |
| Addressing-mode selection | 133.8 → 133.3 ms | 161.8 → 128.7 ms (−20.5%) | 80.8 → 65.7 ms (−18.7%) | best of three; `c[i]` went from seven instructions to three |
| Register coalescing | 149.1 → 143.2 ms (−4.0%) | 135.4 → 126.9 ms (−6.3%) | 66.9 → 66.4 ms | medians of 15; register-to-register `mov`/`movaps` fell from 43 to 26, 40 to 26 and 46 to 32 |

The two rows used different methods, so their absolute times are not
comparable with each other; each row's before and after are.

## Benchmark set

The set is too small to justify general claims and should grow to cover:

- scalar integer and bit manipulation
- dense loop nests
- reductions
- string and byte processing
- pointer-chasing / linked structures
- branch-heavy control flow (parsing, state machines)
- struct-heavy code once aggregates by value are supported
- floating-point numeric kernels

Coverage is tracked in [todo.md](./todo.md#phase-9--optimiser). Each addition
should be a program whose *outputs* can be checked, not a microbenchmark.

## Relationship to the analysis work

Optimisation and analysis draw on the same machinery, which is what makes the
combined goal in [strategy.md](./strategy.md) coherent rather than a split of
effort:

- Better alias analysis improves redundant-load elimination **and** enables
  provable null/out-of-bounds diagnostics.
- Richer e-graph analyses improve constant folding **and** produce the evidence
  that tier-3 diagnostics cite.
- A stronger cost model improves extraction **and** makes optimisation decisions
  explainable.

Work that improves the e-graph pays into both goals. Work that only improves the
front end pays into neither, which is why front-end work is explicitly budgeted
as enabling work in [todo.md](./todo.md).
