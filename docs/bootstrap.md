# Bootstrap discipline

ddc constrains its own source separately from, and more tightly than, the language it *accepts*:

- **ddc accepts** C23, plus `defer`, as far as [c23-conformance.md](./c23-conformance.md) records.
- **ddc is written in** a conservative C11 subset.

The two must not drift together. The operative list of forbidden constructs is in
[AGENTS.md](../AGENTS.md#the-source-subset), the single copy read while writing code; this document holds the
rationale.

## The floor is not "C11"

The real constraint is the subset ddc itself compiles, which is smaller than C11. Conforming C11 is necessary but not
sufficient: the source must also avoid conforming constructs ddc cannot compile, such as a structure passed or
returned by value ([c23-conformance.md](./c23-conformance.md#limits)).

## No ratchet

> **Rule:** a language feature ddc gains is not used in ddc's own source.

Without the rule, every feature added to the compiler is immediately tempting to use *in* the compiler, raising the
floor with each improvement and moving ddc's source away from the C that ddc compiles. With it, the floor moves in
deliberate, discrete steps:

- New language features are exercised by `tests/exec`, never by `src/`.
- Raising the floor is an explicit decision, never a side effect of a feature landing: the change that raises it
  changes AGENTS.md and this document together, with the reason.

## Enforcement

`CMakeLists.txt` sets `CMAKE_C_STANDARD 11` with `CMAKE_C_EXTENSIONS OFF`. With GCC or Clang, `-DDDC_PEDANTIC=ON` adds
`-pedantic-errors -Wall -Wextra -Werror`, which refuses what ISO C11 does not allow. CI builds the compiler and its
unit tests that way with GCC, in Release on Linux x64 and ARM64, and runs the portable CTest suites; the Clang build is
run by hand. The Windows job runs `dd.ps1 test-release`, which adds the tests that assemble, link or run Windows
programs and need MSVC. CI has no DOS emulator, so the DOS run tests skip there ([dos.md](./dos.md#tests)).

The subset itself is held by review, not by a tool: ddc does not compile its own source, which passes and returns
structures by value ([AGENTS.md](../AGENTS.md#the-source-subset)).

## Where this lives

| Subject | Where |
| --- | --- |
| The C11 floor | `CMakeLists.txt`: `CMAKE_C_STANDARD`, `CMAKE_C_EXTENSIONS` |
| The strict build | `CMakeLists.txt`: `DDC_PEDANTIC`; `.github/workflows/ci.yml`: the `linux` job |
| The Windows-only tests | `CMakeLists.txt`: the tests under `if(DDC_PWSH AND MSVC)` |
| The constructs ddc refuses | `src/lower.c`: `lower_call`, `lower_function`; `src/parse.c` |
| Programs for new features | `tests/exec/` |
