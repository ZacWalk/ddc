# ddc

[![Build and test](https://github.com/ZacWalk/ddc/actions/workflows/ci.yml/badge.svg)](https://github.com/ZacWalk/ddc/actions/workflows/ci.yml)

An optimising C compiler, written in C, that produces native Windows x86-64
executables. It is written in C so that it can eventually compile itself.

The goal is not to reimplement GCC or Clang. Production compilers are built as a
pipeline of greedy, destructive passes because compile time matters more to them
than optimality. ddc explores what is recoverable by treating code generation as
a search problem instead.

## What works

Enough C for real programs: structs, unions, enums, typedefs, arrays, pointers,
function pointers and nested declarators; the full expression grammar with C
conversion rules; every statement form including `switch` fall-through and
`goto`; nested initialisers and `static` at file and function scope; `float` and
`double`; and the Windows x64 ABI, so `printf` and the rest of the CRT work.

Not yet: the preprocessor, aggregates passed or returned by value, bit-fields,
variable length arrays, `long double`, and multiple translation units.

## What makes it different

Conventional optimisers rewrite the IR in place. If instruction combining
destroys the shape the vectoriser needed, that opportunity is gone permanently —
the phase ordering problem.

ddc uses **equality saturation** instead. Rewrites only ever *add* to an
e-graph, never overwrite:

- an **e-node** is an operator with child *classes*, hash-consed so identical
  expressions share a class (global value numbering comes for free);
- an **e-class** is a set of e-nodes known to be equal;
- `x * 8`, `x << 3` and shift-add forms all coexist in one class.

Nothing commits to a representation until extraction, which picks the globally
cheapest node in every class using a cost model tuned for Zen 3, iterated to a
fixed point. Constant folding is an e-class analysis, so it propagates through
merges without a separate pass.

Extraction produces expressions with no location. Each is then pushed as **early**
as its operands allow, sunk to the dominator-tree meet of its uses, and hoisted
back to the **shallowest loop depth** on that path. Loop invariant code motion,
partial redundancy elimination and common subexpression elimination all fall out
of that one placement rule rather than three passes.

Because extraction merges expressions found in unrelated blocks, the result is
verified: every operand must be defined in a block dominating its use. On failure
the function is restored from a snapshot, so a bad extraction costs optimisation
quality, never correctness.

## Pipeline

```
source -> lex.c -> parse.c -> lower.c -> egraph.c + opt.c -> x64.c -> ml64 + link
          tokens   typed AST   SSA IR    equality saturation  assembly
```

Two design choices matter downstream:

- **IR instructions are integer ids, not pointers**, because the optimiser
  hash-conses them and wants dense indices for union-find and cost tables.
- **Pure and effectful instructions are separated.** Pure ones carry no ordering
  constraints and may float anywhere their operands dominate; loads, stores,
  calls and terminators stay pinned. This is what makes code motion cheap.

SSA is built during the AST walk (Braun et al.) rather than by emitting loads and
stores and cleaning up, so the optimiser sees a clean graph immediately.

The backend splits critical edges, turns phis into parallel copies, and allocates
registers with a linear scan that understands **clobber constraints**: a register
is unavailable to an interval spanning a point that requires it (`rax`/`rdx` at a
division, `rcx` at a variable shift, all volatiles at a call). `r10`, `r11`,
`xmm4` and `xmm5` are reserved so spilled operands always have a landing place.

Assembly targets `ml64`. MASM reserves its directives and mnemonics, so C
identifiers that collide (`name`, `size`, `add`, ...) are rewritten
deterministically to `__ddc_k_<name>` at both definitions and references.

## Build and test

Requires PowerShell 7.4+, CMake 3.24+, Ninja, and MSVC with a Windows SDK.

```powershell
pwsh -NoProfile -File ./dd.ps1 doctor   # check the toolchain
pwsh -NoProfile -File ./dd.ps1 build    # Debug and Release
pwsh -NoProfile -File ./dd.ps1 test     # unit tests and end-to-end programs
```

Tests are 100 unit checks plus nine programs that are compiled, linked and run.
Each program is built at both `-O0` and `-O2` and the outputs compared;
differential testing like that caught two real backend bugs during development.

Using the compiler:

```powershell
$ddc = "./build/x64-windows/release/bin/ddc.exe"
& $ddc hello.c -o hello.exe
& $ddc -O2 --emit-ir hello.c        # optimised SSA
& $ddc -O2 --opt-stats -S hello.c   # e-graph size, saturation, modelled cost
```

`-O0` disables the optimiser, `-O1`/`-O2` enable it, `-O3` raises the saturation
budget. `--help` lists the rest.

Benchmarks build the same sources with ddc and `cl /O2`, check the outputs match,
and report the ratio:

```powershell
pwsh -NoProfile -File bench/run_bench.ps1 -Ddc ./build/x64-windows/release/bin/ddc.exe
```

## Where it stands

AMD Ryzen 9 5900XT, best of two runs, `ddc -O2` against `cl /O2`. Lower is
better; 1.00 is parity.

| Benchmark | ddc | cl | ratio | stresses |
| --- | --- | --- | --- | --- |
| hashmix | 134.9 ms | 115.6 ms | **1.17** | scalar integer and bit manipulation |
| matmul | 175.4 ms | 58.3 ms | 3.01 | loop nests, array addressing |
| reduce | 81.3 ms | 22.8 ms | 3.56 | loop invariant work, array reduction |

These numbers are the point of the exercise. On straight-line scalar code, where
the e-graph does the work, ddc is already close to MSVC. The array-kernel gap is
**not** an optimiser problem — it is a backend one. `c[i]` still compiles to
seven instructions:

```asm
lea     rcx, c
movsxd  rdx, eax
mov     rax, rdx
shl     rax, 2
mov     rdx, rax
add     rdx, rcx
mov     eax, DWORD PTR [rdx+0]
```

where x86-64 expresses the whole thing as `mov eax, DWORD PTR c[rax*4]`. The
optimiser has already done its part — the index scaling is a shift, not a
multiply — but instruction selection never folds any of it into the addressing
mode, and there are redundant register-to-register moves on top. Neither
addressing-mode selection nor auto-vectorisation exists yet.

## Roadmap

Ordered by measured impact, not by novelty.

1. **Addressing mode selection** — fold `base + index*scale + disp` into one
   memory operand and use `lea` for three-operand arithmetic. By far the largest
   win available, and it removes most of the register-to-register moves too.
2. **Register coalescing** — the linear scan currently emits a move whenever a
   two-address instruction's destination differs from its left operand.
3. **Direct COFF emission** — a built-in x86-64 encoder and object writer,
   replacing `ml64`. Removes the MASM keyword workaround and a process launch per
   compile, and enables cost modelling at encoded-instruction level.
4. **The preprocessor** — required before ddc can be pointed at real legacy
   sources, and required for self-hosting.
5. **Memory optimisation** — redundant load elimination and store forwarding with
   a simple alias analysis. Loads are opaque to the e-graph today, so `p[i] + p[i]`
   still issues two.
6. **Unified scheduling and register allocation** — replace linear scan with a
   combined PBQP or bounded-ILP formulation, so spill decisions and latency
   hiding are solved together instead of fighting each other.
7. **Optimal DAG instruction selection** — tile the DAG rather than trees, making
   multi-result idioms such as `divmod` and widening multiply reachable.
8. **Auto-vectorisation for AVX2** — closes the array-kernel gap.
9. **SMT-driven superoptimisation** — synthesise provably equivalent shorter
   sequences and feed the discovered identities back as e-graph rules, growing
   the rule set beyond what is written by hand.
10. **Polyhedral loop transformation** — decide tiling, interchange, skewing and
   fusion together rather than by independent heuristics.
11. **Self-hosting** — compile ddc with ddc and compare stage outputs.

Also worth doing: DAG-aware extraction (the cost function currently sums a tree,
so it under-values shared subexpressions), aggregate arguments and returns, and
multiple translation units.

## Layout

| Path | Contents |
| --- | --- |
| `src/util.c`, `src/diag.c` | arena, vectors, string building, diagnostics |
| `src/lex.c` | tokeniser |
| `src/type.c`, `src/ast.h` | C type system, layout and AST |
| `src/parse.c` | parser and semantic analysis |
| `src/ir.c` | SSA IR, dominators, loop depth, verifier, printer |
| `src/lower.c` | AST to SSA |
| `src/egraph.c` | e-graph engine |
| `src/opt.c` | rewrite rules, cost model, extraction, code motion |
| `src/x64.c` | register allocation and code emission |
| `src/driver.c`, `src/main.c` | pipeline, assembler and linker, CLI |
| `tests/unit`, `tests/exec` | unit tests and executed programs |
| `bench` | benchmarks compared against `cl` |

ddc is an independent implementation. No code is taken from any other compiler.
Licensed under the MIT License; see [LICENSE](LICENSE).
