# Design

How ddc turns C into an executable. What it accepts is in
[c23-conformance.md](./c23-conformance.md), how each optimisation pass works in
[optimisation.md](./optimisation.md), how it reports problems in
[diagnostics.md](./diagnostics.md), and how its code is measured in
[performance.md](./performance.md).

## Pipeline

```
source -> lex.c -> pp.c -> parse.c -> lower.c -> egraph.c + opt.c -> x64.c -> ml64 + link
          tokens   macros  typed AST  SSA IR     optimiser           assembly
                                                                   -> i86.c -> dos_link.c
                                                                      16-bit   DOS .COM/.EXE
```

`driver.c` runs the pipeline once per source file, each a separate translation
unit, then links the objects with Microsoft's linker and CRT
([runtime-headers.md](./runtime-headers.md)). With `--direct-coff`, `x64.c`
writes objects itself ([below](#direct-coff-output)). With `--target=dos`,
`api.c` runs it for each unit with the DOS data model and backend and links the
result in memory ([below](#the-dos-backend)).

Two design choices matter downstream:

- **IR instructions are integer ids, not pointers**, because the optimiser
  hash-conses them and wants dense indices for union-find and cost tables.
- **Pure and effectful instructions are separated.** Pure ones carry no
  ordering constraints and may float anywhere their operands dominate; loads,
  stores, calls, terminators and potentially trapping integer divisions or
  remainders (any whose divisor is not a provably non-trapping constant, i.e.
  `0`, or `-1` for signed division) stay pinned. This makes code motion cheap
  without hoisting a trap past a guard.

SSA is built during the AST walk (Braun et al.) rather than by emitting loads
and stores and cleaning up, so the optimiser sees a clean graph immediately.

## Source layout

| Path | Contents |
| --- | --- |
| `src/util.c`, `src/diag.c` | arena, vectors, string building, diagnostics |
| `src/lex.c` | tokeniser |
| `src/pp.c` | preprocessor: macros, conditionals, includes |
| `src/type.c`, `src/ast.h` | C type system, layout and AST |
| `src/parse.c` | parser and semantic analysis |
| `src/ir.c` | SSA IR, dominators, loop depth, block layout, verifier, printer |
| `src/lower.c` | AST to SSA |
| `src/egraph.c` | e-graph engine |
| `src/opt.c` | rewrite rules, cost model, extraction, code motion, inlining, load forwarding, if-conversion, SSE2 vectorisation, strength reduction, unrolling |
| `src/x64.c` | register allocation and code emission |
| `src/x64_encode.c`, `src/coff.c` | typed instruction encoding and COFF serialisation |
| `src/target.c` | the data model of each target |
| `src/i86.c`, `src/i86_encode.c` | the DOS backend and its 16-bit encoder |
| `src/dos_link.c`, `src/api.c`, `include/ddc.h` | DOS objects, runtime and linker; the library interface |
| `src/driver.c`, `src/main.c` | pipeline, assembler and linker, CLI |

## Optimiser

Rather than running a long sequence of destructive in-place passes, ddc pairs
a small set of pre-saturation CFG and loop transforms (inlining, load
forwarding, if-conversion, opt-in `-msse2` vectorisation, strength reduction
and loop unrolling) with **equality saturation** over a hash-consed e-graph
(`src/egraph.c`, `src/opt.c`), followed by two-stage DAG-aware extraction,
dominator-based global code motion, register-pressure-aware intra-block
scheduling and branch folding. [optimisation.md](./optimisation.md) owns the
pass ordering, rewrite rules, budgets, cost model and vectorisation rules in
full.

## Backend

`x64.c` turns optimised SSA into Windows x86-64 code through a pipeline shared
by both the MASM and `--direct-coff` emitters: critical-edge splitting,
block layout (`ir_layout`), addressing and load folding, linear-scan register
allocation with lifetime holes and clobber constraints, empty-trampoline
pruning, loop-head alignment and frame layout. The instruction-selection,
allocation and pure-SSE2 lowering strategies are detailed in
[optimisation.md](./optimisation.md#backend-optimisations).

Frames of 4096 bytes or more are probed with the CRT's `__chkstk` before
allocation, and leaf functions with no calls, stack slots, spills or
callee-saved registers omit the `rbp` frame prologue and epilogue. A frame
that cannot fit signed 32-bit offsets is rejected with
`ddc.backend.stack-frame-too-large`. Both backends stage fixed-register memory
operands as parallel copies, so overlapping register assignments survive.

## MASM output

The default backend writes assembly for `ml64`. MASM reserves its directives
and mnemonics, so C identifiers that collide (`name`, `size`, `add`, ...) are
rewritten deterministically to `__ddc_k_<name>`, and names too long for `ml64`
become hashed aliases; linker aliases keep each symbol's C linkage for CRT
imports and for objects from either backend. Procedures are private by default;
only non-static C functions are exported. This output has no unwind metadata.
An object whose every byte is zero goes in `_BSS`, so the image reserves it
rather than carrying it; the direct COFF backend keeps such objects in `.data`.

## Direct COFF output

`--direct-coff` is an experimental, opt-in backend that encodes AMD64
instructions (`x64_encode.c`) and writes COFF objects (`coff.c`) itself,
without `ml64`. It shares instruction selection, register allocation and ABI
copies with the MASM backend, and executables still use Microsoft's linker and
CRT.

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

Every program in `tests/exec` runs through both backends at `-O0`, `-O2` and
`-O3` and must produce the same output. Unit tests check instruction encodings
and object layout. `tests/coff` links direct objects to an MSVC-built harness
that checks relocations, ABI behaviour and `RtlVirtualUnwind`, including a live
native-to-ddc-to-native call chain, and compares integer and floating-point
results with MSVC's. `tests/ir` drives IR operations that C lowering does not
produce, such as `select` and same-width bitcasts, through both backends.

## The DOS backend

`--target=dos`, and the library interface in `api.c`, run the same front end
and optimiser as Windows with another data model and a backend of their own.
What the target accepts, its calling convention and its runtime are in
[dos.md](./dos.md).

**The data model** lives in `target.c`: the sizes and alignments the type
system lays out, and whether floating point exists at run time. Windows x86-64
is LLP64; DOS's model is in [dos.md](./dos.md#data-model). Lowering takes the
pointer and size types from it, so the IR of a DOS unit has 16-bit addresses
and its comparisons produce a 16-bit `int`. A target is selected before a unit
is parsed, which re-lays the basic types. The e-graph and its cost model are the same for both targets, and so are its
rules except for 64-bit constant division; the Windows-only loop and inlining
passes are gated off ([optimisation.md](./optimisation.md#levels-and-target-gating)).

**Code generation** in `i86.c` starts from the optimised SSA:

- Critical edges, and edges from a branch into a block with phis, are split,
  so phi copies always have a block of their own. Blocks are laid out in the
  order `ir_layout` gives both backends, which puts a loop's body or an `if`'s
  then-arm straight after its test.
- A value is one 16-bit part, or two for 32 bits. A 64-bit value always lives
  in the frame and goes to the runtime's helpers by address.
- AX and BX are scratch. CX, DX, SI and DI are allocated by a linear scan over
  parts that knows what each instruction destroys: DX at a multiply or divide,
  CX at a shift by CL, CX and DX at a call, SI, DI and CX at a block copy. An
  operand may sit in a register its own instruction destroys once it has read
  it, and a result may reuse an operand's registers where that operand dies, as
  the two-address forms want.
- A value used once, by the next instruction emitted, passes between the two in
  a scratch register instead of taking one of the four: AX for an operand read
  before AX is used for anything else, BX for an address's one register term,
  and AX with BX for a 32-bit value going into word-at-a-time arithmetic or a
  truncation. That keeps the four for longer-lived values, and an expression
  such as `a[b[i]]` out of the frame.
- An address folds into one memory operand: BP or a symbol, a displacement, and
  up to two terms in registers, an index in SI or DI and anything else through
  BX.
- A byte lives in a word register with its high byte undefined; only
  comparisons, right shifts, division, extension and stores look at it as a
  byte. A comparison that only decides the following branch is emitted with the
  branch; otherwise the 386 uses `SETcc` and the 8086 a branch.
- Addition, subtraction and logic on 32 bits are word pairs carrying through
  `ADC` and `SBB`; a 32-bit product is three `MUL`s; a 32-bit shift by a
  constant moves words and bytes before shifting bits. 32-bit division, and
  64-bit multiplication, division and shifts, call the runtime.

**Encoding** is `i86_encode.c`, an encoder of the 16-bit instruction set and an
assembler for one routine at a time. Code accumulates as runs of bytes and
branches to labels. A branch to a jump goes to that jump's target, a
conditional branch over a jump that nothing else reaches becomes the opposite
branch, and every branch starts short and grows only when its target is out of
reach: to a near `JMP`, and for a conditional branch to `0F 8x` on a 386 or to
the opposite short branch over a near `JMP` on an 8086. References to symbols
are fixups, absolute or relative, for the linker.

**Objects and linking** are `dos_link.c`. Each unit becomes an object of atoms,
one per function and per object, in code, initialised data or storage that
starts zeroed, each with relocations naming symbols. The runtime is an object
too, assembled by the same encoder for the processor and format in use: the
startup, the INT and low-level builtins and the arithmetic helpers. The linker
looks a symbol up in its own object, then among the units, then in the runtime,
keeps only the atoms the startup can reach, and lays them out either as a `.COM`
from 100h (startup, code, data, zeroed storage) or as a small-model MZ `.EXE`
(32-byte MZ header, code from `CS:0000`, and data, zeroed storage and stack in
a separate segment `DS = SS = ES` from offset 2). It defines the numbers only
it knows - the top of the stack, the paragraphs to keep, where the zeroed
storage starts and how many words it has - as symbols the startup refers to.
[dos.md](./dos.md#tests) says how the target is tested.
