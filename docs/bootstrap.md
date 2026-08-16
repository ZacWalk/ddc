# Bootstrap discipline

ddc is written in C so that it can compile itself. That constrains the
compiler's source separately from, and more tightly than, the language the
compiler *accepts*:

- **ddc accepts** C23, plus `defer`, as far as
  [c23-conformance.md](./c23-conformance.md) records.
- **ddc is written in** a conservative C11 subset.

The two must not be allowed to drift together.

## The floor is not "C11"

The real constraint is not the C11 standard but the subset ddc itself
compiles, which is smaller. Conforming C11 is necessary but not sufficient: the
source must also avoid conforming constructs ddc cannot compile.

The operative list of forbidden constructs is in
[AGENTS.md](../AGENTS.md#the-source-subset), the single copy read while writing
code. This document holds the rationale.

## The stage-0 pin

> **Rule:** ddc's own source may only use language features supported by the
> *previous released* version of ddc.

This is the discipline that prevents the ratchet. Without it, every feature
added to the compiler becomes immediately tempting to use *in* the compiler,
which raises the bootstrap floor and pushes self-hosting further away with each
improvement. With it, the floor moves in deliberate, discrete steps: a feature
must ship in a release before the compiler may use it.

- New language features are exercised by `tests/exec`, never by `src/`.
- Raising the floor is an explicit decision, never a side effect of a feature
  landing. The commit that raises it changes AGENTS.md and this document
  together, with the reason and the ddc release that made it possible.

## Enforcement

`CMakeLists.txt` sets `CMAKE_C_STANDARD 11` with `CMAKE_C_EXTENSIONS OFF`.
MSVC does not reject non-conforming C, so CI also builds the compiler and its
unit tests with GCC and Clang on Linux with `-DDDC_PEDANTIC=ON`, which adds
`-pedantic-errors -Wall -Wextra -Werror`, and runs the portable CTest suites.
Tests that assemble, link or run programs need MSVC and run in the Windows job.

The subset itself is held by review, not by a tool: ddc does not compile its own
source. `src/` includes C library headers, which ddc does not supply
([runtime-headers.md](./runtime-headers.md)), and passes and returns structures
by value, which ddc does not support.
