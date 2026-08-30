# Working on ddc

ddc is an optimising C compiler: [README.md](README.md) says what it is and how
to build, run and test it, and [docs/](docs/) holds one document per subject.

```powershell
pwsh -NoProfile -File ./dd.ps1 doctor --json
pwsh -NoProfile -File ./dd.ps1 build --non-interactive
pwsh -NoProfile -File ./dd.ps1 test --label ddc --non-interactive
```

## Where things are decided

**Each fact has exactly one owner — link to it rather than restating it, here or
in code comments.** If two documents disagree, the owner wins. Update the owner
in the commit that changes what it describes.

| Document | Sole authority for |
| --- | --- |
| [docs/c23-conformance.md](docs/c23-conformance.md) | **What ddc supports and what it does not**, `defer`, the scope of the C23 work |
| [docs/design.md](docs/design.md) | Pipeline, IR, optimiser and the backends |
| [docs/dos.md](docs/dos.md) | The DOS target: what it adds, changes and refuses, its data model, calling convention, runtime and the library interface in `include/ddc.h` |
| [docs/diagnostics.md](docs/diagnostics.md) | Diagnostic model, output formats, the rules a diagnostic satisfies |
| [docs/diagnostic-codes.md](docs/diagnostic-codes.md) | The code and warning-group registry |
| [docs/runtime-headers.md](docs/runtime-headers.md) | Headers and the C runtime ddc links against |
| [docs/bootstrap.md](docs/bootstrap.md) | Self-hosting rules and the rationale for the source subset |
| [docs/performance.md](docs/performance.md) | Benchmark target, methodology and analysis |
| [docs/strategy.md](docs/strategy.md) | Goals, positioning, differentiation, non-goals |
| [README.md](README.md) | The public summary, usage and **measured benchmark numbers** |
| This file | How to work here; the source subset rules |

## Honesty rules

The conformance and performance claims are the project's credibility, and easy
to erode by accident:

- **A document claims support only for what has tests**, not for what merely
  parses.
- **Documents describe ddc as it is.** A gap is a present fact ("bit-fields are
  not supported", with its `ddc.limit.*` code), never an intention; plans,
  orderings and history stay out.
- **Only [README.md](README.md) reports measured numbers.**
  [docs/performance.md](docs/performance.md) owns the target and methodology and
  links to the figures.
- Never compare a benchmark ratio with numbers from another machine or session.
- `__STDC_VERSION__` advances only when the feature set justifies it.
- `defer` is [N3199](https://www.open-std.org/jtc1/sc22/wg14/www/docs/n3199.htm),
  a C2y TS — not C23. Keep the two claims separate.

## The source subset

**This section is the operative rule; [docs/bootstrap.md](docs/bootstrap.md)
holds the rationale.** ddc is meant to compile itself, so its own source keeps
to a conservative subset, deliberately narrower than the language ddc accepts.

> **The stage-0 pin: ddc's own source may only use language features supported
> by the previous released ddc.**

A new language feature is exercised by `tests/exec`, never by the compiler's
source. Forbidden in `src/`:

- VLAs
- `_Generic`
- Compound literals
- Designated initialisers
- Bit-fields
- Aggregates passed or returned by value
- Anything beyond simple object-like and function-like macros

VLAs, bit-fields and aggregates passed or returned by value are ddc's own gaps
([not supported](docs/c23-conformance.md#not-supported)) rather than taste;
each lifts only through the stage-0 pin, never opportunistically.

**Standard version.** The bootstrap floor is C11, enforced by `CMakeLists.txt`'s
`CMAKE_C_STANDARD 11` with `CMAKE_C_EXTENSIONS OFF`. Never raise it to gain a
language feature: raising the floor is a deliberate decision, recorded in
[docs/bootstrap.md](docs/bootstrap.md).

## The build system

- `dd.ps1` and `.dd/` are the [dd](https://github.com/ZacWalk/dd) build driver,
  vendored unmodified, with file hashes in
  [docs/dd-upstream.json](docs/dd-upstream.json); never customise them for
  application behaviour. dd documents its
  [two modes](https://github.com/ZacWalk/dd/blob/main/docs/mcp.md#two-modes)
  and [commands](https://github.com/ZacWalk/dd/blob/main/docs/cli.md#commands).
- Project settings live in `dd.psd1` and `CMakeLists.txt`. The manifest is a
  data-only hashtable loaded with `Import-PowerShellDataFile`: never dot-source
  or evaluate it, preserve its schema, and keep `targets` an array.
- Automate with `--non-interactive` and `--json`. Result schema 1 carries `ok`,
  `exitCode`, `data`, `errors` and `logs`; preserve nonzero exit codes and read
  the full log before concluding anything.
- Preview mutations with `--dry-run`. Dry runs execute project code; they are
  not a sandbox.
- Dependency URLs and pins live in `cmake/dd-dependencies.json`; ddc has none.
  Do not update pins, install system packages, reset local cache edits, commit
  or push without being asked.
- `dd run ddc '--' ARGS` runs the built compiler; keep the `--` quoted, since
  PowerShell drops a bare one. `dd targets --json` lists targets.

## Project specifics

- ddc builds with MSVC on Windows, and with GCC or Clang for the strict C11
  check, but compiles Windows programs only on Windows. `CMakeLists.txt` finds
  `ml64.exe` and `link.exe` beside the configured `cl.exe` and bakes their paths
  and the library search paths into the configuration header generated from
  [`src/ddc_config.h.in`](src/ddc_config.h.in), which the driver uses to
  assemble and link. Tests that assemble, link or run Windows programs are
  registered only with MSVC.
- The DOS target needs no external tool and compiles and links on any host. Its
  library, `ddc::core` with [include/ddc.h](include/ddc.h), is built for other
  projects through `add_subdirectory` or `FetchContent`, where ddc adds no tests
  and sets neither output directories nor the MSVC runtime
  ([docs/dos.md](docs/dos.md)).
- Write `src/` in [the source subset](#the-source-subset).
- Format with `dd fmt`: clang-format over `include`, `src` and `tests` only,
  found only on PATH (Visual Studio installs one in `VC\Tools\Llvm\x64\bin`).
  `.clang-format` sets the style: tabs, Allman braces, 120 columns.
  `.clang-format-ignore` lists the programs the tests and benchmarks compile,
  which are never reformatted.
- Keep every build warning-free: MSVC compiles all targets at `/W4`, and the
  strict GCC and Clang build is in
  [docs/bootstrap.md](docs/bootstrap.md#enforcement). Keep the bug-finding and
  performance checks `.clang-tidy` selects clean too.
- A language feature usually touches `lex.c`, `parse.c`, `lower.c` and `x64.c`,
  in that order, and `i86.c` when it brings a new IR operation; statement-level
  sugar such as `defer` touches only `parse.c` and `lower.c`. An optimisation
  usually touches only `opt.c`. The preprocessor, `pp.c`, sits between `lex.c`
  and `parse.c` and works on tokens, so a language feature rarely changes it.
- IR instructions are integer ids, not pointers. Pure and effectful
  instructions are separated; only effectful ones are pinned
  ([docs/design.md](docs/design.md#pipeline)).

## Adding a diagnostic

1. **Give it a stable code** (for example `ddc.type.invalid-shift-operand`) and,
   for a warning, a group. The code is a required parameter of `diag_error` and
   `diag_warning`, so an uncoded diagnostic will not compile. Codes are
   permanent once published; message text may be reworded.
2. **Register it** with a row of its own in
   [docs/diagnostic-codes.md](docs/diagnostic-codes.md); the
   `ddc_diagnostic_registry` CTest check fails on any code in `src/` without
   one. A consumer holding only the code must be able to find out what the rule
   is and how to fix it.
3. **Prove it.** Beyond classic warnings, report only a fault that is
   demonstrably reachable; heuristic checks go in an opt-in group, off by
   default ([why](docs/diagnostics.md#1-proofs-not-suspicions)).
4. **Keep it `-O`-independent.** Analysis derived from the e-graph runs on its
   own fixed budget, so `-O0` and `-O2` report the same set
   ([why](docs/diagnostics.md#2-diagnostics-must-not-vary-with--o)).
5. **Keep output deterministic.** Report through `Diagnostics`, which renders in
   position order with emission order breaking ties
   ([docs/diagnostics.md](docs/diagnostics.md#4-deterministic-ordering)).

## Testing

- `tests/unit` holds checks below the level of a whole program: every stage,
  including the e-graph, in `unit_tests.c`; preprocessing directives in
  `pp_directive_tests.c`; standard-mode parsing in `conformance_tests.c`;
  object serialisation and instruction bytes in `coff_tests.c` and
  `x64_encode_tests.c`; and the DOS target's instruction bytes, branch layout,
  data model and library interface in `dos_tests.c`.
- `tests/exec/*.c` are compiled, linked and run, and pass by exiting zero. An
  optional `NAME.expected` also compares stdout, and an optional `NAME.flags`
  (one argument per line) selects a non-default dialect such as `-fdefer`.
  Every program is built at `-O0`, `-O2` and `-O3` and the runs compared: the
  main defence against optimiser bugs. Backend or optimiser work should add a
  program here.
- Exec programs may `#include` files; a quoted path resolves relative to the
  including file. ddc supplies no C library headers
  ([docs/runtime-headers.md](docs/runtime-headers.md)), so programs declare the
  CRT functions they call, such as `printf`.
- `tests/link` and `tests/run_link_tests.ps1` cover the driver: several inputs,
  object inputs, options applied to every input, and failure handling.
- `tests/coff`, `tests/ir` and their runners link ddc's objects to MSVC-built
  harnesses that check relocations, the ABI and Windows unwinding. Unsupported
  direct-backend constructs must fail explicitly, never fall back to MASM.
- `tests/dos/*.c` are self-checking DOS programs
  ([docs/dos.md](docs/dos.md#tests)), built by `tests/run_dos_tests.cmake`. One
  passes when it exits zero and prints `NAME.expected`, or `ok` without one;
  `NAME.sources` lists further units to link and `NAME.flags` further
  arguments. The `arith*.c` and `conversions.c` programs spell out every
  expected value, worked out under the DOS data model. A change to `i86.c`
  should come with a program here.
- `bench/run_bench.ps1` compares ddc with `cl /O2` on `bench/*.c`. Use it,
  under the measurement rules in
  [docs/performance.md](docs/performance.md#methodology), to justify
  optimisation work rather than guessing; single-run numbers are not evidence.

## AI tools

The optional project-local MCP server is configured in `.vscode/mcp.json` and
runs on PowerShell 7.4+ with no external packages. Add `--allow-execution` to
its arguments only after the user authorises running project code.
