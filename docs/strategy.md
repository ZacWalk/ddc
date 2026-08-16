# Strategy

## Goals

1. **Agent-friendly diagnostics and static analysis** — machine-readable errors,
   warnings and proofs, designed for an automated write/compile/fix loop.
2. **C23 conformance, plus `defer`** — a modern C front end, measured against a
   public list of what is supported rather than asserted.
3. **The compiler itself written in C11** — a conservative, self-imposed subset,
   so that ddc can compile itself.
4. **Windows x86-64 first** — native COFF, native ABI, native unwind metadata.
5. **Its own C runtime headers** — the C23 library surface declared against the
   UCRT ABI instead of parsing Microsoft's headers.
6. **Generated code that beats MSVC** — a target, not a current claim, with a
   defined measurement.

This document explains why these are the goals; [AGENTS.md](../AGENTS.md) maps
each topic to the document that owns it.

## The observation

C is unusually well suited to machine-generated code:

- The language surface is small enough to hold entirely in context. There is no
  template metaprogramming, no trait resolution, no inheritance graph.
- There is **no hidden control flow**: no exceptions, destructors, operator
  overloading or coroutines. What the text says is what executes, and reasoning
  about a C function requires only that function.
- Compilation is fast, which matters when the edit/build/test loop runs
  thousands of times unattended.
- There is no package-manager archaeology to perform before code can build.

C's weakness for the same use is equally sharp: a plausible-looking program can
be silently wrong. Undefined behaviour, uninitialised reads and out-of-bounds
indices produce no diagnostic. **An automated author cannot correct a fault the
compiler never reported.** That asymmetry is the opportunity.

## Positioning

"A C23 compiler with good optimisation" is not a defensible position on its own.
GCC and Clang both invest heavily in C23 and have far more resources; competing
on feature parity is a treadmill against the two projects strongest on exactly
that axis. Three narrower claims are defensible together.

### 1. Native Windows

C support on Windows is the genuine gap. MSVC has prioritised C++ over C for
decades, and the alternatives, clang-cl and MinGW, sit awkwardly beside the
native toolchain. ddc follows the Windows x64 ABI and, with `--direct-coff`,
writes COFF objects whose `.pdata`/`.xdata` unwind records interoperate with
`RtlVirtualUnwind` and native callers. This is a small, winnable beachhead
rather than a global claim.

> Competitive claims about GCC, Clang and MSVC C23 coverage must be re-verified
> before they are used in public material. They move.

### 2. The compiler as the agent's feedback channel

In an automated loop the cycle is *write → compile → read diagnostic → fix*. The
compiler's output **is** the correction signal, which makes diagnostic quality a
primary product surface, not developer-experience polish:

- structured, machine-readable output with stable identifiers;
- precise spans and, where possible, mechanical fixes;
- undefined behaviour converted into hard errors rather than silent
  miscompilation.

See [diagnostics.md](./diagnostics.md).

### 3. Equality saturation as an analysis engine

This is the part that is hard to copy. `src/egraph.c` proves expressions equal,
and constant folding is an e-class analysis that propagates through merges. A
compiler that can prove `x` and `y` denote the same value can also prove that a
branch is always taken, that a shift count always exceeds the operand width,
that an index is always out of range, or that a pointer is always null.
Conventional compilers discard this as transient mid-optimisation state. In ddc
it is the central data structure, so optimisation quality and analysis quality
improve together instead of competing for effort.

## What this means in practice

| Claim | Role |
| --- | --- |
| C23 conformance | Table stakes — gets ddc considered at all |
| Native Windows | Beachhead — the reason to try it |
| Provable-UB diagnostics | Moat — the reason to keep it |
| Beating MSVC on code quality | Credibility — proves the research thesis works |

C23 is necessary but not sufficient. It is the entry ticket, not the product.

## Non-goals

- **Replacing GCC or Clang.** ddc explores code generation as a search problem;
  breadth of target and platform support is not the objective.
- **C++.** Not now, not later.
- **Other targets for the emitted code** before Windows x86-64 is genuinely
  good. Cross-targeting multiplies a foundation; it cannot replace one.
- **Heuristic bug-finding.** ddc reports proofs, not suspicions
  ([diagnostics.md](./diagnostics.md#1-proofs-not-suspicions)).
- **The C23 features [c23-conformance.md](./c23-conformance.md#not-supported)
  places out of scope**, such as decimal floating point.
