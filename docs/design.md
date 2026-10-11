# ddc design

How ddc turns C into a Windows or DOS executable. ddc is C under its own rules ([c.md](../../dd/docs/c.md#ddc)), not
dd's; its library follows dd's [memory rules](../../dd/docs/memory.md#the-rules) and speaks
[dd.h's vocabulary](../../dd/docs/dd-h.md#what-it-holds). What it accepts is in
[c23-conformance.md](c23-conformance.md), its passes in [optimisation.md](optimisation.md), its reports in
[diagnostics.md](diagnostics.md) and the DOS target in [dos.md](dos.md).

## The parts

| Part | Files | What it does |
| --- | --- | --- |
| Utilities | `util.c` | arenas, integer and pointer vectors, string building, files, the allocation scope |
| Diagnostics | `diag.c` | collects, orders and renders diagnostics, as text or JSON |
| Constant arithmetic | `constant.c` | integer constant arithmetic shared by `#if`, the parser's constant expressions and the e-graph's folding |
| Lexer | `lex.c` | tokens, with the language options |
| Preprocessor | `pp.c` | macros, conditionals, includes, `#line`, `#pragma once` |
| Supplied headers | `crt.c`, `crt/` | the Windows headers built into the compiler |
| Types | `type.c`, `ast.h` | the C types laid out for the selected target; the AST |
| Parser | `parse.c` | parsing and semantic analysis into a typed AST |
| IR | `ir.c` | SSA IR: dominators, loop depth, block layout, verifier, printer |
| Lowering | `lower.c` | AST to SSA |
| Optimiser | `egraph.c`, `opt.c` | the e-graph; rewrite rules, cost model, extraction, code motion, loop passes |
| Targets | `target.c` | the data model of each target |
| Intrinsics | `intrin.c` | the table of x64 vector, atomic and system intrinsics |
| Win64 backend | `x64.c`, `x64_encode.c`, `coff.c` | registers and code; MASM text, or encoded instructions in COFF |
| DOS backend | `i86.c`, `i86_encode.c` | 16-bit code generation and its encoder and assembler |
| DOS linker | `dos_link.c` | DOS objects, the runtime, and `.COM` and MZ `.EXE` images |
| Library | `api.c`, `include/ddc.h` | `ddc_dos_compile`: the DOS target in memory |
| Driver | `driver.c`, `main.c` | the command line; `ml64` and `link` for Windows, the library for DOS |

## Data

- **One arena per translation unit.** `driver.c`'s `compile_source` and `api.c`'s `compile_unit` each make an `Arena`
  (`util.h`) for a unit, and the AST, types, strings and IR functions live in it until the unit is done.
- **The IR** (`ir.h`) is an `IrModule` of `IrFunc`s, each holding arrays of `IrInst`, `IrBlock` and `IrSlot` that grow
  on the heap and that `ir_module_free` releases. Instructions, blocks and slots are integer ids rather than pointers,
  so the optimiser's tables are arrays indexed by them.
- **The e-graph** (`egraph.h`'s `EGraph`) is one per function, made and freed inside `opt_function`.
- **Diagnostics** (`diag.h`'s `Diagnostics`) collect one unit's reports, each with its emission sequence; nothing
  reaches a stream until `diag_flush`, which writes them in order.
- **Heap memory** goes through `xmalloc`, `xcalloc`, `xrealloc` and `xfree`. The command line exits with status 70 when
  one fails. The library opens an allocation scope (`util_begin_allocations`) and an out-of-memory handler for each
  call: a failure jumps back to `ddc_dos_compile`, and the scope's end frees whatever remains.
- **The DOS output**: each unit becomes a `DosObject` of `DosAtom`s, and `dos_link` makes a `DosImage`
  (`dos_link.h`). `pack_result` copies the image, function list, diagnostics and IR into one block from the caller's
  allocator ([packed blocks](../../dd/docs/memory.md#packed-blocks)), and the rest is freed before the call returns.

## Threads

ddc runs on the calling thread and starts none; the driver waits for each `ml64` and `link` it runs. The selected
target (`target.c`), the basic types laid out for it (`type.c`), the IR's operator table (`ir.c`), the allocation scope
(`util.c`) and the library's reentry guard (`api.c`) are process-wide, so a process compiles one unit at a time and the
library's callers serialise their calls.

## Pipeline

```
source -> lex.c -> pp.c -> parse.c -> lower.c -> egraph.c + opt.c -> x64.c -> ml64 + link
          tokens   macros  typed AST  SSA IR     optimiser           assembly
                                                                   -> i86.c -> dos_link.c
                                                                      16-bit   DOS .COM/.EXE
```

`driver.c` runs the pipeline once per source file, each a translation unit of its own, then links the objects with
Microsoft's linker and CRT ([runtime-headers.md](runtime-headers.md)). With `--direct-coff`, `x64.c` writes the objects
itself ([below](#direct-coff-output)). With `--target=dos`, the driver calls `ddc_dos_compile`, which runs the
pipeline for each unit with the DOS data model and backend and links the result in memory
([below](#the-dos-backend)).

`lower.c` builds SSA during its walk of the AST (Braun et al.), so locals whose address is never taken are SSA values
from the start and no separate promotion pass runs. Pure instructions carry no ordering and may move anywhere their
operands dominate; loads, stores, calls, terminators, and integer division or remainder by anything but a constant
other than 0 (and -1 when signed) stay pinned, so code motion never hoists a trap past its guard (`ir_inst_is_pure` in
`ir.c`).

## Optimiser

At `-O1` and above, `opt_function` runs load forwarding and the loop and CFG transforms, imports every pure value into
an e-graph, saturates it under the rewrite rules within a node budget, extracts the cheapest form under one cost model
for both targets, places and schedules what it rebuilt, and folds branches. A result that fails the dominance check is
discarded, and the function keeps the form it entered with. [optimisation.md](optimisation.md) owns the passes, rules,
budgets and cost model, and which run on each target
([levels and target gating](optimisation.md#levels-and-target-gating)).

## Win64 backend

`x64.c` turns optimised SSA into Windows x86-64 code through one pipeline for both emitters: critical-edge splitting,
the block order `ir_layout` gives, address selection and load folding, linear-scan register allocation over lifetimes
with holes and clobbers, empty-trampoline pruning, loop-head alignment and frame layout. Its code selection is in
[optimisation.md](optimisation.md#backend-optimisations).

- R10, R11, XMM4 and XMM5 are scratch, outside the allocator.
- Phi copies, call arguments and the fixed registers of a long block copy or fill move as one parallel copy
  (`emit_parallel_copy`), so overlapping assignments survive.
- A frame of 4096 bytes or more is probed with the CRT's `__chkstk`. A function with no calls, frame, stack arguments,
  slots, spills or callee-saved registers has no `rbp` prologue. A frame beyond signed 32-bit offsets is
  `ddc.backend.stack-frame-too-large`.

## MASM output

The default emitter writes assembly for `ml64`. A C name that MASM reserves (`name`, `size`, `add`, ...) is written as
`__ddc_k_<name>`, and one longer than 200 characters as `__ddc_h` and a 64-bit FNV-1a hash of it; an
`/alternatename` directive maps each back to its C name, so CRT imports and objects from either emitter link.
Procedures are private (`OPTION PROC:PRIVATE`), and only non-static functions and objects are `PUBLIC`. The output has
no unwind metadata. An object whose every byte is zero goes in `_BSS`, so the image reserves it rather than carrying
it.

## Direct COFF output

`--direct-coff` is an opt-in emitter that encodes AMD64 instructions (`x64_encode.c`) and writes COFF objects
(`coff.c`) itself, without `ml64`. It shares code selection, register allocation and ABI copies with the MASM emitter,
and executables still use Microsoft's linker and CRT.

- Symbols keep their C spellings, including MASM keywords; global data, pointers and function pointers use COFF
  relocations.
- Stack frames and nonvolatile register saves, aligned XMM saves among them, get Windows unwind records in `.pdata`
  and `.xdata`, in compact and full-size allocation forms.
- The output is deterministic, down to a zero timestamp. Zero-filled objects stay in `.data`.
- What it cannot emit is a `ddc.coff.*` error, never a fall back to MASM.
- `-S` cannot be combined with it; `--save-temps` keeps the object, and no assembly file is written.

Every program in `tests/exec` runs through both emitters at `-O0`, `-O2` and `-O3` and must print the same. Unit tests
check instruction encodings and object layout. `tests/coff` links direct objects to an MSVC-built harness that checks
relocations, ABI behaviour and `RtlVirtualUnwind`, through a native-to-ddc-to-native call chain among others, and
compares integer and floating-point results with MSVC's. `tests/ir` drives IR operations that C lowering does not
produce, `select` and same-width bitcasts, through both emitters.

## The DOS backend

`--target=dos`, and the library interface in `api.c`, run the same front end and optimiser as Windows with another
data model and a backend of their own. What the target accepts, its calling convention and its runtime are in
[dos.md](dos.md).

**The data model** lives in `target.c`: the sizes and alignments the type system lays out, and whether floating point
exists at run time. Windows x86-64 is LLP64; DOS's model is in [dos.md](dos.md#data-model). Lowering takes the pointer
and size types from it, so the IR of a DOS unit has 16-bit addresses and its comparisons produce a 16-bit `int`. A
target is selected before a unit is parsed, which re-lays the basic types. The e-graph and its cost model are the same
for both targets, and so are its rules but for 64-bit constant division; the Windows-only passes are gated off
([optimisation.md](optimisation.md#levels-and-target-gating)).

**Code generation** in `i86.c` starts from the optimised SSA:

- Critical edges, and edges from a branch into a block with phis, are split, so phi copies always have a block of
  their own. Blocks are laid out in the order `ir_layout` gives both backends, which puts a loop's body or an `if`'s
  then-arm straight after its test.
- A value is one 16-bit part, or two for 32 bits. A 64-bit value always lives in the frame and goes to the runtime's
  helpers by address.
- AX and BX are scratch. CX, DX, SI and DI are allocated by a linear scan over parts that knows what each instruction
  destroys: DX at a multiply or divide, CX at a shift by CL, CX and DX at a call, SI, DI and CX at a block copy. An
  operand may sit in a register its own instruction destroys once it has read it, and a result may reuse an operand's
  registers where that operand dies, as the two-address forms want.
- A value used once, by the next instruction emitted, passes between the two in a scratch register instead of taking
  one of the four: AX for an operand read before AX is used for anything else, BX for an address's one register term,
  and AX with BX for a 32-bit value going into word-at-a-time arithmetic or a truncation. That keeps the four for
  longer-lived values, and an expression such as `a[b[i]]` out of the frame.
- An address folds into one memory operand: BP or a symbol, a displacement, and up to two terms in registers, an
  index in SI or DI and anything else through BX.
- A byte lives in a word register with its high byte undefined; only comparisons, right shifts, division, extension
  and stores look at it as a byte. A comparison that only decides the following branch is emitted with the branch;
  otherwise the 386 uses `SETcc` and the 8086 a branch.
- Addition, subtraction and logic on 32 bits are word pairs carrying through `ADC` and `SBB`; a 32-bit product is
  three `MUL`s; a 32-bit shift by a constant moves words and bytes before shifting bits. 32-bit division, and 64-bit
  multiplication, division and shifts, call the runtime.

**Encoding** is `i86_encode.c`, an encoder of the 16-bit instruction set and an assembler for one routine at a time.
Code accumulates as runs of bytes and branches to labels. A branch to a jump goes to that jump's target, a conditional
branch over a jump that nothing else reaches becomes the opposite branch, and every branch starts short and grows only
when its target is out of reach: to a near `JMP`, and for a conditional branch to `0F 8x` on a 386 or to the opposite
short branch over a near `JMP` on an 8086. References to symbols are fixups, absolute or relative, for the linker.

**Objects and linking** are `dos_link.c`. Each unit becomes an object of atoms, one per function and per object, in
code, initialised data or storage that starts zeroed, each with relocations naming symbols. The runtime is an object
too, assembled by the same encoder for the processor and format in use: the startup, the INT and low-level builtins and
the arithmetic helpers. The linker looks a symbol up in its own object, then among the units, then in the runtime,
keeps only the atoms the startup can reach, and lays them out either as a `.COM` from 100h (startup, code, data, zeroed
storage) or as a small-model MZ `.EXE` (32-byte MZ header, code from `CS:0000`, and data, zeroed storage and stack in a
separate segment `DS = SS = ES` from offset 2). It defines the numbers only it knows - the top of the stack, the
paragraphs to keep, where the zeroed storage starts and how many words it has - as symbols the startup refers to.
[dos.md](dos.md#tests) says how the target is tested.

## Where this lives

| Part | File and symbol |
| --- | --- |
| The command line | `main.c` `ddc_main`; `driver.c` `driver_run`, `compile_source`, `driver_run_dos` |
| The library | `include/ddc.h`; `api.c` `ddc_dos_compile`, `compile_unit`, `pack_result` |
| Arenas, the allocation scope | `util.c` `arena_init`, `xmalloc`, `util_begin_allocations`, `util_set_oom_handler` |
| Lexing and preprocessing | `lex.c` `lex_preprocessing_file`; `pp.c` `pp_run_config` |
| Parsing and lowering | `parse.c` `parse_translation_unit`; `lower.c` `lower_translation_unit` |
| The IR | `ir.h` `IrModule`, `IrFunc`, `IrInst`; `ir.c` `ir_inst_is_pure`, `ir_layout`, `ir_analyze` |
| The optimiser | `opt.c` `opt_defaults`, `opt_module`, `opt_function`; `egraph.c` `egraph_add`, `egraph_rebuild` |
| Targets | `target.c` `target_select`, `target_model` |
| Win64 code | `x64.c` `x64_generate`, `x64_generate_object`, `allocate_registers`, `emit_parallel_copy` |
| MASM names | `x64.c` `masm_symbol`, `emit_masm_alias` |
| COFF objects | `x64_encode.c` (`xe_` functions); `coff.c` `coff_serialize` |
| DOS code | `i86.c` `i86_generate`; `i86_encode.c` `i86_finish` |
| DOS objects and images | `dos_link.c` `dos_object_define`, `dos_runtime_build`, `dos_link` |
| Diagnostics | `diag.c` `diag_error`, `diag_flush` |
| Constant operations | `constant.c` `const_shift`, `const_divide`; `lower.c` `check_constant_operation` |
