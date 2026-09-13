# Working on ddc

ddc is an optimising C compiler. [README.md](README.md) describes the
architecture and what works today; [docs/](docs/) holds the plans, starting with
[docs/strategy.md](docs/strategy.md). This file covers how to work in the
repository.

```powershell
pwsh -NoProfile -File ./dd.ps1 doctor --json
pwsh -NoProfile -File ./dd.ps1 build --non-interactive
pwsh -NoProfile -File ./dd.ps1 test --non-interactive
```

## Where things are decided

Plans live in [docs/](docs/), starting with the checklist in
[docs/todo.md](docs/todo.md). **Each fact has exactly one owner — link to it
rather than restating it, here or in code comments.** If two documents disagree,
the owner below wins.

| Document | Sole authority for | Update it when |
| --- | --- | --- |
| [docs/todo.md](docs/todo.md) | **What is done and what is not**, and the order of the remaining work | You finish, start or resequence anything |
| [docs/strategy.md](docs/strategy.md) | Goals, positioning, differentiation, non-goals | The goals or their rationale change |
| [docs/diagnostics.md](docs/diagnostics.md) | Diagnostic model, JSON schema, analysis tiers | You change the model or add a tier |
| [docs/diagnostic-codes.md](docs/diagnostic-codes.md) | The code and warning-group registry | You add or change a diagnostic |
| [docs/c23-conformance.md](docs/c23-conformance.md) | C23 scope, `defer` design, conformance measurement | A rule or a design decision changes |
| [docs/bootstrap.md](docs/bootstrap.md) | Self-hosting rules and enforcement rationale | The bootstrap floor moves |
| [docs/runtime-headers.md](docs/runtime-headers.md) | Header set, CRT/UCRT ABI decisions | A header or CRT dependency changes |
| [docs/performance.md](docs/performance.md) | Benchmark methodology and targets | The methodology or targets change |
| [README.md](README.md) | The public summary and **current measured numbers** | Behaviour or benchmarks change |
| This file | How to work here; the source subset rules | The workflow or subset changes |

Three consequences, because they are the ones most often violated:

- **Only [docs/todo.md](docs/todo.md) records status.** Topic documents describe
  *what* and *why* and must read as timeless; they never say "not yet
  implemented". If you need to say something is missing, tick or untick it there.
- **Only [docs/todo.md](docs/todo.md) contains an ordering.**
- **Only [README.md](README.md) reports measured numbers.**
  [docs/performance.md](docs/performance.md) owns targets and methodology and
  links for the figures.

## The source subset

**This section is the operative rule. [docs/bootstrap.md](docs/bootstrap.md)
holds the rationale.**

ddc must eventually compile itself, so its own source is restricted to a
conservative subset — deliberately narrower than the language ddc accepts.

> **The stage-0 pin: ddc's own source may only use language features supported
> by the previous released ddc.**

A new C23 feature is exercised by `tests/exec`, never by the compiler's source.
Without this rule every feature added becomes immediately tempting to use
internally, which raises the bootstrap floor and pushes self-hosting further
away with each improvement.

Forbidden in `src/`:

- VLAs
- `_Generic`
- Compound literals
- Designated initialisers
- Bit-fields
- Aggregates passed or returned by value
- Anything beyond simple object-like and function-like macros

The last four are constraints imposed by ddc's own gaps rather than by taste;
they will lift as the front end grows, but only via the stage-0 pin, never
opportunistically.

**Standard version.** The bootstrap floor is C11, and `CMakeLists.txt` sets
`CMAKE_C_STANDARD 11` with `CMAKE_C_EXTENSIONS OFF` to enforce it. Do not raise
this to gain a language feature; raising the floor is a deliberate decision
recorded in [docs/bootstrap.md](docs/bootstrap.md).

## The build system

- Project settings live in `dd.psd1` and `CMakeLists.txt`. The manifest is a
  data-only hashtable loaded with `Import-PowerShellDataFile`; preserve its
  schema and keep `targets` an array. Never dot-source or evaluate it.
- Do not customise `.dd/` for application behaviour. It is the vendored driver.
- Use `--non-interactive` and `--json` for automation. Result schema 1 carries
  `ok`, `exitCode`, `data`, `errors` and `logs`; preserve nonzero exit codes and
  read the full log before concluding anything.
- Preview mutations with `--dry-run`. Dry runs execute project code; they are
  not a sandbox.
- Dependency URLs and pins live in `cmake/dd-dependencies.json`. ddc currently
  has none. Do not update pins, install system packages, reset local cache edits,
  commit or push without being asked.
- `dd run ddc -- ARGS` runs the built compiler; `dd targets --json` lists targets.

## Project specifics

- Builds are Windows-only in practice. `CMakeLists.txt` locates `ml64.exe` and
  `link.exe` next to the configured `cl.exe` and bakes the paths plus the
  library search paths into a generated `ddc_config.h`, which the driver uses to
  assemble and link. The end-to-end test target is skipped when MSVC is absent.
- Write C that ddc itself will eventually have to compile — see
  [The source subset](#the-source-subset) above.
- Adding a language feature usually touches `lex.c`, `parse.c`, `lower.c` and
  `x64.c` in that order. Adding an optimisation usually touches only `opt.c`.
  Statement-level sugar such as `defer` touches `parse.c` and `lower.c` only.
  The preprocessor in `pp.c` sits between `lex.c` and `parse.c` and works on
  tokens, so it rarely needs changing for a language feature.
- IR instructions are integer ids, not pointers. Pure and effectful instructions
  are separated; only effectful ones are pinned.

## Adding a diagnostic

Diagnostics are a primary product surface, not developer-experience polish. When
adding one:

1. **Give it a stable code** (for example `ddc.ub.shift-width`) and, for a
   warning, a group. The code is a required parameter of `diag_error` and
   `diag_warning`, so an uncoded diagnostic will not compile. Codes are
   permanent once published; message text may be reworded.
2. **Register it** in [docs/diagnostic-codes.md](docs/diagnostic-codes.md). A
   consumer holding only the code must be able to find out what the rule is and
   how to fix it.
3. **Prove it.** Above the classic-warning tier, only report a fault that is
   demonstrably reachable. A confident wrong diagnostic is worse than silence,
   because an automated consumer will edit working code to silence it. Heuristic
   checks go in an opt-in group, off by default.
4. **Keep it `-O`-independent.** Analysis derived from the e-graph must run on
   its own fixed budget so `-O0` and `-O2` report the same set. A build that is
   quiet at `-O0` and noisy at `-O2` destroys trust in both.
5. **Keep output deterministic** — sorted by file, then offset, then code.

## Testing

- `tests/unit/unit_tests.c` holds unit checks for every stage, including the
  e-graph. `tests/unit/coff_tests.c` and `tests/unit/x64_encode_tests.c` cover
  object serialization and instruction bytes. Add cases there for anything
  below the level of a whole program.
- `tests/exec/*.c` are compiled, linked and run. A test passes when it exits
  zero; add an optional `NAME.expected` to also compare stdout, and an optional
  `NAME.flags` (one argument per line) for programs needing a non-default
  dialect such as `-fdefer`. Every program is
  built at both `-O0` and `-O2` and the two runs compared, which is the main
  defence against optimiser bugs. New backend or optimiser work should come with
  a program here.
- Exec tests may now use `#include`; the preprocessor resolves quoted paths
  relative to the including file. The ddc-supplied C library headers do not
  exist yet — see [docs/runtime-headers.md](docs/runtime-headers.md) — so tests
  still forward-declare CRT functions such as `printf`.
- `tests/coff/` and `tests/run_coff_tests.ps1` validate opt-in direct objects
  against an MSVC-built harness, including relocations and Windows unwinding.
  Unsupported direct-backend constructs must fail explicitly, not fall back to
  MASM.
- `bench/run_bench.ps1` compares ddc against `cl /O2` on `bench/*.c`, verifies
  the outputs match, and reports the ratio. Use it to justify optimisation work
  rather than guessing. Follow the measurement rules in
  [docs/performance.md](docs/performance.md#methodology) — medians of at least
  15 runs, alternated, same machine. Single-run numbers are not evidence.

## Honesty rules

The conformance and performance claims are the project's credibility, and they
are easy to erode by accident:

- A feature is **done** in [docs/todo.md](docs/todo.md) only when it has tests.
  Not when it parses.
- Never compare a benchmark ratio against numbers from a different machine or
  session.
- `__STDC_VERSION__` advances only when the feature set justifies it.
- `defer` is [N3199](https://www.open-std.org/jtc1/sc22/wg14/www/docs/n3199.htm),
  a C2y TS — not C23. Keep the two claims separate.

## AI tools

The optional project-local MCP server is configured in `.vscode/mcp.json` and
runs on PowerShell 7.4+ with no external packages. Add `--allow-execution` to its
arguments only after the user authorises running project code.

## dd modes

dd has two modes, and the command line selects between them.

**CLI mode** is the default and the single behavior owner. Each verb runs once,
prints one schema 1 result envelope and exits:

```pwsh
pwsh -NoProfile -File ./dd.ps1 test --json
pwsh -NoProfile -File ./dd.ps1 build debug
```

**MCP mode** starts with `dd mcp`. The process becomes a stdio JSON-RPC server and
stays alive until stdin closes, adapting typed MCP requests onto CLI mode — each
tool call runs as a child `dd` invocation and returns that command's envelope.

MCP mode owns stdout for protocol messages, so it prints no result envelope,
rejects `--json`, and sends diagnostics to stderr. Its workspace boundary is the
project root. Register the client configuration with `dd ide --mcp`; add
`--allow-execution` only when project-code execution is intended.
