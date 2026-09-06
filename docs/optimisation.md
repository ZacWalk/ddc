# Optimisation Strategies

How ddc transforms SSA IR into fast machine code, why the passes are ordered
as they are, and how each stage works. For the full compiler pipeline and IR
representation see [design.md](./design.md); for benchmark methodology and
analysis see [performance.md](./performance.md); for measured timings see
[README.md](../README.md#where-it-stands).

## Architecture at a glance

Production compilers typically run dozens of destructive, in-place passes whose
ordering must be tuned by hand so one pass does not hide an opportunity from
another. ddc instead splits optimisation into three cooperative layers:

1. **Pre-saturation CFG and loop passes** (`src/opt.c`): structural transforms
   that change call boundaries, memory traffic, control flow, or loop
   iteration shape — things pure expression rewriting cannot express on its
   own.
2. **Equality saturation and global code motion** (`src/egraph.c`,
   `src/opt.c`): non-destructive algebraic rewriting, global value numbering,
   constant folding, two-stage DAG-aware extraction, dominator-based placement
   (LICM, PRE and CSE in one rule), register-pressure-aware intra-block
   scheduling, and branch folding.
3. **Backend instruction selection, allocation and layout** (`src/x64.c`,
   `src/i86.c`): folding addressing and loads into machine operands, branchless
   `cmovcc`, rotations, pure-SSE2 vector lowering, linear-scan register
   allocation with lifetime holes, leaf frame elision, and loop/branch layout.

### End-to-end pass order

```
SSA IR from lower.c
  │
  ├─ inline_module          (win64, -O1..-O3; once across the translation unit)
  │
  └─ for each function (opt_function):
       1. snapshot_take          safety checkpoint for dominance verification
       2. forward_loads          redundant loads & store forwarding (1st pass)
       3. if_convert             small pure if-triangles/diamonds -> IR_SELECT
       4. vectorize_loops        opt-in 128-bit baseline SSE2 (-msse2, -O2/-O3)
       5. reduce_strength        affine loop addresses -> pointer PHIs; pow2 div/rem
       6. unroll_loops           in-place 8x/4x/2x or 4x + remainder pre-loop
       7. forward_loads          clean up loads exposed by unrolling (2nd pass)
       8. e-graph import         hash-cons all pure values
       9. saturate               apply rewrite rules + congruence closure
      10. extract_best           Stage 1 tree cost + Stage 2 cross-root DAG cost
      11. global placement       earliest / latest / shallowest loop depth
      12. intra-block schedule   register-pressure-aware ordering
      13. verify_ssa_dominance   rollback to snapshot on failure
      14. ir_remove_dead_code    drop replaced and unused instructions
      15. fold_branches          constant branch folding + trivial PHI cleanup
  │
  └─ x64.c (win64) or i86.c (dos):
       address & load folding -> constant folding -> clobbers ->
       linear-scan allocation -> empty-trampoline pruning ->
       loop-head alignment -> frame layout & leaf elision -> emission
```

### Levels and target gating

| Option | Effect |
| --- | --- |
| `-O0` | Skips `opt_module` entirely; runs backend lowering directly on SSA IR. |
| `-O1`, `-O2` (default) | Full pipeline with e-graph budget `120,000` nodes, `32×` growth cap, `12` saturation rounds. |
| `-O3` | Raises the budget to `400,000` nodes, `128×` growth cap, `30` saturation rounds. |
| `-msse2` / `-mno-sse2` | Opt-in baseline SSE2 loop vectorisation on `win64` at `-O2`/`-O3` (off by default; rejected on `--target=dos`). |

On `--target=dos`, `opt_defaults` enables the e-graph, load forwarding and
branch folding, while disabling the 64-bit / `cmov` / code-size passes
(inlining, if-conversion, strength reduction, unrolling, 64-bit magic-number
division and SSE2 vectorisation) so code stays compact within DOS's 64 KiB
segment.

---

## Purity, pinning, and safety invariants

Every instruction is classified as **pure** or **effectful** by
`ir_inst_is_pure` (`src/ir.c`):

- **Effectful (pinned in program order):** `IR_LOAD`, `IR_STORE`, `IR_CALL`,
  `IR_MEMCPY`, `IR_MEMSET`, `IR_NOP`, terminators (`IR_JUMP`, `IR_BRANCH`,
  `IR_RETURN`, `IR_UNREACHABLE`), and any `IR_SDIV`/`IR_UDIV`/`IR_SREM`/
  `IR_UREM` whose divisor is not a provably non-trapping `IR_CONST` (divisor
  `0`, or `-1` for signed `sdiv`/`srem`, which can trap on `INT_MIN / -1`).
- **Pure (free to rewrite and float):** arithmetic, shifts, comparisons,
  conversions, selects, constants, addresses, vector operations, and integer
  divisions/remainders with a provably non-trapping constant divisor.

Keeping potentially trapping divisions pinned guarantees that equality
saturation, global code motion and if-conversion never hoist a division past a
zero-check such as `if (d != 0) q = a / d;`.

`opt_function` takes an `IrSnapshot` before modifying a function and checks
`verify_ssa_dominance` after rebuilding and scheduling. If an extraction ever
produces an illegal dominance relation, the pass restores the snapshot rather
than emitting invalid code.

---

## Pre-saturation passes

### 1. Inlining (`inline_module`)

Runs once per translation unit before any function is optimised, so every
inlined callee body is specialised to its caller's arguments.

- **Eligibility (`inline_size`, `call_matches`):** direct call to a function
  defined in the same unit, at most `48` IR instructions, non-variadic, no
  `IR_ARGS_ADDR`, non-self-recursive, entry block has no predecessors, at least
  one `IR_RETURN`, and exact argument/result IR type match.
- **Growth cap:** each caller may grow to at most `4 * inst_count + 64`
  instructions.
- **Effect on later passes:** inlining `rotate_left(v, 7)` exposes the constant
  shift counts `7` and `25` so the backend emits a single `rol`; inlining a
  helper with a constant array length exposes constant loop bounds to
  vectorisation, unrolling and branch folding. After inlining, `calls_others`
  is recomputed so a caller whose only calls were inlined becomes a leaf
  function eligible for frame-pointer elision.

### 2. Load forwarding (`forward_loads`)

Loads are opaque to the e-graph because memory may alias. `forward_loads`
performs lightweight, sound memory redundancy elimination both before
if-conversion/vectorisation and again after unrolling:

- Maintains a bounded per-block cache (16 entries) of `(addr, offset,
  type) -> value` entries.
- Propagates the cache across single-predecessor dominator edges (`preds.count
  == 1`), so a load in an `if` guard (`if (a[i] > m) m = a[i];`) forwards into
  the `then` arm without reloading `a[i]`.
- Matches addresses structurally (`same_address_expr`), recognising identical
  address trees (`p + sext(i) * 4`) even when lowered as distinct instruction
  ids before strength reduction.
- Conservatively clears the cache at any `IR_CALL`, `IR_MEMCPY`, `IR_MEMSET`,
  or `IR_FLAG_VOLATILE` access. An `IR_STORE` clears earlier entries and seeds
  the cache with its own stored value (store-to-load forwarding).
- Compacts eliminated `IR_NOP` placeholders out of every block immediately so
  `if_convert` and `vectorize_loops` see pure, nop-free arms and bodies.

### 3. If-conversion (`if_convert`)

Enabled on `win64` (`opt_defaults`), running up to 16 fixed-point rounds
converting small, pure control-flow diamonds and triangles into `IR_SELECT`
(disabled on `--target=dos`, where 8086/386 has no `cmov` and lowers
`IR_SELECT` back to branches):

- An arm (`block_is_pure_arm`) must have a single predecessor (the branching
  block), contain at most `6` instructions, have no `IR_PHI`s or effectful
  instructions, and end with an `IR_JUMP` to the join block.
- When both arms (diamond) or one arm (triangle) qualify and every PHI in the
  join block has a scalar type, the arm instructions are hoisted into the
  branching block and each join PHI becomes `IR_SELECT(cond, v_true, v_false)`.
- **Why it matters:** eliminates unpredictable branches (the backend lowers
  integer `IR_SELECT` to `cmovcc`) and collapses `if`-containing loop bodies
  (such as `max`/`min` and clamp loops) into single-chain bodies that
  `vectorize_loops` and `unroll_loops` can transform.

### 4. Opt-in SSE2 auto-vectorisation (`vectorize_loops`)

Enabled only when the user passes `-msse2` at `-O2` or `-O3` on `win64`, and
placed **before** `reduce_strength` and `unroll_loops` so array accesses still
have explicit index expressions and vectorised loops are not re-unrolled.

#### Target loops and vector types

Targets single-chain, unit-step (`step == 1`) counted loops tested with
`IR_SLT` or `IR_ULT` whose bound and initial counter are loop-invariant
(`vec_is_invariant`, hoisted if defined inside the header) and whose body has
no calls, volatiles, trapping divisions/remainders, or non-PHI live-outs.

| Scalar lane | Vector IR type | Lanes (`VF`) | Width |
| --- | --- | --- | --- |
| `i32` | `IRT_V4I32` | 4 | 128-bit |
| `i64` | `IRT_V2I64` | 2 | 128-bit |
| `f32` | `IRT_V4F32` | 4 | 128-bit |
| `f64` | `IRT_V2F64` | 2 | 128-bit |

#### Supported patterns

1. **Integer reductions (exact modulo `2^W`):**
   - Sum (`+`), bitwise (`&`, `|`, `^`) on `i32`/`i64`, and signed `min`/`max`
     on `i32` (recognised from `IR_SELECT` emitted by `if_convert`, matching
     equal constants by value as well as by id).
   - **Distributive factoring for sum reductions:** because two's-complement
     multiplication distributes exactly over addition modulo $2^{32}$ and
     $2^{64}$, an additive reduction of the form
     `total = total + expr * inv_weight + inv_bias` is decomposed into
     accumulating `expr` alone inside the vector loop, then computing
     `init + vhadd(v_acc) * inv_weight + vec_trips * inv_bias` once in
     `vec.post`. This eliminates per-iteration multiplies and biases even for
     64-bit integer reductions.
   - **Accumulator unrolling:** pure single-load single-reduction loops unroll
     `4×` (`4` independent XMM accumulators = `64` bytes / one cache line per
     iteration); other small reductions and small store loops unroll `2×` (`2`
     independent accumulators or `32` bytes per iteration).
   - Floating-point reductions are deliberately **not** reassociated so
     `-msse2` preserves bit-exact IEEE-754 results.
2. **Contiguous stride-1 store loops (`i32`, `i64`, `f32`, `f64`):**
   - Element-wise maps (`y[i] = y[i] + a * x[i]`, `c[i] = a[i] + b[i]`, clamp
     loops via `IR_VSMAX`/`IR_VSMIN`, bit shifts by constant, 2D `ikj` inner
     row updates `c[i*N+j] += t * b[k*N+j]`) execute the exact same IEEE-754
     or integer operation in every lane.
   - Loop-invariant scalars and provably non-aliasing invariant loads are
     hoisted and broadcast once in `vec.pre` via `IR_VSPLAT`.
   - **Alias safety:** each stride-1 load is compared against the store's affine
     address:
     - identical shape and displacement (`a[i] = a[i] * 2 + 1`): in-place safe,
       no runtime check;
     - identical shape with non-zero displacement (`a[i] = a[i - 1] + 1`):
       loop-carried dependence, rejected statically;
     - distinct underlying `IR_GLOBAL_ADDR` symbols or `IR_FRAME_ADDR` slots:
       disjoint statically, no runtime check;
     - otherwise (such as pointer parameters): emits a run-time non-overlap
       guard in `vec.check` verifying
       `(dst_start == src_start) || (dst_end <= src_start) || (src_end <= dst_start)`,
       falling back to the scalar loop on overlap.

#### Generated CFG and overflow-free trip count

```
preheader -> vec.guard (init < bound?)
                ├─ false ─────────────────────────────────────┐
                └─ true -> vec.check (trips >= step && alias?)│
                              ├─ false ───────────────────────┤
                              └─ true -> vec.pre              │
                                           └─ vec.body (loop) │
                                                └─ vec.post   │
                                                     └───────>▼
                                                           vec.rem -> header (original scalar loop)
```

Because `vec.guard` establishes `init < bound`, `trips = bound - init` is exact
in unsigned counter arithmetic even near `INT_MIN`/`INT_MAX`. `vec_trips =
trips & -vec_step` is a positive multiple of `vec_step`, so `vec.body` is a
bottom-tested loop that advances strength-reduced pointer PHIs directly and
terminates on `ptr0_next != end_ptr0`. The original loop remains unchanged as
both the `0..vec_step-1` remainder and the alias-fallback path. When `init` and
`bound` are constants, `fold_branches` simplifies the guards after saturation.

### 5. Strength reduction (`reduce_strength`)

Finds counted loops (`find_counters`: one preheader, one back edge, header
testing a signed `IR_SLT`/`IR_SLE` or unsigned `IR_ULT`/`IR_ULE` counter
stepping by a positive constant) and replaces affine memory addresses with
stepping pointer PHIs:

- **Affine decomposition (`decompose`):** expresses each load/store address as
  `constant + sum(scale_i * inv_term_i) + coeff * counter`. When a 32-bit
  expression is sign-extended (`IR_SEXT`), interval arithmetic (`value_bounds`)
  over constants and enclosing loop counters proves the inner 32-bit arithmetic
  cannot wrap before distributing `IR_SEXT` — never relying on signed overflow
  being undefined.
- **Address grouping (`same_shape`):** addresses that differ only by a constant
  displacement share a single pointer PHI (up to `6` pointer groups per loop),
  which the backend then folds into `[reg + disp]` memory operands.
- **Non-negative counter division/remainder:** when a signed counter is proved
  non-negative (`counter->low >= 0`), `counter / 2^k` and `counter % 2^k` fold
  directly to `IR_SHR` and `IR_AND` without signed rounding bias.

### 6. Loop unrolling (`unroll_loops`)

Runs after strength reduction (skipping loops already vectorised or serving as
a vector remainder):

- **Constant-multiple in-place unrolling:** when the constant trip count is a
  multiple of `8`, `4` or `2` and `body_size * factor <= 32`, collapses the
  loop chain into one block and duplicates only phi-dependent or memory-touching
  instructions `factor` times. Copies of `phi + const` chains are flattened to
  `phi + k*const` (`copy_renamed`) so iterations execute in parallel rather
  than forming serial chains.
- **Dynamic / non-multiple remainder unrolling:** for unit-step `<` loops with
  a loop-invariant bound where `body_size * 4 <= 32` (and constant trip counts
  `>= 8`), emits a `4×` unrolled pre-loop (`unroll.guard` -> `unroll.header` ->
  `unroll.body`) computing `main_bound = init + ((bound - init) & -4)` and
  falling into the original scalar loop for the final `0..3` iterations.

---

## Equality saturation

The core of ddc's scalar optimiser is a hash-consed e-graph (`src/egraph.c`)
driven by rewrite rules and a two-stage extractor (`src/opt.c`).

### E-graph mechanics (`egraph.c`)

- Every pure instruction is imported bottom-up into an e-class; effectful
  values, PHIs and parameters enter as `EOP_OPAQUE` leaves referencing their
  original IR id.
- Identical canonical `(op, type, children, imm, symbol)` tuples hash-cons into
  the same e-class immediately, giving global value numbering for free.
- **Constant analysis:** each e-class tracks `(has_const, const_value)` folded
  with unsigned host arithmetic and canonicalised to the IR width so folding
  never triggers signed host overflow. Merging two classes propagates constants
  across equivalences automatically.
- **Congruence closure (`egraph_rebuild`):** after each rewrite round,
  canonicalises child class ids, merges congruent parents, and marks superseded
  duplicates non-canonical (`node_canonical = 0`) so each class's node list
  stays deduplicated and subsequent rewrite rounds visit only canonical nodes.

### Rewrite rules (`apply_rules`)

Matches across all canonical nodes in a child e-class (`collect_class_nodes`)
rather than only the first node, so earlier merges never mask a pattern:

- **Arithmetic & algebraic identities:** commutativity, bounded associativity
  for `IR_ADD`, constant reassociation `(x + c1) + c2` and `(x * c1) * c2`,
  cancellation `(x + y) - y -> x`, distributivity `x * (y + z) -> x*y + x*z`,
  factoring `(a * x) + (b * x) -> (a + b) * x`, `(x * c) ± x -> x * (c ± 1)`,
  negation/subtraction bridging `x - y <-> x + (-y)` and `-(x - y) -> y - x`.
- **Strength rewrites:** `x + x -> x << 1`, `x * 2^k <-> x << k`,
  `x * (2^k ± 1) -> (x << k) ± x`, combined shifts `(x << c1) << c2` /
  `(x >> c1) >> c2` (guarding total shift count `< bits`).
- **Bitwise & comparison rules:** idempotence, absorption `(x | y) & x -> x`
  and `x | (x & y) -> x`, factoring `(x & y) | (x & z) -> x & (y | z)`, double
  `not`, `x ^ -1 -> ~x`, reflexive comparisons (`x == x -> 1`, `x < x -> 0`),
  and constant/identical-branch `IR_SELECT` folding.
- **32-bit constant division and remainder (`win64`):** signed division by
  $2^k$ lowers to a biased shift (`divide_by_shifting`); any other constant
  divisor $d \ge 2$ lowers to 64-bit multiplication by a Granlund-Montgomery
  magic multiplier (`divide_by_multiplying`), with `x % d` rewritten as
  `x - (x / d) * d` so quotient and remainder share the same multiply class.
- Vector-typed e-nodes skip scalar algebraic rules (avoiding invalid scalar
  constants on vector types) while still benefiting from hash-consing CSE and
  global code motion.

### Budgets and saturation

`saturate` runs until either a round adds no nodes and performs no merges
(fully saturated), `max_iterations` is reached, or the node budget is hit. The
effective node cap is `min(max_nodes, initial_nodes * node_growth + 4096)` so
large sums cannot trigger combinatorial blowup. When full, `egraph_add` rejects
new expressions outright rather than corrupting equivalences.

### Two-stage cost- and DAG-aware extraction (`extract_best`)

The cost model (`opt_op_cost`) approximates AMD Zen 3 latency/issue costs:

| Operations | Cost |
| --- | --- |
| `arg`, `phi` | 0 |
| `const`, `fconst`, `global`, `frame`, `add`, `sub`, `and`, `or`, `xor`, `neg`, `not`, shifts, `sext`/`zext`/`trunc`/`bitcast`, `fneg`, `vzero`, `vshl`/`vshr`/`vsar` | 1 |
| integer comparisons, `select`, `store`, `vsplat` | 2 |
| scalar `mul`, `fadd`, `fsub`, float comparisons | 3 |
| `fmul`, float/int conversions | 4 |
| `load`, `vsmax`/`vsmin`, `vhadd`/`vhand`/`vhor`/`vhxor` | 5 |
| `v4i32` `mul` | 7 |
| `vhmax`/`vhmin` | 10 |
| `fdiv` (`f32` / `f64`) | 11 / 14 |
| `sdiv`/`udiv` (`i32` / `i64`) | 16 / 30 |
| `srem`/`urem` (`i32` / `i64`) | 18 / 32 |
| `call`, `memcpy`, `memset` | 20 |

Extraction runs in two stages:

1. **Stage 1 — Fixed-point tree extraction with recurrence-latency tie-breaking:**
   iterates until every class's chosen node settles. Among nodes of equal tree
   cost, it minimises `(phi_depth, phi_latency)` where `phi_depth` is the
   deepest loop depth of any `IR_PHI` the expression depends on and
   `phi_latency` is the critical-path latency from that phi (or, when no phi is
   involved, from the program-order arrival time of opaque inputs such as
   loads). This automatically pulls loop-invariant or already-ready subterms
   off the loop-carried recurrence (`(total + x) + c -> total + (x + c)`) and
   reduces unrolled products as they arrive instead of keeping all of them
   live.
2. **Stage 2 — Cross-root DAG-cost refinement:** tree extraction overcharges
   shared subexpressions because it pays for a shared child once per parent —
   for instance, `x % 251` rewritten as `x - (x / 251) * 251` shares `x` and
   can appear pricier than `srem` under pure tree cost when expanded, or
   duplicate subexpressions across roots look equally cheap to recompute.
   Stage 2 counts demand (`parents[]`) across all pinned roots, evaluates each
   candidate node by deduplicated DAG cost (`dag_node_cost`, charging already
   demanded classes zero marginal cost after verifying acyclicity with
   `reaches_class`), and updates classes until fixed point.

### Global code motion and intra-block scheduling

Because pure extracted expressions have no block yet, placement assigns each
one a block in three steps:

1. **Earliest legal block (`compute_earliest`):** deepest dominator-tree block
   among all operands (entry block if none).
2. **Latest legal block (`compute_latest`):** dominator-tree lowest common
   ancestor (`ir_dom_lca`) of every use (for a PHI input, the corresponding
   predecessor block).
3. **Optimal block (`pick_block`):** walks up the dominator chain from `latest`
   to `earliest` and picks the block with the **smallest `loop_depth`** (the
   shallowest loop, preferring closer to `latest` on ties to shorten live
   ranges).

This single rule subsumes **LICM** (hoisting invariants out of loops), **PRE**
(avoiding redundant computation on hot paths), and **CSE** (materialising each
extracted e-class once).

Within each block, `Scheduler` places pure instructions just before the first
pinned consumer that needs them, **except** when all of a pure instruction's
operands are already emitted and it is the last local reader of a block-local
value (`schedule_drain`). Emitting it immediately frees that operand's register
rather than holding loaded values across an unrolled loop body until the back
edge.

### Post-saturation branch folding (`fold_branches`)

After dominance verification and dead-code elimination, `fold_branches` runs a
fixed-point pass turning branches on known `IR_CONST` conditions (or with
identical targets) into `IR_JUMP`, recomputing reachability, dropping
unreachable PHI predecessors, and collapsing trivial PHIs. This eliminates
vector/unroll guard branches and dead remainder paths whenever loop bounds are
compile-time constants.

---

## Backend optimisations

Both the MASM and `--direct-coff` x86-64 backends (`src/x64.c`) share the same
instruction selection, register allocation, and layout passes (for the 16-bit
DOS backend's register passing and branch shortening see
[design.md](./design.md#the-dos-backend)):

- **Complex addressing (`select_addresses`):** matches `base + index*scale +
  disp` (scales `1, 2, 4, 8`, signed 32-bit displacement) for loads, stores, and
  64-bit `lea`. Three-address 32-bit additions (`dst = a + b` or `a + imm` with
  `dst != a, b`) lower to single 32-bit `lea r32, [...]` instructions.
- **Memory-operand folding (`can_fold_load_into`):** single-use, same-block,
  non-volatile scalar loads (4- or 8-byte) with no intervening store, call,
  block memory op or volatile barrier fold directly into memory operands of
  `add`, `sub`, `and`, `or`, `xor`, `imul`, `movsx`/`movzx`/`movsxd`, and
  scalar SSE `addss`/`addsd`/`subss`/`subsd`/`mulss`/`mulsd`/`divss`/`divsd`.
  128-bit vector loads are intentionally never folded into SSE2 ALU memory
  operands because those require 16-byte alignment, whereas `movdqu` never
  faults on unaligned pointers.
- **Fused comparisons, branchless selects and rotations:** comparisons feeding
  an `IR_BRANCH` or integer `IR_SELECT` are fused into `cmp` + `jcc`/`cmovcc`
  without materialising `0`/`1`. Both constant and variable-count rotations
  `(x << c) | (x >> (w - c))` lower to one `rol`.
- **Constant & immediate encodings:** constants stay out of registers via
  32-bit immediates, 3-operand `imul reg, reg, imm` (in both MASM and direct
  COFF), and `xor r32, r32` for zeroing.
- **Pure-SSE2 vector lowering (`emit_vector`):** shared across MASM and
  `--direct-coff`; uses strictly baseline SSE2 (`movdqu`, `movdqa`, `paddd`/
  `psubd`/`paddq`/`psubq`, `pand`/`pandn`/`por`/`pxor`, `pslld`/`psrld`/
  `psrad`/`psllq`/`psrlq`/`psrldq`, `pshufd`, `punpckldq`/`punpcklqdq`,
  `addps`/`subps`/`mulps`/`divps`, `addpd`/`subpd`/`mulpd`/`divpd`, `shufps`).
  `v4i32` multiply decomposes via `pmuludq` on even/odd lanes and skips
  shifting the right-hand operand when it is an `IR_VSPLAT`; signed `v4i32`
  min/max lower to a 5-instruction `pcmpgtd` + `pand`/`pandn`/`por` sequence
  when register-allocated.
- **Linear-scan register allocation with holes (`allocate_registers`):** tracks
  disjoint live ranges per value (instruction `i` uses and defines at position
  `2i + 1`; live-ins start at the even position before a block), weights spill
  costs by $8^{\text{loop\_depth}}$, enforces fixed-register clobbers
  (`rax`/`rdx` for division, `rcx` for variable shifts, volatile regs at
  calls), coalesces two-address operands, PHIs and ABI registers, reserves
  `r10`/`r11`/`xmm4`/`xmm5` as spill scratch, rematerialises frame/global
  addresses instead of spilling them, and allocates 16-byte aligned slots for
  vector spills.
- **Control flow and frames:**
  - Critical-edge splitting isolates PHI copies onto dedicated edges, followed
    by fixed-point empty-trampoline pruning (`prune_empty_trampolines`) that
    removes any split block whose PHI copies coalesced away so loop back-edges
    jump directly to the loop head.
  - Back-edge test repetition (`repeats_test`) copies a header-only comparison
    onto the latch jump so loops execute a single conditional branch per
    iteration.
  - Backward branch targets (loop heads) are aligned on 16-byte boundaries
    (`ALIGN 16`).
  - Leaf functions with no calls, stack slots, spills, or callee-saved
    registers omit the `push rbp; mov rbp, rsp` prologue and epilogue
    (`omit_frame`).

---

## How the passes compose: three walkthroughs

### `bench/reduce.c` with `-O2 -msse2`

```c
for (index = 0; index < count; index = index + 1) {
    int weight = scale * bias + scale * 8 - scale;
    total = total + values[index] * weight + (scale * bias);
}
```

1. `inline_module` inlines `reduce` into `main`, exposing `count = 65536`.
2. `vectorize_loops` recognises the `i32` sum reduction, proves `weight` and
   `scale * bias` are loop-invariant, factors `* weight` and `+ (scale * bias)`
   out to `vec.post`, and emits a `4×` unrolled pure-SSE2 loop accumulating 16
   `int`s (`64` bytes) per iteration into four XMM registers.
3. Saturation simplifies `scale * 8 - scale` and hoists invariant setup out of
   the loop; `fold_branches` folds away the constant `0 < 65536` and
   `16 <= 65536` guards.
4. `x64.c` coalesces all loop PHIs into `xmm0..xmm3` and `rsi`, prunes the
   empty critical-edge trampoline, aligns the loop head, and emits an
   11-instruction loop body (`4× movdqu`, `4× paddd`, `lea`, `cmp`, `jne`).

### `bench/matmul.c` (scalar `-O2`)

1. `reduce_strength` proves `i * 64 + k` and `k * 64 + j` never wrap in 32 bits
   and replaces both array addresses with two stepping pointers (`+4` and
   `+256` bytes per `k`).
2. `unroll_loops` unrolls the `k` loop `4×` in place with flat displacements
   (`+0/+4/+8/+12` and `+0/+256/+512/+768`).
3. Saturation extracts the four products in arrival order (`((p0 + p1) + p2) +
   p3`) so the scheduler folds each product into the running sum immediately
   instead of holding all four live.
4. `x64.c` folds every column load directly into `imul reg, DWORD PTR [...]`
   and keeps the entire inner loop spill-free.

### `if (a[i] > m) m = a[i];` (with `-O2` or `-O2 -msse2`)

1. `forward_loads` sees `a[i]` loaded in the guard and structurally matches the
   reload in the `then` arm, forwarding the first load and compacting away the
   `IR_NOP`.
2. `if_convert` sees the now-pure `then` arm and collapses the diamond into
   `m = select(m < x, x, m)`.
3. Without `-msse2`, `x64.c` fuses `m < x` into `cmp` + branchless `cmovg`.
   With `-msse2`, `vectorize_loops` matches the signed `i32` max reduction and
   emits a `4×` unrolled pure-SSE2 `pcmpgtd` + bitwise-select vector loop.
