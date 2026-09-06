# C23 conformance and `defer`

This is ddc's conformance claim. Everything it lists as supported has tests;
treat anything it does not list as unsupported. ddc does not conform to ISO C23
and runs no external conformance suite, so the claim is this list, not a pass
rate.

Two claims are kept apart, because conflating them would make the C23 one
dishonest:

- **C23** (ISO/IEC 9899:2024) is the target standard.
- **`defer`** is [N3199][n3199], a Technical Specification targeting C2y, *not*
  C23, implemented as an extension enabled by `-fdefer`.

[n3199]: https://www.open-std.org/jtc1/sc22/wg14/www/docs/n3199.htm

## Language standards

`--std=c11`, `c17` or `c23` (the default) selects the standard. Under `c11` and
`c17` the C23 keywords (`bool`, `true`, `static_assert`, `typeof`, `nullptr`
and the rest) are ordinary identifiers, so sources that use them as names still
compile; `auto` stays a storage class, `unreachable` is an ordinary name and
digit separators are not recognised. C11 spellings such as `_Bool`,
`_Static_assert` and `_Alignof` work in every mode.

`__STDC_VERSION__` is `202311L` under `c23`, `201710L` under `c17` and
`201112L` under `c11`, although ddc does not implement all of C23.

## Supported

From C11 and earlier:

- structures, unions, enumerations, typedefs, arrays, pointers, function
  pointers and nested declarators, with anonymous structure and union members
  and `volatile`-qualified accesses;
- the expression grammar with C's conversion rules, including `float` and
  `double` arithmetic, which the DOS target refuses at run time
  ([dos.md](./dos.md#floating-point));
- every statement, including `switch` fall-through, GNU `case lo ... hi:`
  ranges and `goto`;
- nested and designated initialisers, brace elision, compound literals, and
  `static` objects at file and function scope;
- `_Generic`, `_Static_assert`, `_Alignof`, `_Alignas` and `_Noreturn`;
- string literals and character constants with the `u8`, `u`, `U` and `L`
  prefixes, and `\u`/`\U` universal character names;
- several translation units, compiled separately and linked.

From C23:

- `bool`, `true`, `false`, `static_assert` with or without a message, `alignof`
  and `alignas`;
- binary literals and digit separators;
- `typeof`, `typeof_unqual` and `auto` type inference;
- `nullptr`, `constexpr` and `unreachable()`, within the [limits](#limits)
  below;
- enumerations with a fixed underlying type;
- empty initialisers `= {}` and labels at the end of a compound statement;
- unnamed parameters in function definitions;
- `u8` character constants;
- `[[noreturn]]` and `[[maybe_unused]]`. `[[deprecated]]` and `[[nodiscard]]`
  are accepted without effect, a vendor-prefixed attribute is ignored, and an
  unknown one is a warning in the `attributes` group.

Old-style (K&R) function definitions are rejected, as C23 requires.

The preprocessor supports object-like and function-like macros, `#` and `##`,
`__VA_ARGS__` and `__VA_OPT__`; `#if`, `#ifdef`, `#ifndef`, `#elif`, `#else`
and `#endif` with `defined`; `#include` with `-I` search paths, `#undef`,
`#error`, `#warning`, `#pragma once` and `#line`; and the predefined
`__STDC__`, `__STDC_HOSTED__`, `__STDC_VERSION__`, `__ddc__`, `__FILE__` and
`__LINE__`, with `_WIN32`, `_WIN64` and `__x86_64__` for Windows or `__DOS__`,
`_M_I86` and `__LIBDOS__` for DOS. A macro may take a keyword's name, as `#define bool int` does, since
keywords exist only after preprocessing. `#pragma once` recognises one file
reached by different paths, and `#line` changes the presumed file and line
without moving physical offsets
([diagnostics.md](./diagnostics.md#presumed-locations-from-line)).

## Limits

| Feature | What ddc does |
| --- | --- |
| `nullptr` | A null pointer constant of type `void *`; there is no distinct `nullptr_t` |
| `constexpr` | An integer object becomes a named constant; on any other type it only makes the object `const` |
| `alignas` | Honoured up to 16 bytes, the alignment both Windows backends guarantee, and up to 2 for DOS; stricter is `ddc.limit.over-alignment` |
| `long double` | Read as `double`, which has the same representation under MSVC |
| `#pragma` | Only `once` has an effect; other pragmas, including `pack`, are ignored |

## Not supported

| Feature | Reported as |
| --- | --- |
| Bit-fields | `ddc.limit.bit-fields` |
| Passing or returning a structure or union by value | `ddc.limit.aggregate-argument` or `ddc.limit.aggregate-return`, at the call and at the definition of a function that takes or returns one |
| `float` and `double` arithmetic at run time on DOS | `ddc.limit.floating-point`; a floating constant converted to an integer still folds ([dos.md](./dos.md#floating-point)) |
| `thread_local` and `_Thread_local` | `ddc.limit.thread-local`, never ordinary static storage |
| Variable-length arrays | `ddc.sema.expected-constant`: an array bound must be a constant expression |
| `#embed` | `ddc.pp.unknown-directive` |
| The standard headers, including `<stdbit.h>` and `<stdckdint.h>` | `ddc.pp.include-not-found`; see [runtime-headers.md](./runtime-headers.md) |
| `_BitInt`, `_Complex`, `_Atomic` and the decimal floating types | an error; none is a keyword |

`_BitInt` wider than 64 bits and the decimal floating types
(`_Decimal32/64/128`) are out of scope: the first would touch the type system,
the IR, the cost model and both backends; the second is optional in C23 and
absent from the compilers ddc is measured against.

## Non-returning functions

`[[noreturn]]` and `_Noreturn` describe a function, not its type. The property
survives later declarations that omit it, and an ordinary function pointer does
not acquire it from an initialiser or `typeof`, so assigning a returning
function to the same pointer stays valid. It applies only to functions and
takes no arguments (`ddc.sema.invalid-noreturn`).

A direct call to a non-returning function stays an effectful call, carries
`IR_FLAG_NORETURN` and ends its IR path. Evaluated arguments and earlier side
effects are kept; a reachable alternative of `?:`, `&&` or `||` is not removed;
an unevaluated operand such as `sizeof(f())` makes no call. Termination through
such a call does not run deferred cleanup. Returning from an annotated function
breaks its contract, which ddc does not check at run time.

## `defer` (N3199)

`-fdefer` enables it and `-fno-defer`, the default, disables it again; the later
of the two wins. Disabled, `defer` is an ordinary identifier.

`defer` never reaches the IR: it desugars while `lower.c` walks the AST, so the
optimiser and both backends know nothing of it. N3199 requires a return
expression to be evaluated *before* the deferred statements run; SSA is built
during the walk, so the value is already captured, and a deferred statement
that changes the variable cannot change the result.

### How it works

A lexical prepass records block ancestry, labels, deferred-body boundaries and
defer declarations before any jump is checked. Secondary blocks, including
unbraced loop bodies and `if` arms, are scopes of their own. Label names are
unique across the function; every replay of a deferred body gets a fresh set of
IR labels.

Each defer has an SSA activation flag, cleared on entry to its enclosing scope
and set when execution reaches the declaration. Reaching it again is
idempotent: cleanup runs once, in reverse lexical order, however often the
declaration was reached. This also covers a backward `goto` to a return or
other exit that comes before the declaration in the source.

- `break` and `continue` replay the scopes exited on the way to their target;
- `goto` replays only the scopes below the common ancestor of source and
  target, and initialises the scopes it enters;
- `return` evaluates its result, then replays every active enclosing scope;
- falling off a block replays that block's active defers;
- nested defers run at the end of their deferred content, recursively.

A deferred statement reads its variables when it runs, not when it is
registered: what is deferred is the statement, not a closure.

### Restrictions

These are diagnosed, not miscompiled:

| Construct | Code |
| --- | --- |
| `return` inside a defer body | `ddc.sema.defer-jump` |
| `goto` entering or leaving a defer body | `ddc.sema.defer-jump` |
| `break` or `continue` leaving a defer body | `ddc.sema.defer-jump` |
| A switch dispatch entering a defer body | `ddc.sema.defer-jump` |
| `goto` or switch dispatch bypassing a defer in a destination scope | `ddc.sema.defer-bypass` |

Labels and jumps wholly inside one deferred body are allowed, including forward
and backward jumps and jumps out of ordinary nested scopes, as are `break` and
`continue` bound by control statements inside that body. Duplicate labels and
undefined destinations are diagnosed.

N3199 §6.4, examples 1 and 6, forbids jumping over a registration, including a
forward jump within the same enclosing block. Jumping past an *entire* nested
scope is allowed, as is entering a scope before its first defer. Unreachable
jumps obey the same constraints. The optional prohibition on nested defer
statements in N3199 §6.5 is not adopted. Non-local jumps and process
termination do not run cleanup.

Every exit path receives its own copy of the deferred body, as with Go's
open-coded defers and C++ destructors.
[tests/exec/defer.c](../tests/exec/defer.c) covers several returns under one
defer, and [tests/exec/defer_goto.c](../tests/exec/defer_goto.c) replayed
labels, scope-crossing jumps, repeated registration and nested control flow.
