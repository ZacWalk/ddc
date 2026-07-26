# Bootstrap discipline

ddc must eventually compile itself. That imposes a constraint on the source of
the compiler that is separate from, and stricter than, the language the compiler
*accepts*.

- **ddc accepts** C23, plus `defer`.
- **ddc is written in** a conservative C11 subset.

These two must not be allowed to drift together.

## The floor is not "C11"

The real constraint is not the C11 standard. It is **the subset ddc itself
implements**, which is smaller than C11 and will remain so for a long time.
Writing conforming C11 is necessary but not sufficient; the source must also
avoid conforming constructs that ddc cannot yet compile.

The existing rules in `AGENTS.md` — no VLAs, no `_Generic`, no compound
literals, simple macros only — are exactly this instinct. They need to be
mechanically enforced rather than remembered.

## The stage-0 pin

> **Rule:** ddc's own source may only use language features supported by the
> *previous released* version of ddc.

This is the discipline that prevents the ratchet. Without it, every C23 feature
added to the compiler becomes immediately tempting to use *in* the compiler,
which raises the bootstrap floor and pushes self-hosting further away with each
improvement.

With the pin, the floor moves in deliberate, discrete steps: a feature must ship
and be released before it may be used internally. Self-hosting stays reachable.

Practical consequences:

- New C23 features are exercised by `tests/exec`, never by the compiler source.
- Raising the floor is an explicit decision recorded in this document, not a
  side effect of a feature landing.
- Once ddc can compile ddc, the pin becomes checkable directly: build the
  compiler with the previous release.

## Enforcement

Discipline that is not automated is not discipline.

### 1. A pedantic conformance build in CI

MSVC will not catch non-conforming C. GCC and Clang in pedantic mode will:

```
gcc   -std=c11 -pedantic-errors -Wall -Wextra -Werror
clang -std=c11 -pedantic-errors -Wall -Wextra -Werror
```

The `DDC_PEDANTIC` CMake option applies these checks to the compiler and its
test targets, retaining the project's unused-parameter exemption. The CI
compiler matrix builds with GCC and Clang and runs the portable CTest suites.
Windows ABI execution tests remain in the MSVC job.

ddc only *targets* Windows, but it can be *compiled* anywhere as a conformance
check. The front and middle end (`util.c`, `diag.c`, `lex.c`, `parse.c`,
`type.c`, `ir.c`, `lower.c`, `egraph.c`, `opt.c`, `coff.c`, `x64_encode.c`,
`x64.c`) are platform-independent. Only `driver.c` and `main.c` touch the host
toolchain, and those can be excluded or stubbed for the check.

This is a cheap CI job with a high catch rate: source conformance does not
depend on which host compiler a contributor uses.

### 2. A subset checker

Once ddc's front end is good enough to parse its own source, add a CI step that
runs ddc over `src/*.c` in `--syntax-only` mode. Any construct ddc cannot parse
is a stage-0 violation. This turns the pin into a build failure rather than a
review comment, and it doubles as continuous dogfooding of the front end.

### 3. A documented subset

`AGENTS.md` holds the human-readable rules. This document holds the rationale.
When the floor is deliberately raised, both change in the same commit, along
with the reason and the ddc version that made it possible.

## Current floor

The operative list of permitted and forbidden constructs lives in
[AGENTS.md](../AGENTS.md#the-source-subset) — that is what gets read while
writing code, so it is the single copy. This document holds the rationale; that
one holds the rules.

## Bootstrap sequence

1. **Now.** ddc is built by MSVC. The pedantic CI build guards conformance.
2. **Front end complete enough.** ddc parses its own source; `--syntax-only`
   check added to CI.
3. **Back end complete enough.** ddc compiles its own source to objects that
   link. Compare stage outputs against the MSVC-built compiler.
4. **Self-hosted.** ddc compiled by ddc reproduces itself bit-for-bit (a fixed
   point check: stage2 and stage3 binaries must be identical). Deterministic
   COFF output, already a project goal, is what makes this check possible.

Step 4's fixed-point test is the strongest correctness signal the project can
have, and it is worth designing toward from here.

## What blocks self-hosting

Ranked by what specifically blocks *compiling ddc with ddc*, rather than by
general conformance value:

1. Multiple translation units — `src/` is 16 files.
2. Aggregates passed and returned by value.
3. A preprocessor able to handle the compiler's own headers.

These are already required for reasons independent of self-hosting, which is
convenient: the bootstrap goal and the usability goal pull in the same
direction. Status for each is in [todo.md](./todo.md).
