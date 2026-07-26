# TODO

**This file is the only place that records what is or is not implemented.**
Every other document describes *how* something works and links here for status.
If you finish something, tick it here and nowhere else.

- `[x]` done **and covered by tests** — a feature that merely parses is not done
- `[ ]` not started, or partial; partial items say what is missing

Ordering is by dependency and value, not novelty:
land the differentiator early and cheaply, then the large enabling work, then
the moat. The reasoning is in [strategy.md](./strategy.md).

---

## Phase 1 — Diagnostics foundation

*The product differentiator. Cheap, and everything after it benefits.*
Model and rules: [diagnostics.md](./diagnostics.md).

- [x] Accumulating `Diagnostics` with spans, labels and attached notes
- [x] `--diagnostics=json`, deterministic ordering
- [x] Stable codes on every message — registry: [diagnostic-codes.md](./diagnostic-codes.md)
- [x] Warning groups, `-W<group>`, `-Wno-`, `-Werror[=group]`, `-w`
- [x] Fix-its — `Fix`/`edits[]` in the model, rendered in both output formats
- [x] Macro-expansion backtraces — notes naming each macro, its use and its
      definition; where one position hosts several expansions, only the steps
      they agree on are reported
- [x] More warning groups — `unused` under `-Wall`, `unused-parameter` under
      `-Wextra`, opt-in `shadow`; groups may now be off by default

## Phase 2 — C23 quick wins

Feature detail: [c23-conformance.md](./c23-conformance.md).

- [x] `--std=c11|c17|c23`, default `c23`
- [x] `bool`, `true`, `false`, `static_assert`, `alignof` keywords
- [x] Binary literals, digit separators
- [x] Empty initialiser `= {}`, labels at end of a compound statement
- [x] `unreachable()`
- [x] `alignas` / `_Alignas` on objects and members, up to 16 bytes — the
      alignment both backends can guarantee; stricter requests are rejected
      with `ddc.limit.over-alignment`
- [x] Encoding prefixes on character constants and string literals — `u8`, `u`,
      `U` and `L`, with `\u`/`\U` universal character names
- [ ] `thread_local` — TLS data placement, thread-relative accesses and CRT
      directory integration in both backends. MASM supports `.tls$` sections
      with `OPTION DOTNAME`, so direct-COFF completion is not a prerequisite.
      Requirements: [c23-conformance.md](./c23-conformance.md#thread_local-requires-tls-backend-support)

## Phase 3 — `defer`

[N3199](https://www.open-std.org/jtc1/sc22/wg14/www/docs/n3199.htm), a C2y TS —
**not C23**. Design and restrictions: [c23-conformance.md](./c23-conformance.md#defer-n3199).

- [x] `defer` behind `-fdefer`, with replay on scope exit, `break`, `continue` and `return`
- [x] Lift the label restriction — labels within deferred bodies use a separate
      IR namespace for each cleanup replay, with function-wide source validation
- [x] Lift the `goto` restriction — scope-exit cleanup, forward/backward jumps,
      idempotent registration and implicit secondary scopes; jumps entering or
      leaving deferred bodies or bypassing registration are diagnosed

## Phase 4 — Typed-AST C23 features

*Cheap because every AST node already carries a resolved `Type *`.*

- [x] `typeof`, `typeof_unqual`
- [x] `auto` type inference
- [x] Enumerations with a fixed underlying type
- [x] `[[attributes]]` syntax, unknown names warn under `-Wattributes`
- [ ] `nullptr` — a `void *` constant; `nullptr_t` is not a distinct type
- [ ] `constexpr` — integer objects only; other types are merely `const`
- [x] `[[noreturn]]` — retained across function redeclarations and lowered to
      `IR_FLAG_NORETURN` with explicit call-path termination; `_Noreturn`,
      expression alternatives, side effects and deferred cleanup covered by tests
- [ ] `[[deprecated]]`, `[[maybe_unused]]`, `[[fallthrough]]`, `[[nodiscard]]` —
      partial: `maybe_unused` suppresses local-variable warnings; broader
      attribute diagnostic coverage remains

## Phase 5 — Preprocessor and headers

*The hinge. The library work and self-hosting both depend on it.*
Header plan: [runtime-headers.md](./runtime-headers.md).

- [x] Object-like and function-like macros, `#`, `##`
- [x] `__VA_ARGS__`, `__VA_OPT__`
- [x] `#if`/`#ifdef`/`#ifndef`/`#elif`/`#elifdef`/`#elifndef`/`#else`/`#endif`, `defined()`
- [x] `#include` with `-I` search paths, `#undef`, `#error`, `#warning`
- [x] `__STDC__`, `__STDC_VERSION__`, `__FILE__`, `__LINE__`
- [x] Diagnostics file table, so included files report their own positions
- [x] `#pragma once` — physical-file identity handles aliases and recursive
      includes, respects inactive branches, and resets between translation units
- [x] `#line` — macro-expanded decimal operands, presumed filenames/lines for
      builtins and diagnostics, physical offsets/fix-its and include paths;
      LF/CRLF splices and preprocessing-number boundaries covered by tests
- [ ] `#embed`
- [ ] Freestanding headers: `<stddef.h>`, `<stdint.h>`, `<limits.h>`, `<stdarg.h>`, `<float.h>`, …
- [ ] Hosted headers over the UCRT ABI: `<stdio.h>`, `<stdlib.h>`, `<string.h>`, `<math.h>`
- [ ] `<stdbit.h>`, `<stdckdint.h>` — the visible C23 library win
- [ ] `printf` `%b`/`%B` — UCRT will not do this; needs a shim

## Phase 6 — C99/C11 gap closure

- [x] `_Generic`
- [x] Designated initialisers
- [x] Compound literals
- [x] Anonymous structs and unions, and brace elision in initialisers
- [x] `_Static_assert`, `_Alignof`
- [ ] Aggregates passed and returned by value
- [x] Multiple translation units — separate source/object compilation and linking;
      cross-unit calls/data, static isolation, both backends, per-input flags,
      collision-safe outputs and failure-path preservation covered by tests
- [ ] Bit-fields
- [ ] VLAs, `long double`

## Phase 7 — Conformance measurement

Rules: [c23-conformance.md](./c23-conformance.md#measuring-conformance).

- [x] **Pedantic CI build** (`gcc`/`clang -std=c11 -pedantic-errors`) — see
      [bootstrap.md](./bootstrap.md#1-a-pedantic-conformance-build-in-ci).
      GCC/Clang CI matrix, strict CMake mode and portable CTest suites;
      GCC build/tests validated locally
- [ ] Integrate **c-testsuite** into the exec harness
- [ ] **Justify or retract `__STDC_VERSION__`** — `pp.c` already reports
      `202311L`, which this checklist does not yet justify
- [x] Confirm unnamed function parameters and K&R rejection with tests — C23
      definitions preserve unnamed register and stack argument positions on both
      backends; parser checks reject K&R definitions and cover C11/C17 prototypes
- [x] Publish this checklist as the public conformance claim — linked explicitly
      from the [README](../README.md#what-works), without claiming full ISO C23 compliance

## Phase 8 — The moat

Provable diagnostics from the e-graph. Tiers: [diagnostics.md](./diagnostics.md#analysis-tiers).

- [ ] Tier 2 — flow-sensitive checks from SSA construction
- [ ] Tier 3 — provable undefined behaviour, on an `-O`-independent budget
- [ ] Tier 4 — runtime instrumentation for what cannot be proven statically

## Phase 9 — Optimiser

Targets and methodology: [performance.md](./performance.md).
Current standing is in the [README](../README.md#where-it-stands).

- [ ] Memory optimisation — redundant load elimination, store forwarding, alias analysis
- [ ] Complete direct-COFF coverage — variadic definitions, broader ABI
- [ ] Unified scheduling and register allocation
- [ ] Optimal DAG instruction selection
- [ ] Auto-vectorisation for AVX2 — the largest lever on array kernels
- [ ] SMT-driven superoptimisation
- [ ] Polyhedral loop transformation
- [ ] Grow the benchmark set ([why](./performance.md#benchmark-set))

## Phase 10 — Self-hosting

Rules and the stage-0 pin: [bootstrap.md](./bootstrap.md).

- [ ] ddc parses its own source (`--syntax-only` in CI)
- [ ] ddc compiles its own source to linkable objects
- [ ] Fixed point: stage2 and stage3 binaries byte-identical

---

## Continuous

Not phase-ordered; these must keep pace with every change.

- [x] Differential testing — every exec program built at `-O0` and `-O2` and compared
- [x] Both backends compared on every exec program
- [x] Keep the diagnostic registry complete — every emitted code documented;
      CTest checks source/header code literals against registry rows, with
      positive and negative checker regressions
