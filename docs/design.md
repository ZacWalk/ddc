# Design

How ddc turns C into an executable. What it accepts is in
[c23-conformance.md](./c23-conformance.md), how it reports problems in
[diagnostics.md](./diagnostics.md), and how its code is measured in
[performance.md](./performance.md).

## Pipeline

```
source -> lex.c -> pp.c -> parse.c -> lower.c -> egraph.c + opt.c -> x64.c -> ml64 + link
          tokens   macros  typed AST  SSA IR     equality saturation assembly
```

`driver.c` runs the pipeline once per source file, each a separate translation
unit, then links the objects with Microsoft's linker and CRT
([runtime-headers.md](./runtime-headers.md)). With `--direct-coff`, `x64.c`
writes objects itself ([below](#direct-coff-output)).

Two design choices matter downstream:

- **IR instructions are integer ids, not pointers**, because the optimiser
  hash-conses them and wants dense indices for union-find and cost tables.
- **Pure and effectful instructions are separated.** Pure ones carry no ordering
  constraints and may float anywhere their operands dominate; loads, stores,
  calls and terminators stay pinned. This is what makes code motion cheap.

SSA is built during the AST walk (Braun et al.) rather than by emitting loads
and stores and cleaning up, so the optimiser sees a clean graph immediately.

## Equality saturation

Conventional optimisers rewrite the IR in place. If instruction combining
destroys the shape the vectoriser needed, that opportunity is gone for good —
the phase-ordering problem.

ddc uses **equality saturation** instead. Rewrites only ever *add* to an
e-graph, never overwrite:

- an **e-node** is an operator with child *classes*, hash-consed so identical
  expressions share a class (global value numbering comes for free);
- an **e-class** is a set of e-nodes known to be equal;
- `x * 8`, `x << 3` and shift-add forms all coexist in one class.

Nothing commits to a representation until extraction, which picks the globally
cheapest node in every class using a cost model tuned for Zen 3, iterated to a
fixed point. Constant folding is an e-class analysis, so it propagates through
merges without a separate pass. `-O0` skips the optimiser; `-O3` raises the
e-graph and saturation budget.

Integer folding and rewrite constants use unsigned host arithmetic, then
canonicalise to the IR width. Overflow and the sign bit are bit patterns, not
signed host overflow; combined shift counts are checked before addition.

At the node budget, insertion rejects new expressions rather than substituting
one of their operands. A rejected rewrite adds no equivalence, and IR values
that cannot enter the graph keep their original instructions.

Extraction produces expressions with no location. Each is pushed as **early**
as its operands allow, sunk to the dominator-tree meet of its uses, and hoisted
back to the **shallowest loop depth** on that path. Loop invariant code motion,
partial redundancy elimination and common subexpression elimination all fall
out of that one placement rule rather than three passes.

Because extraction merges expressions found in unrelated blocks, the result is
verified: every operand must be defined in a block dominating its use. On
failure the function is restored from a snapshot, so a bad extraction costs
optimisation quality, never correctness.

## Backend

`x64.c` splits critical edges, turns phis into parallel copies, uses 64-bit
`lea` for arithmetic, and allocates registers with a linear scan that
understands **clobber constraints**: a register is unavailable to an interval
spanning a point that requires it (`rax`/`rdx` at a division, `rcx` at a
variable shift, all volatiles at a call). `r10`, `r11`, `xmm4` and `xmm5` are
reserved so spilled operands always have a landing place.

Addressing folds an indexed access's scaling and addition into a
`base + index*scale + disp` memory operand, with scales 1, 2, 4 and 8 and signed
32-bit displacements for integer and floating-point loads and stores, so `c[i]`
on a global array is three instructions:

```asm
lea     rcx, c
movsxd  rdx, eax
mov     eax, DWORD PTR [rcx+rdx*4]
```

A global base needs its own `lea`, because x86-64 cannot combine RIP-relative
addressing with an index register; signed index extensions and narrow integer
wrapping stay explicit, and unsupported expressions keep their arithmetic. Live
intervals track the selected operands, and stores handle a base, index and value
that all spill.

When an arithmetic result begins where one of its operands ends, the allocator
gives it that operand's register, so the two-address x86 form needs no copy.
Integer commutative operations may reuse either operand; floating-point and
noncommutative ones keep their operand order. Phi and ABI copies stay separate.
Both backends stage fixed-register memory operands as parallel copies, so
overlapping register assignments survive.

Frames of 4096 bytes or more are probed with the CRT's `__chkstk` before
allocation. A frame that cannot fit signed 32-bit offsets is rejected with
`ddc.backend.stack-frame-too-large`.

## MASM output

The default backend writes assembly for `ml64`. MASM reserves its directives and
mnemonics, so C identifiers that collide (`name`, `size`, `add`, ...) are
rewritten deterministically to `__ddc_k_<name>`, and names too long for `ml64`
become hashed aliases; linker aliases keep each symbol's C linkage for CRT
imports and for objects from either backend. Procedures are private by default;
only non-static C functions are exported. This output has no unwind metadata.

## Direct COFF output

`--direct-coff` is an experimental, opt-in backend that encodes AMD64
instructions (`x64_encode.c`) and writes COFF objects (`coff.c`) itself, without
`ml64`. It shares instruction selection, register allocation and ABI copies with
the MASM backend, and executables still use Microsoft's linker and CRT.

- Symbols keep their C spellings, including MASM keywords; global data,
  pointers and function pointers use COFF relocations.
- Stack frames and nonvolatile register saves, including aligned XMM saves, get
  Windows unwind records in `.pdata` and `.xdata`, in compact and full-size
  allocation forms.
- Output is deterministic, down to a zero timestamp.
- What the backend cannot emit is an error in the `ddc.coff.*` namespace, never
  a fallback to MASM. Variadic function definitions are not supported.
- `-S` cannot be combined with it; `--save-temps` keeps the object, and no
  assembly file is written.

Every program in `tests/exec` runs through both backends at `-O0`, `-O2` and `-O3` and
must produce the same output. Unit tests check instruction encodings and object
layout; `tests/coff` links direct objects to an MSVC-built harness that checks
relocations, ABI behaviour and `RtlVirtualUnwind`, including a live
native-to-ddc-to-native call chain, and compares integer and floating-point
results with MSVC's. `tests/ir` drives IR operations that C lowering does not
produce, such as `select` and same-width bitcasts, through both backends.
