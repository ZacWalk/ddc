# Working on ddc

ddc is an optimising C compiler written in C17. See [README.md](README.md) for
the architecture; this file covers how to work in the repository.

```powershell
pwsh -NoProfile -File ./dd.ps1 doctor --json
pwsh -NoProfile -File ./dd.ps1 build --non-interactive
pwsh -NoProfile -File ./dd.ps1 test --non-interactive
```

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
- Write C that ddc itself will eventually have to compile: no VLAs, no
  `_Generic`, no compound literals, and keep macros simple. Self-hosting is on
  the roadmap and every exotic construct used here becomes work later.
- Adding a language feature usually touches `lex.c`, `parse.c`, `lower.c` and
  `x64.c` in that order. Adding an optimisation usually touches only `opt.c`.

## Testing

- `tests/unit/unit_tests.c` holds unit checks for every stage, including the
  e-graph. Add cases there for anything below the level of a whole program.
- `tests/exec/*.c` are compiled, linked and run. A test passes when it exits
  zero; add an optional `NAME.expected` to also compare stdout. Every program is
  built at both `-O0` and `-O2` and the two runs compared, which is the main
  defence against optimiser bugs. New backend or optimiser work should come with
  a program here.
- `bench/run_bench.ps1` compares ddc against `cl /O2` on `bench/*.c`, verifies
  the outputs match, and reports the ratio. Use it to justify optimisation work
  rather than guessing.

## AI tools

The optional project-local MCP server is configured in `.vscode/mcp.json` and
runs on PowerShell 7.4+ with no external packages. Add `-AllowExecution` to its
arguments only after the user authorises running project code.
