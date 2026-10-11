# Optimisation

How ddc's optimiser turns the SSA IR into fast code: the passes, their order, and which run on which target. The
pipeline around the optimiser and the IR are in [design.md](design.md), the benchmarks in
[performance.md](performance.md), and the measured timings in the [README](../README.md#where-it-stands).

The optimiser works in three layers:

1. **Passes before saturation** (`src/opt.c`) change what rewriting expressions cannot: call boundaries, memory
   traffic, control flow and the shape of loops.
2. **Equality saturation and placement** (`src/egraph.c`, `src/opt.c`) rewrite expressions without destroying them,
   numbering values and folding constants on the way, extract the cheapest form of each value, place it in the
   shallowest legal loop and order each block.
3. **The backends** (`src/x64.c`, `src/i86.c`) fold addresses and loads into operands, select instructions, allocate
   registers and lay out blocks and frames.

## Pass order

```
SSA IR from lower.c
  │
  ├─ expand_block_calls       short memcpy and memset calls -> block operations (win64, -O1 and above)
  ├─ inline_module            once per translation unit (win64, -O1 and above)
  │
  └─ opt_function, for each function:
       1. snapshot_take          a copy of the function to return to
       2. forward_loads          redundant loads and store-to-load forwarding
       3. thread_jumps           jumps to a test already decided -> jumps to its outcome
       4. if_convert             small pure triangles and diamonds -> IR_SELECT
       5. vectorize_loops        SSE2 loop vectorisation (-msse2 at -O2 and -O3)
       6. reduce_strength        affine loop addresses -> stepping pointer phis
       7. unroll_loops           8x, 4x or 2x in place, or a 4x pre-loop before the original
       8. forward_loads          the loads unrolling exposes
       9. import                 every pure value into the e-graph
      10. saturate               rewrite rules and congruence closure
      11. extract_best           the cheapest node of each class
      12. materialise            the chosen expressions, as instructions
      13. placement              a block for each new instruction
      14. schedule               the order within each block
      15. verify_ssa_dominance   on failure, snapshot_restore
      16. ir_remove_dead_code
      17. fold_branches          constant branches and trivial phis
  │
  └─ x64.c for win64, i86.c for dos (Backend optimisations)
```

Steps 3 to 7 run when their options are on ([Levels and target gating](#levels-and-target-gating)). When verification
fails, `snapshot_restore` returns the function to its state as `opt_function` began, inlined but untouched by its own
passes, and steps 16 and 17 do not run.

## Levels and target gating

`opt_defaults` sets the options for a level and a target:

| Option | Effect |
| --- | --- |
| `-O0` | Nothing changes: `opt_function` returns at once, and inlining needs `-O1` or above. |
| `-O1`, `-O2` (default) | The whole pipeline, with an e-graph budget of 120,000 nodes, 32x growth and 12 rounds. |
| `-O3` | A budget of 400,000 nodes, 128x growth and 30 rounds. |
| `-msse2`, `-mno-sse2` | SSE2 loop vectorisation on win64 at `-O2` and `-O3`, on or off; off by default. |

The e-graph, load forwarding and branch folding run on both targets. The other passes run on win64 alone, for the
reasons `opt_defaults` gives:

- inlining (callees of up to 48 instructions) and unrolling (up to 32) trade size for speed, and a DOS `.COM` keeps
  its code and data in 64 KB;
- jump threading and short block operations are tuned for the x86-64 backend, which moves short blocks through a
  vector register;
- the DOS target has no `cmov`, so an `IR_SELECT` would become branches again;
- strength reduction widens 32-bit indices into 64-bit addresses, and division by a constant multiplies through a
  64-bit product: only a 64-bit target computes either.

`--target=dos` rejects `-msse2`, and the library (`src/api.c`) never turns vectorisation on.

## Purity, pinning, and safety invariants

`ir_inst_is_pure` (`src/ir.c`) divides instructions in two:

- **Effectful**, kept in program order: `IR_LOAD`, `IR_STORE`, `IR_CALL`, `IR_MEMCPY`, `IR_MEMSET`, `IR_NOP`, the
  terminators (`IR_JUMP`, `IR_BRANCH`, `IR_RETURN`, `IR_UNREACHABLE`), and any `IR_SDIV`, `IR_UDIV`, `IR_SREM` or
  `IR_UREM` whose divisor is not a constant that cannot trap. Zero traps, and so does `-1` as a signed divisor, on
  `INT_MIN / -1`. The divisor is read at the division's own width, so `(int)4294967295u` is `-1` too.
- **Pure**, free to rewrite and move: arithmetic, shifts, comparisons, conversions, selects, constants, addresses,
  vector operations, and divisions by a constant that cannot trap.

A division that may trap stays where it is, so neither saturation, placement nor if-conversion moves it above a test
such as `if (d != 0) q = a / d;`. Phis and arguments are pure, but enter the e-graph as opaque leaves, as effectful
values do, and so stay where they are.

## Pre-saturation passes

### Short block calls (`expand_block_calls`)

Runs first in `opt_module`. A direct call of `memcpy`, or of `memset` with a zero byte, becomes `IR_MEMCPY` or
`IR_MEMSET` when its size is a constant from 1 to 128 (`IR_SMALL_BLOCK`), its pointers have pointer types and the
unit does not define the function itself. The backend emits a short one in line
([Backend optimisations](#backend-optimisations)), and the function that made the call may become a leaf.

### 1. Inlining (`inline_module`)

Runs once per translation unit, before any function is optimised, so each inlined body is specialised to its caller's
arguments.

- **What it inlines** (`inline_size`, `call_matches`): a direct call, neither variadic nor `noreturn`, to a function
  defined in the same unit with at most 48 IR instructions. The callee is not variadic, does not call itself, takes no
  `IR_ARGS_ADDR`, has an entry block without predecessors and at least one return, each with a value unless it returns
  void; the call's arguments and result match its IR types exactly.
- **How far a caller grows**: to at most `4 * inst_count + 64` instructions.
- **What it exposes**: inlining `rotate_left(v, 7)` makes both shift counts constants, so the backend emits one `rol`;
  a constant argument can give vectorisation, unrolling and branch folding a constant loop bound. The inliner then
  recomputes the caller's `calls_others` and `max_call_args`, so a caller whose calls were all inlined becomes a leaf
  that may omit its frame.

### 2. Load forwarding (`forward_loads`)

Loads are opaque to the e-graph, because memory may alias. `forward_loads` removes redundant loads, before
if-conversion and vectorisation and again after unrolling:

- It keeps a cache of 16 `(address, offset, type) -> value` entries per block, evicting the oldest.
- A block whose one predecessor comes before it in reverse postorder inherits that predecessor's cache, so the load in
  `if (a[i] > m) m = a[i];` forwards into the `then` arm.
- `same_address_expr` matches addresses by their structure, to a depth of 8, so `p + sext(i) * 4` built twice is one
  address. It follows constants, frame, argument and global addresses, `ADD` and `MUL` in either order, `SUB`, `SHL`,
  `SEXT` and `ZEXT`.
- A call, `IR_MEMCPY`, `IR_MEMSET` or volatile access empties the cache. A store empties it and enters itself, so a
  later load of the same address takes the stored value.
- It removes the `IR_NOP`s it leaves, so `if_convert` and `vectorize_loops` see arms and bodies without them, and then
  removes dead code.

### 3. Jump threading (`thread_jumps`)

`a || b` as a condition is a phi of `1` and `b` and a branch on it, and an inlined predicate returns constants that its
caller tests again. Coming from a block that gives the phi a constant, the branch always goes the same way, so on
win64 `thread_jumps` sends that block straight to the outcome:

- The testing block (`tested_phi`) holds only phis, constants and at most one `==` or `!=` of a phi with a constant,
  ends in a branch on it, and makes no value read outside it.
- It is not a loop header, because going round one would give the loop a second entry.
- A jump is not moved where it would make a second edge between the same two blocks, whose phi inputs could not be
  told apart.

It repeats up to 16 times, so a chain of `&&` and `||` threads through. It runs before if-conversion, which would turn
the phi into an `IR_SELECT` of constants.

### 4. If-conversion (`if_convert`)

On win64, `if_convert` turns small pure triangles and diamonds into `IR_SELECT`, in up to 16 rounds:

- An arm (`block_is_pure_arm`) has the branching block as its only predecessor, at most 6 instructions, no phi and
  nothing effectful, and ends in a jump to the join block.
- When the arms qualify, and every phi in the join block has a type and an input of that type from each side, the
  arms' instructions move into the branching block and each phi becomes `IR_SELECT(condition, if_true, if_false)`.
- The backend lowers an integer `IR_SELECT` to `cmovcc`, so the branch goes; and a loop body with an `if`, such as a
  `max`, `min` or clamp, becomes the single chain of blocks that `vectorize_loops` and `unroll_loops` transform.

### 5. Opt-in SSE2 auto-vectorisation (`vectorize_loops`)

Runs only with `-msse2` at `-O2` or `-O3` on win64. It comes before `reduce_strength` and `unroll_loops`, so array
accesses still have their index expressions and a vectorised loop is not unrolled again.

#### The loops it takes

A counted loop with step 1, tested with `IR_SLT` or `IR_ULT` against a bound that, like the counter's start, is
loop-invariant (`vec_is_invariant`). The body is a single chain of blocks of at most 64 instructions, with no phi,
call, volatile access, trapping division or vector value, and nothing defined in the loop but the header's phis is
used after it. It stores at most once, and its loads, store and reductions share one lane type:

| Scalar lane | Vector IR type | Lanes |
| --- | --- | --- |
| `i32` | `IRT_V4I32` | 4 |
| `i64` | `IRT_V2I64` | 2 |
| `f32` | `IRT_V4F32` | 4 |
| `f64` | `IRT_V2F64` | 2 |

Every vector is 128 bits. A loop has at most 16 stride-1 loads, 16 invariant loads, 4 reductions, 8 pointer groups
and 32 vector operations.

#### Reductions

- **Integer reductions**, exact modulo `2^W`: sums and `&`, `|` and `^` on `i32` and `i64`, and signed `min` and `max`
  on `i32`, matched from the `IR_SELECT`s `if_convert` makes. Floating-point reductions are not vectorised, so
  `-msse2` gives the same results as scalar code.
- **Factored sums**: multiplication distributes exactly over addition modulo `2^W`, so in a sum whose added term is a
  value times a loop-invariant factor plus loop-invariant terms, the vector loop adds up the value alone. `vec.post`
  multiplies the total by the factor once and adds the invariant terms times the vector trip count.
- **Accumulators** start as zero for `+`, `|` and `^`, as all ones for `&`, and as the initial value for `min` and
  `max`.

The body is unrolled with independent accumulators or stores: 4x when the loop has no store, one reduction, one
pointer group and at most 2 operations; 2x when it has no store, at most 2 reductions and 12 operations, or one store,
no reduction, at most 3 groups and 6 operations; otherwise not at all.

#### Store loops

An element-wise map such as `y[i] = y[i] + a * x[i]` or `c[i] = a[i] + b[i]` performs the scalar operation in each
lane: `+`, `-`, `&`, `|` and `^` on `i32` and `i64`, `*` on `i32`, shifts by a constant (arithmetic right shifts on
`i32` only), the four float operations, and `i32` `min` and `max`. Loop-invariant values, and invariant loads proved
not to alias the store, are hoisted and broadcast once in `vec.pre` with `IR_VSPLAT`.

Each stride-1 load is checked against the store's affine address:

- the same address (`a[i] = a[i] * 2 + 1`) is safe in place;
- the same base at another displacement (`a[i] = a[i - 1] + 1`) carries a dependence, and the loop is rejected;
- distinct globals or frame slots cannot overlap;
- anything else, such as two pointer parameters, gets a run-time test in `vec.check`, that the store and load ranges
  start together or do not overlap, and runs the scalar loop when it fails.

#### The vector loop and its trip count

```
preheader -> vec.guard (init < bound?)
                ├─ false ─────────────────────────────────────┐
                └─ true -> vec.check (step <= trips, no alias?)│
                              ├─ false ───────────────────────┤
                              └─ true -> vec.pre              │
                                           └─ vec.body (loop) │
                                                └─ vec.post   │
                                                     └───────>▼
                                                           vec.rem -> header (the original loop)
```

`vec.guard` establishes `init < bound`, so `trips = bound - init` is exact in unsigned arithmetic even near the
type's limits. `vec_trips = trips & -vec_step` is a positive multiple of `vec_step`, so `vec.body` is a bottom-tested
loop that steps its pointer phis and ends when the first reaches its end. The original loop runs the remaining
iterations, and runs the whole loop when `vec.check` fails. With a constant `init` and `bound`, `fold_branches` removes
the tests after saturation.

### 6. Strength reduction (`reduce_strength`)

`find_counters` finds counted loops: one preheader, one back edge, and a header that tests a counter phi with
`IR_SLT`, `IR_SLE`, `IR_ULT` or `IR_ULE`, stepping by a constant from 1 to `0x40000000`. `reduce_strength` then
replaces the loop's affine memory addresses, up to 16 of them, with stepping pointer phis:

- **Affine decomposition** (`decompose`) writes each address as a constant, plus loop-invariant terms times their
  scales, plus a coefficient times the counter. A sign-extended 32-bit expression is distributed only when interval
  arithmetic (`value_bounds`) over constants and enclosing counters proves its 32-bit arithmetic cannot wrap; it never
  relies on signed overflow being undefined.
- **Grouping** (`same_shape`): addresses that differ by a constant displacement share one pointer phi, up to 6 groups
  a loop, and the backend folds the displacements into `[reg + disp]` operands.
- **Division of a counter**: when a signed counter is proved non-negative, `counter / 2^k` and `counter % 2^k` become
  `IR_SHR` and `IR_AND`, without the rounding correction a negative value would need.

### 7. Loop unrolling (`unroll_loops`)

Runs after strength reduction, and skips the loops `vectorize_loops` transformed. Its size is the count of
instructions that differ between copies: those that depend on a phi or have an effect.

- **In place**: when a constant trip count is a multiple of 8, 4 or 2, and size times that factor is at most 32, the
  loop's chain becomes one block with the differing instructions repeated. `copy_renamed` folds `phi + c` chains into
  `phi + k * c`, so the copies step straight from the header's phis instead of forming one serial chain.
- **With a remainder**: otherwise, for a step-1 `IR_SLT` or `IR_ULT` loop with an invariant bound, a size of at most 8
  and a trip count unknown or at least 8, a 4x pre-loop (`unroll.guard`, `unroll.header`, `unroll.body`) runs to
  `init + ((bound - init) & -4)`, and the original loop runs the last 0 to 3 iterations.

## Equality saturation

The scalar optimiser is a hash-consed e-graph (`src/egraph.c`), driven by rewrite rules and an extractor in
`src/opt.c`.

### The e-graph

- Every pure instruction is imported bottom-up into an e-class. Effectful values, phis and arguments enter as
  `EOP_OPAQUE` leaves that name their IR instruction.
- Nodes with the same canonical operation, type, children, immediate and symbol share a class at once: global value
  numbering, for nothing.
- **Constants**: each class records whether it is constant and its value, folded in unsigned arithmetic and
  sign-extended from the IR width, so folding never overflows a signed host integer. Merging two classes carries the
  constant across. A fold refuses an operation C leaves undefined: a shift count outside the width, a division by zero,
  and the most negative value divided by -1, at the operation's width (`src/constant.c`). The processor computes
  those, so the same program gives the same result at every `-O`. An overflowing left shift folds to the bits the
  processor produces, which is what it computes at run time.
- **Congruence closure** (`egraph_rebuild`): after each round of rewrites, it canonicalises child classes, merges
  congruent parents, and marks the duplicates non-canonical, so each class's node list has no duplicates and later
  rounds visit canonical nodes alone.

### Rewrite rules (`apply_rules`)

A rule matches any canonical node of a child class (`collect_class_nodes`, up to a limit of 4 to 24 nodes per rule),
not only the first, so an earlier merge never hides a pattern. Vector-typed nodes take no rules, but still share
classes and move with placement.

- **Arithmetic**: commutativity, associativity of `IR_ADD`, `(x + c1) + c2` and `(x * c1) * c2` with the constants
  combined, `(x + y) - y -> x`, `x * (y + z) -> x*y + x*z`, `(a * x) + (b * x) -> (a + b) * x`,
  `(x * c) - x -> x * (c - 1)`, `x - y <-> x + (-y)`, `-(x - y) -> y - x`, and double negation.
- **Shifts and multiplication**: `x + x -> x << 1`, `x * 2^k <-> x << k`, `x * (2^k ± 1) -> (x << k) ± x`, and
  `(x << c1) << c2` and `(x >> c1) >> c2` combined while the total is less than the width.
- **Bitwise and comparisons**: idempotence, `(x | y) & x -> x`, `x | (x & y) -> x`,
  `(x & y) | (x & z) -> x & (y | z)`, double `not`, `x ^ x -> 0`, `x ^ -1 -> ~x`, `x == x -> 1`, `x < x -> 0`, and an
  `IR_SELECT` on a constant or between equal values.
- **Unsigned division and remainder by a power of two** become a shift and a mask, on every target.
- **32-bit division by a constant**, on win64: a signed division by `2^k` becomes a biased shift
  (`divide_by_shifting`); another divisor becomes a 64-bit multiplication by a Granlund-Montgomery magic number
  (`divide_by_multiplying`). `x % d` becomes `x - (x / d) * d`, sharing the quotient's multiplication.

### Budgets and saturation

`saturate` runs until a round adds no node and merges no class, until `max_iterations` rounds, or until the node
budget is spent. The budget is `min(max_nodes, nodes after import * node_growth + 4096)`, since associativity and
commutativity alone give a long sum every order of its terms. When the budget is spent, `egraph_add` refuses new
nodes rather than corrupting the classes.

### Two-stage cost- and DAG-aware extraction (`extract_best`)

The cost model (`opt_op_cost`) approximates the latencies and issue costs of AMD Zen 3:

| Operations | Cost |
| --- | --- |
| `arg`, `phi` | 0 |
| `const`, `fconst`, `global`, `frame`, `add`, `sub`, `and`, `or`, `xor`, `neg`, `not`, shifts | 1 |
| `sext`/`zext`/`trunc`/`bitcast`, `fneg`, `vzero`, `vshl`/`vshr`/`vsar` | 1 |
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

`opt_function_cost`, which `--opt-stats` reports, weights each block by 8 per loop level, up to 6 levels.

Extraction has two stages:

1. **Tree extraction, to a fixed point**, breaking ties in cost by recurrence latency: among nodes of equal tree cost
   it prefers the smaller pair of phi depth and latency (`class_phi_depth`, `class_phi_latency`), the loop depth of
   the deepest phi the value depends on and the latency from that phi, or from when its opaque inputs such as loads
   arrive. This takes loop-invariant and early-ready terms off a loop's recurrence
   (`(total + x) + c -> total + (x + c)`), and adds an unrolled loop's products as they arrive instead of holding them
   all.
2. **DAG refinement**, for up to 4 rounds: tree cost charges a shared child once per parent, so it can make an
   expansion such as `x - (x / 251) * 251` look dearer than it is. This stage counts the demand on each class from all
   pinned roots, and prices each candidate by `dag_node_cost`, in which a class already demanded costs nothing more,
   after `reaches_class` confirms the choice makes no cycle.

### Global code motion and intra-block scheduling

The expressions extraction builds have no block. Placement gives each one:

1. **Earliest** (`compute_earliest`): the deepest block in the dominator tree among its operands' blocks, or the
   entry.
2. **Latest** (`compute_latest`): the dominator-tree lowest common ancestor (`ir_dom_lca`) of its uses, taking a phi
   input's use in the matching predecessor.
3. **Chosen** (`pick_block`): walking up the dominators from latest to earliest, the block of smallest `loop_depth`,
   the one nearest latest on a tie, to keep live ranges short.

With each class built once, this one rule hoists loop invariants and removes common subexpressions.

Within a block, the scheduler puts a new instruction just before the first pinned instruction that reads it, unless it
can go earlier without holding more values live: once its operands are in place and it is the last reader of a value
made in the block, it goes in at once (`schedule_drain`). An unrolled loop's additions then follow its loads, instead
of every load waiting in a register for the back edge. Comparisons wait for the branches that test them.

### Post-saturation branch folding (`fold_branches`)

After verification and dead-code removal, `fold_branches` turns each branch on a constant, or with both targets the
same, into a jump, then drops phi inputs from unreachable blocks and collapses trivial phis, repeating up to 16 times.
With constant loop bounds this removes the vectoriser's and unroller's tests and the remainder loops they make
unreachable.

## Backend optimisations

The x86-64 backend (`src/x64.c`) shares its selection, allocation and layout between MASM and `--direct-coff`
output. Its `generate_function` runs `split_critical_edges`, `hoist_arguments`, dead-code removal, `build_layout`,
`select_addresses`, `mark_folded_constants`, `collect_clobbers`, `allocate_registers`, `prune_empty_trampolines`,
`mark_loop_heads` and `assign_frame`, then emits the function. The DOS backend (`src/i86.c`) has passes of its own,
from `split_edges` to `i86_finish`'s branch shortening ([design.md](design.md#the-dos-backend)).

- **Addressing** (`select_addresses`): matches `base + index*scale + disp`, with scales 1, 2, 4 and 8 and a signed
  32-bit displacement, for loads, stores and 64-bit `lea`. A 32-bit addition whose destination differs from its
  register operands is one `lea r32, [...]`.
- **Loads folded into operands** (`can_fold_load_into`): a non-volatile load of 4 or 8 bytes in the user's block, with
  no store, call, block memory operation or volatile access between, becomes the memory operand of `add`, `sub`,
  `and`, `or`, `xor`, `imul`, or a scalar SSE `add`, `sub`, `mul` or `div`; a 1-, 2- or 4-byte load becomes that of
  `movsx`, `movzx` or `movsxd`. A 128-bit load is never folded into an SSE2 operation, whose memory operand must be
  16-byte aligned; `movdqu` loads it without that requirement.
- **Short blocks** (`emit_block_in_pieces`): a copy of 1 to 128 bytes, or a fill of that size with zero, moves 16, 8,
  4, 2 or 1 bytes at a time through `xmm4` or `r11`, its last piece overlapping the one before. It destroys no
  allocated register. A block of 3 bytes, a longer one, or a fill with another byte uses `rep movsb` or `rep stosb`.
- **Comparisons, selects and rotations**: a comparison that feeds an `IR_BRANCH` or an integer `IR_SELECT` becomes
  `cmp` with `jcc` or `cmovcc`, never a 0 or 1. A rotation `(x << c) | (x >> (w - c))`, by a constant or a variable
  count, is one `rol`.
- **Constants** stay out of registers where the encoding allows (`mark_folded_constants`): 32-bit immediates,
  `imul reg, reg, imm`, and `xor r32, r32` for zero.
- **SSE2 vectors** (`emit_vector`): MASM and COFF output share one lowering, in baseline SSE2 alone. A `v4i32` multiply
  uses `pmuludq` on the even and odd lanes, without shifting a right-hand `IR_VSPLAT`; a signed `v4i32` `min` or `max`
  is `pcmpgtd` with `pand`, `pandn` and `por`.
- **Register allocation** (`allocate_registers`): linear scan over live ranges with holes. Instruction `i` reads and
  writes at position `2i + 1`, and a value live into a block, a phi or an argument starts at the even position before
  it. Spill weights rise by 8 per loop level, up to 6 levels. The allocator honours fixed registers (`rax` and `rdx`
  for division, `rcx` for variable shifts, the volatile registers at calls), coalesces two-address operands, phis and
  ABI registers, keeps `r10`, `r11`, `xmm4` and `xmm5` as spill scratch, recomputes a frame or global address
  instead of spilling it, and gives vector spills 16-byte-aligned slots.
- **Control flow and frames**:
  - `split_critical_edges` gives phi copies an edge of their own; `prune_empty_trampolines` then removes each split
    block whose copies coalesced away, so a back edge jumps straight to its loop head.
  - A back edge into a header that only tests its phis repeats the test (`repeats_test`), so the loop takes one
    branch per iteration.
  - `mark_loop_heads` starts each block a later jump reaches on a 16-byte boundary (`ALIGN 16` in MASM).
  - A leaf with no calls, frame slots, spills, stack arguments or callee-saved registers omits `push rbp; mov rbp, rsp`
    and its epilogue (`omit_frame`).

## Where this lives

| Part | File | Symbols |
| --- | --- | --- |
| Options for a level and target | `src/opt.c` | `opt_defaults` |
| `-msse2` | `src/main.c`, `src/driver.c` | `enable_sse2`, `vectorize_sse2` |
| The module and each function | `src/opt.c` | `opt_module`, `inline_module`, `opt_function` |
| Load forwarding, jump threading and if-conversion | `src/opt.c` | `forward_loads`, `thread_jumps`, `if_convert` |
| Short block calls | `src/opt.c`, `src/x64.c` | `expand_block_calls`, `emit_block_in_pieces` |
| Vectorising, strength reduction, unrolling | `src/opt.c` | `vectorize_loops`, `reduce_strength`, `unroll_loops` |
| Purity | `src/ir.c` | `ir_inst_is_pure` |
| The e-graph | `src/egraph.c` | `egraph_add`, `egraph_union`, `egraph_rebuild` |
| Rules and saturation | `src/opt.c` | `apply_rules`, `saturate` |
| Costs and extraction | `src/opt.c` | `opt_op_cost`, `opt_function_cost`, `extract_best` |
| Placement and scheduling | `src/opt.c` | `pick_block`, `schedule_wanted`, `schedule_drain` |
| Verification and recovery | `src/opt.c` | `verify_ssa_dominance`, `snapshot_take`, `snapshot_restore` |
| Branch folding | `src/opt.c` | `fold_branches` |
| The x86-64 backend | `src/x64.c` | `generate_function`, `select_addresses`, `allocate_registers`, `emit_vector` |
| The DOS backend | `src/i86.c` | `generate_function`, `i86_finish` |
