# ddc

ddc is an optimising C compiler written in C11. It builds Windows x86-64 programs on Windows, through MASM or its own
COFF writer and MSVC's linker, and 16-bit DOS programs on Windows, Linux and macOS through the library `ddc::core`,
which libdos links into demu. The workspace's shared rules are in [dd's docs](../dd/README.md); this file holds what is
particular to ddc.

## Commands

Run from the repository root: `.\dd.ps1 <command>` in PowerShell on Windows, `./dd <command>` on Linux and macOS.

| Task | Command |
| --- | --- |
| Build Debug and Release | `.\dd.ps1 build` (`debug`, `release` for one) |
| Test, headless | `.\dd.ps1 test-debug` (`test-release`, `test` for both) |
| One CTest test | `.\dd.ps1 test-debug -R ddc_unit`: arguments after a test command go to `ctest` |
| Some Windows or DOS programs, a strict C11 build, the benchmarks | below |
| Sanitizers | `.\dd.ps1 asan` (ASan; GCC adds UBSan) |
| Format | `.\dd.ps1 fmt` |
| Run the compiler | `.\dd.ps1 run <ddc arguments>` (builds Release first) |
| Open the folder in Visual Studio | `.\dd.ps1 vs` |
| MSVC environment in this shell | `.\dd.ps1 env` |

```sh
# The strict C11 build, as CI makes it with GCC: Release finds warnings Debug does not. Add -DCMAKE_C_COMPILER=clang for Clang.
cmake -S . -B build/pedantic -G Ninja -DCMAKE_BUILD_TYPE=Release -DDDC_PEDANTIC=ON
cmake --build build/pedantic && ctest --test-dir build/pedantic --output-on-failure
```

List Windows unit cases with `.\build\x64-windows\debug\bin\ddc_unit_tests.exe --list`; to run one, pass
`ddc.expression_depth` in place of `--list`. The DOS run tests need `demu` from `..\libdos\exe`; without it they skip
unless `-DDDC_REQUIRE_DEMU=ON`. The Windows back-end execution tests need MSVC and PowerShell.

## Layout

- [The pipeline](docs/design.md#the-parts) maps `src/`; the build's `generated/ddc_config.h` records MSVC tool paths.
- `tests/exec/` and `tests/dos/`: programs pass by exiting zero. `NAME.expected` is stdout, `NAME.flags` extra
  arguments, and DOS's `NAME.sources` extra translation units, one per line. `tests/coff/` and `tests/ir/` link to MSVC.
- `docs/diagnostic-codes.md` is data as well as a document: `tests/check_diagnostic_registry.cmake` parses its rows.

## Rules

- **IR identity:** use integer instruction ids, not pointers; only effectful instructions are pinned (`ir_inst_is_pure`).
- **Diagnostics:** report provably reachable faults at every `-O` in source order through `Diagnostics`; the registry
  test requires every code in [docs/diagnostic-codes.md](docs/diagnostic-codes.md).
- **Library:** callers serialise because the compiler has process-wide state; `ddc_dos_compile` returns one packed block.
- **Allocation:** `alloc-sites` is not enabled: `util.c` owns the compiler's CRT heap and scoped OOM recovery, while
  `driver.c` and `main.c` also own CLI buffers. The check would first need to separate or fence those call sites.
- **dd's headers:** change them in dd first ([dd-h.md](../dd/docs/dd-h.md#changing-it)).
- **Conformance:** document only tested support; `defer` is an extension (`-fdefer`), never C23.

### The source subset

ddc compiles its own source, and the `ddc_bootstrap_*` tests fail when it cannot ([why](docs/bootstrap.md)):

- No VLAs, `_Generic`, compound literals, designated initialisers or bit-fields.
- Macros are simple object-like and function-like ones: no variadic macros, no `#` or `##`.
- No new structure passed or returned by value beyond small ones such as `Token`, `DiagSpan` and `X64Memory`.
- A library function new to `src/` needs its declaration in `crt/`, as a new intrinsic needs a row in `src/intrin.c`.
- A feature ddc gains is used in `tests/exec`, never in `src/`; keep this section and
  [docs/bootstrap.md](docs/bootstrap.md) in sync.

## Boundaries

- **Always:** add a program to `tests/exec` or `tests/dos` with a backend or optimiser change; register a new code.
- **Ask first:** changing `include/ddc.h`, a published diagnostic code, the C11 floor or the source subset, the
  command-line options.
- **Never:** reformat the programs `.clang-format-ignore` lists, whose lines and columns the tests check; edit them by
  hand.
- **Never:** quote a benchmark ratio from one run or another machine; run `bench/run_bench.ps1` or
  `bench/run_self_bench.ps1` under [the methodology](docs/performance.md#methodology).
- **Never:** let `--direct-coff` fall back to MASM; report a `ddc.coff.*` error.

## Before finishing

1. Build: `.\dd.ps1 build`, with no warnings (MSVC builds at `/W4 /WX`).
2. Test what the change touches, `.\dd.ps1 test-debug -R <name>`; then `.\dd.ps1 test`.
3. Run `.\dd.ps1 asan`, `./dd asan` on Linux or in WSL, and `.\dd.ps1 fmt`. CI does not run the sanitizers.
4. For a change to `src/`, the strict C11 build with GCC and Clang on Linux or in WSL; for the DOS target or the
   library, the DOS run tests with demu, which CI skips (`-DDDC_REQUIRE_DEMU=ON`), and libdos's `.\dd.ps1 test`.
5. Report the commands you ran, what failed, and the platforms and suites you did not check (demu, MSVC, the strict
   build).

## Documents

| Read | When |
| --- | --- |
| [docs/design.md](docs/design.md) | before changing how the stages, the IR or the backends fit together |
| [docs/optimisation.md](docs/optimisation.md) | before changing `opt.c`, `egraph.c` or the backends' code selection |
| [docs/dos.md](docs/dos.md) | before changing the DOS target, its runtime or `include/ddc.h` |
| [docs/diagnostics.md](docs/diagnostics.md) | before adding or changing a diagnostic or a fix |
| [docs/diagnostic-codes.md](docs/diagnostic-codes.md) | to find or register a code or a warning group |
| [docs/c23-conformance.md](docs/c23-conformance.md) | before claiming or adding a language feature |
| [docs/runtime-headers.md](docs/runtime-headers.md) | before touching includes, the CRT or the link step |
| [docs/bootstrap.md](docs/bootstrap.md) | before widening the source subset or the C11 floor |
| [docs/performance.md](docs/performance.md) | before measuring or claiming a speed-up |
| [docs/strategy.md](docs/strategy.md) | before adding a feature that changes what ddc is for |
| [../dd/docs/memory.md](../dd/docs/memory.md) | before changing how the library allocates or returns results |
| [../dd/docs/build.md](../dd/docs/build.md) | for the wrappers, presets and formatting the workspace shares |
