# Design

How ddc turns C into an executable. What it accepts is in
[c23-conformance.md](./c23-conformance.md), how it reports problems in
[diagnostics.md](./diagnostics.md), and how its code is measured in
[performance.md](./performance.md).

## Pipeline

```
source -> lex.c -> pp.c -> parse.c -> lower.c -> egraph.c + opt.c -> x64.c -> ml64 + link
          tokens   macros  typed AST  SSA IR     equality saturation assembly
                                                                   -> i86.c -> dos_link.c
                                                                      16-bit   a DOS .COM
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
  stores, calls and terminators stay pinned. This makes code motion cheap.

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
| `src/opt.c` | rewrite rules, cost model, extraction, code motion, inlining, strength reduction, unrolling |
| `src/x64.c` | register allocation and code emission |
| `src/x64_encode.c`, `src/coff.c` | typed instruction encoding and COFF serialisation |
| `src/target.c` | the data model of each target |
| `src/i86.c`, `src/i86_encode.c` | the DOS backend and its 16-bit encoder |
| `src/dos_link.c`, `src/api.c`, `include/ddc.h` | DOS objects, runtime and linker; the library interface |
| `src/driver.c`, `src/main.c` | pipeline, assembler and linker, CLI |

## Equality saturation

Conventional optimisers rewrite the IR in place: if instruction combining
destroys the shape the vectoriser needed, that opportunity is gone for good —
the phase-ordering problem. ddc uses **equality saturation** instead, where
rewrites only ever *add* to an e-graph:

- an **e-node** is an operator with child *classes*, hash-consed so identical
  expressions share a class (global value numbering comes for free);
- an **e-class** is a set of e-nodes known to be equal;
- `x * 8`, `x << 3` and shift-add forms all coexist in one class.

Nothing commits to a representation until extraction, which picks the globally
cheapest node in every class with a cost model tuned for Zen 3, iterated to a
fixed point. Among equally cheap nodes it prefers the one whose value is ready
soonest after the phis it depends on, by the same model's latencies, so a
loop's recurrence passes through as few operations as the rewrites allow:
`(total + x) + c` is extracted as `total + (x + c)`, and `(v + 16 * a) - a`,
where `v` arrives last, as `v + (16 * a - a)`. A value that depends on no phi
is ready soonest when what arrives last is used last, each load or call
arriving at its place in the function, so the products of an unrolled loop are
summed as they arrive rather than all held until the last. Constant folding is
an e-class analysis, so it propagates through merges without a separate pass.
`-O0` skips the optimiser; `-O3` raises the e-graph and saturation budget.

Integer folding and rewrite constants use unsigned host arithmetic, then
canonicalise to the IR width: overflow and the sign bit are bit patterns, not
signed host overflow, and combined shift counts are checked before addition.

On the Windows target the rules also rewrite a 32-bit division or remainder by
a constant as a multiplication by a magic number in 64 bits, chosen by
Granlund and Montgomery's bound so that the quotient is exact for every
dividend, and a signed division by a power of two as a biased shift.

A function's e-graph holds at most 120,000 nodes at `-O2` and 400,000 at
`-O3`, and at most 32 for each node it starts with, 128 at `-O3`:
associativity and commutativity alone give a long sum every order of its
terms, and the rewrites that pay are found in the early rounds. At the budget,
insertion rejects new expressions rather than substituting one of their
operands. A rejected rewrite adds no equivalence, and IR values that cannot
enter the graph keep their original instructions.

Extraction produces expressions with no location. Each is pushed as **early**
as its operands allow, sunk to the dominator-tree meet of its uses, and hoisted
back to the **shallowest loop depth** on that path. Loop invariant code motion,
partial redundancy elimination and common subexpression elimination all fall
out of that one placement rule rather than three passes. Within its block, a
value goes in just before the first pinned instruction that reads it, or
earlier, once its operands are in place, when it is the last reader of a value
made in the block: it then frees a register rather than holding one.

Because extraction merges expressions found in unrelated blocks, the result is
verified: every operand must be defined in a block dominating its use, and the
phis must lead their blocks. On
failure the function is restored from a snapshot, so a bad extraction costs
optimisation quality, never correctness.

## Inlining, strength reduction and unrolling

Three transformations of whole loops and calls run around saturation, on the
Windows target only: a DOS `.COM` keeps its calls, since its code and data
share 64 KB, and its addresses are 16 bits wide.

- **Inlining.** Before any function is optimised, a direct call to a function
  of the same unit with at most 48 instructions is replaced by a copy of its
  body, so the copy is optimised for the caller's arguments:
  `rotate_left(v, 7)` becomes two shifts by constants. Variadic and
  self-recursive callees, and calls whose argument or result types differ from
  the callee's, are left alone, and a caller grows at most fourfold.
- **Strength reduction.** In a counted loop - one entry, one back edge, and a
  header that tests a phi stepping by a positive constant against a bound -
  each load or store address that is an affine function of the counter becomes
  a pointer phi of its own that advances by a constant, and addresses that
  differ by a constant share one. An index computed in 32 bits is sign
  extended into the address; the extension is distributed over its arithmetic
  only where interval arithmetic over constants and the counters of the
  enclosing loops proves that none of it wraps, so the transformation never
  depends on signed overflow being undefined. It runs before saturation, which
  then simplifies and places the start values.
- **Unrolling.** A counted loop whose iteration is the header's test and a
  chain of blocks running straight back to it, and whose trip count is a
  constant multiple of eight, four or two, runs that many iterations per test.
  The chain becomes one block, which gains copies of the iteration, each
  taking the values the copy before it leaves for the header's phis. Only what
  depends on the phis or touches memory is copied, at most 32 instructions
  in all, and each copy's counter and pointers are the phi plus a constant
  rather than a chain of additions. It runs after strength reduction, so
  saturation folds the copies' addresses into displacements and their sums
  into a tree. A loop whose trip count is not a known multiple stays rolled:
  there is no remainder loop.

## Backend

`x64.c` splits critical edges, and every edge from a branch into a block with
phis, so a branch's own edges never carry copies. It lays blocks out in the
order `ir_layout` gives both backends: a loop's body or an `if`'s then-arm comes
straight after its branch, and each loop's blocks stay together ahead of its
exit. A branch on an integer comparison evaluates the comparison itself, as a
`cmp` and a conditional jump that falls through to whichever successor comes
next, so a comparison is materialised as 0 or 1 only where its value is used.
A loop's back edge into a header that does nothing but test its phis repeats
that test, once its phi copies are made, so a loop takes one branch per
iteration; and a block that a jump reaches from further down - a loop's head -
starts on a 16-byte boundary.

Integer constants never occupy a register: an instruction that can encode one
as a 32-bit immediate does, and any other use loads it into a scratch register
just before the instruction. A rotation by a constant, `(x << c) | (x >> (w -
c))`, is one `rol`.

Registers are allocated by a linear scan over lifetimes that are lists of
ranges, one for each run of blocks where a value is live, with holes between
them, so a loop accumulator that is also read after the loop can share its
register with its update in the loop's tail. Instruction `i` reads its operands
and writes its result at position `2i + 1`, and a value live into a block
starts at the even position before its first instruction. The scan understands
**clobber constraints**: a register is unavailable to a value live across a
point that requires it (`rax`/`rdx` at a division, `rcx` at a variable shift,
all volatiles at a call). Each value prefers, in order, the register of a
two-address operand that dies where the value is made, that of the phi it
feeds, that of one of its own inputs when it is a phi, and the register its
value arrives or leaves in: an argument's, a call result's, the return
value's, a variable shift count's `rcx`, a dividend's `rax`. A shift's other
operand and result, and a divisor, keep out of the registers their
instruction claims. With no register free, a value takes one from intervals
whose uses and definitions, each weighted eight times more for every loop
around it, weigh less in total, which are spilled, or it is spilled itself.
A spilled address of a global or a stack slot gets no slot: each use
recomputes it. `r10`, `r11`, `xmm4` and `xmm5` are reserved so spilled
operands always have a landing place.

Addressing folds an indexed access's scaling and addition into a
`base + index*scale + disp` memory operand, with scales 1, 2, 4 and 8 and
signed 32-bit displacements for integer and floating-point loads and stores, so
`c[i]` on a global array is three instructions:

```asm
lea     rcx, c
movsxd  rdx, eax
mov     eax, DWORD PTR [rcx+rdx*4]
```

A global base needs its own `lea`, because x86-64 cannot combine RIP-relative
addressing with an index register; signed index extensions and narrow integer
wrapping stay explicit, and unsupported expressions keep their arithmetic. Live
ranges track the selected operands, and stores handle a base, index and value
that all spill.

When an arithmetic result begins where one of its operands ends, it may take
that operand's register, so the two-address x86 form needs no copy. Integer
commutative operations may reuse either operand; floating-point and
noncommutative ones keep their operand order. A `lea` or a load may reuse a
register of its address. Both backends stage fixed-register memory operands as
parallel copies, so overlapping register assignments survive.

Frames of 4096 bytes or more are probed with the CRT's `__chkstk` before
allocation. A frame that cannot fit signed 32-bit offsets is rejected with
`ddc.backend.stack-frame-too-large`.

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
is parsed, which re-lays the basic types. The e-graph and its cost model are
the same for both targets, and so are its rules but for division by a
constant; inlining, strength reduction and unrolling are not
([above](#inlining-strength-reduction-and-unrolling)).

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
too, assembled by the same encoder for the processor in use: the startup, the
INT builtins and the arithmetic helpers. The linker looks a symbol up in its
own object, then among the units, then in the runtime, keeps only the atoms the
startup can reach, and lays them out from 100h: the startup, the code, the
data, then the zeroed storage, which takes no room in the file. It defines the
numbers only it knows - the top of the stack, the paragraphs to keep, where the
zeroed storage starts and how many words it has - as symbols the startup refers
to. [dos.md](./dos.md#tests) says how the target is tested.
