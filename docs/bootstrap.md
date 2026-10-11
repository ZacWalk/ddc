# Bootstrap discipline

ddc constrains its own source separately from, and more tightly than, the language it *accepts*:

- **ddc accepts** C23, plus `defer`, as far as [c23-conformance.md](./c23-conformance.md) records.
- **ddc is written in** a conservative C11 subset.

The two must not drift together. The operative list of forbidden constructs is in
[AGENTS.md](../AGENTS.md#the-source-subset), the single copy read while writing code; this document holds the
rationale.

## The floor is not "C11"

The real constraint is the subset ddc itself compiles, which is smaller than C11. Conforming C11 is necessary but not
sufficient: the source must also avoid conforming constructs ddc cannot compile, such as bit-fields
([c23-conformance.md](./c23-conformance.md#not-supported)). The headers `src/` includes are the ones ddc supplies
([runtime-headers.md](./runtime-headers.md)), so a library function new to `src/` needs its declaration in `crt/`.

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

ddc compiles its own source for Windows x64, and the `ddc_bootstrap_coff` and `ddc_bootstrap_masm` tests hold it to
that. Each builds ddc with ddc, without a warning, then has the result compile the same source again: the objects, or
with MASM the assembly, must be the same byte for byte. To try another level:

```powershell
pwsh tests\run_bootstrap_tests.ps1 -Ddc build\x64-windows\release\bin\ddc.exe -SourceDir . `
  -GeneratedDir build\x64-windows\release\generated -WorkDir build\bootstrap -Emitter coff -Level 3
```

How long the self-build takes, and how the result compares with a ddc built by `cl`, is in
[performance.md](./performance.md#compiling-ddc).

`ddc_vector_experiments_coff` and `ddc_vector_experiments_masm` do the same for a program that is not ddc's own: they
build the [vector-experiments](https://github.com/ZacWalk/vector-experiments) checkout beside this one and run its
tests. Without that checkout they are not registered.

## Where this lives

| Subject | Where |
| --- | --- |
| The C11 floor | `CMakeLists.txt`: `CMAKE_C_STANDARD`, `CMAKE_C_EXTENSIONS` |
| The strict build | `CMakeLists.txt`: `DDC_PEDANTIC`; `.github/workflows/ci.yml`: the `linux` job |
| The Windows-only tests | `CMakeLists.txt`: the tests under `if(DDC_PWSH AND MSVC)` |
| The constructs ddc refuses | `src/lower.c`: `lower_call`, `lower_function`; `src/parse.c` |
| The self-build | `tests/run_bootstrap_tests.ps1`, `tests/run_vector_experiments_tests.ps1` |
| Programs for new features | `tests/exec/` |
