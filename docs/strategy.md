# Strategy

## Goals

1. **Agent-friendly diagnostics and static analysis** — machine-readable
   errors, warnings and (as a direction) provable-UB checks, designed for an
   automated write/compile/fix loop ([diagnostics.md](./diagnostics.md)).
2. **C23 conformance, plus `defer`** — a modern C front end, measured against a
   public list of what is supported rather than asserted
   ([c23-conformance.md](./c23-conformance.md)).
3. **The compiler itself written in C11** — a conservative, self-imposed
   subset, so that ddc can compile itself ([bootstrap.md](./bootstrap.md)).
4. **Windows x86-64 first, plus the self-contained DOS target** — native COFF,
   native Win64 ABI and unwind metadata on Windows, alongside the 16-bit DOS
   backend and in-memory library built for libdos ([dos.md](./dos.md)).
5. **Its own C runtime headers** — a direction rather than current state: ddc
   currently ships no C library headers ([runtime-headers.md](./runtime-headers.md)),
   with the goal of declaring the C23 library surface against the UCRT ABI
   instead of parsing Microsoft's headers.
6. **Generated code competitive with or faster than `cl /O2`** — a target
   tracked against a defined benchmark set ([performance.md](./performance.md),
   [README.md](../README.md#where-it-stands)), not a blanket claim across all C.

This document explains why; [AGENTS.md](../AGENTS.md) maps each topic to the
document that owns it.

## The observation

C is unusually well suited to machine-generated code:

- The language surface is small enough to hold entirely in context: no
  template metaprogramming, trait resolution or inheritance graph.
- There is **no hidden control flow** — no exceptions, destructors, operator
  overloading or coroutines. What the text says is what executes, and
  reasoning about a C function requires only that function.
- Compilation is fast, which matters when the edit/build/test loop runs
  thousands of times unattended.
- There is no package-manager archaeology to perform before code can build.

C's weakness for the same use is as sharp: a plausible-looking program can be
silently wrong. Undefined behaviour, uninitialised reads and out-of-bounds
indices produce no diagnostic. **An automated author cannot correct a fault the
compiler never reported.** That asymmetry is the opportunity.

## Positioning

"A C23 compiler with good optimisation" is not a defensible position on its
own. GCC and Clang both invest heavily in C23 and have far more resources;
competing on feature parity is a treadmill against the two projects strongest
on exactly that axis. Three narrower claims are defensible together.

### 1. Native Windows

C support on Windows is the genuine gap. MSVC has prioritised C++ over C for
decades, and the alternatives, clang-cl and MinGW, sit awkwardly beside the
native toolchain. ddc follows the Windows x64 ABI and, with `--direct-coff`,
writes COFF objects whose `.pdata`/`.xdata` unwind records interoperate with
`RtlVirtualUnwind` and native callers: a small, winnable beachhead rather than
a global claim.

> Competitive claims about GCC, Clang and MSVC C23 coverage must be
> re-verified before they are used in public material. They move.

### 2. The compiler as the agent's feedback channel

In an automated loop the cycle is *write → compile → read diagnostic → fix*.
The compiler's output **is** the correction signal, which makes diagnostic
quality a primary product surface, not developer-experience polish
([diagnostics.md](./diagnostics.md)):

- structured, machine-readable output with stable identifiers;
- precise spans and, where possible, mechanical fixes;
- reserving `ddc.ub.*` for provable undefined behaviour once e-graph-backed
  analyses are added (none is emitted yet; see
  [diagnostics.md](./diagnostics.md) and
  [diagnostic-codes.md](./diagnostic-codes.md#namespaces)).

### 3. Equality saturation as optimiser and analysis foundation

This is the part that is hard to copy. `src/egraph.c` proves expressions equal,
and constant folding is an e-class analysis that propagates through merges
([optimisation.md](./optimisation.md#equality-saturation)). Today that e-graph
drives algebraic optimisation, code motion and extraction; because it retains
equivalences instead of discarding them between passes, the same structure is
also positioned to support proof-based diagnostics (always-taken branches,
out-of-range shifts, provably null dereferences) without inventing a separate
analysis framework.

## What this means in practice

| Claim | Role |
| --- | --- |
| C23 conformance | Table stakes — gets ddc considered at all |
| Native Windows (+ standalone DOS) | Beachhead — the reason to try it |
| Actionable diagnostics & future provable-UB checks | Moat — the reason to keep it |
| Matching or beating MSVC on code quality | Credibility — proves the research thesis works |

C23 is necessary but not sufficient: the entry ticket, not the product.

## Non-goals

- **Replacing GCC or Clang.** ddc explores code generation as a search problem;
  breadth of target and platform support is not the objective.
- **C++.** Not now, not later.
- **Broad cross-platform codegen sprawl** (Linux ELF, macOS Mach-O, ARM64)
  while Windows x86-64 is still the primary focus; the 16-bit DOS target exists
  as a narrow, self-contained companion for libdos ([dos.md](./dos.md)).
- **Heuristic bug-finding.** ddc reports proofs, not suspicions
  ([diagnostics.md](./diagnostics.md#1-proofs-not-suspicions)).
- **The C23 features [c23-conformance.md](./c23-conformance.md#not-supported)
  places out of scope**, such as decimal floating point.
