# C23 conformance and `defer`

This is ddc's conformance claim. Everything it lists as supported has tests; treat anything it does not list as
unsupported. ddc does not conform to ISO C23 and runs no external conformance suite, so the claim is this list, not a
pass rate.

Two claims are kept apart:

- **C23** (ISO/IEC 9899:2024) is the target standard.
- **`defer`** is [N3199][n3199], a Technical Specification for C2y, not C23, which ddc implements as an extension that
  `-fdefer` enables.

[n3199]: https://www.open-std.org/jtc1/sc22/wg14/www/docs/n3199.htm

## Language standards

`--std=c11`, `c17` or `c23` (the default) selects the standard. Under `c11` and `c17` the C23 keywords (`bool`, `true`,
`static_assert`, `typeof`, `nullptr` and the rest) are ordinary identifiers, so sources that use them as names still
compile; `auto` stays a storage class, `unreachable` is an ordinary name, and neither digit separators nor `u8`
character constants are recognised. C11 spellings such as `_Bool`, `_Static_assert` and `_Alignof` work in every mode.

`__STDC_VERSION__` is `202311L` under `c23`, `201710L` under `c17` and `201112L` under `c11`, although ddc does not
implement all of C23.

## Supported

From C11 and earlier:

- structures, unions, enumerations, typedefs, arrays, pointers, function pointers and nested declarators, with
  anonymous structure and union members and `volatile`-qualified accesses;
- the expression grammar with C's conversion rules, including `float` and `double` arithmetic, which the DOS target
  refuses at run time ([dos.md](./dos.md#floating-point));
- every statement, including `switch` fall-through, GNU `case lo ... hi:` ranges and `goto`;
- nested and designated initialisers, brace elision, compound literals, and `static` objects at file and function
  scope;
- `_Generic`, `_Static_assert`, `_Alignof`, `_Alignas` and `_Noreturn`;
- string literals and character constants with the `u8`, `u`, `U` and `L` prefixes, and `\u`/`\U` universal
  character names;
- several translation units, compiled separately and linked.

From C23:

- `bool`, `true`, `false`, `static_assert` with or without a message, `alignof` and `alignas`;
- binary literals and digit separators;
- `typeof`, `typeof_unqual` and `auto` type inference;
- `nullptr`, `constexpr` and `unreachable()`, within the [limits](#limits) below;
- enumerations with a fixed underlying type;
- empty initialisers `= {}` and labels at the end of a compound statement;
- unnamed parameters in function definitions;
- `u8` character constants;
- `[[noreturn]]` and `[[maybe_unused]]`. `[[deprecated]]` and `[[nodiscard]]` are accepted without effect, an
  attribute with a vendor prefix (`[[vendor::name]]`) is ignored, and an unknown one is a warning in the `attributes`
  group.

Old-style (K&R) function definitions are rejected, as C23 requires.

The preprocessor supports object-like and function-like macros, `#` and `##`, `__VA_ARGS__` and `__VA_OPT__`; `#if`,
`#ifdef`, `#ifndef`, `#elif`, `#else` and `#endif` with `defined`; `#include` with `-I` search paths, `#undef`,
`#error`, `#warning`, `#pragma once` and `#line`; and the predefined `__STDC__`, `__STDC_VERSION__`, `__ddc__`,
`__FILE__` and `__LINE__`, with `_WIN32`, `_WIN64` and `__x86_64__` for Windows or `__DOS__`, `_M_I86` and
`__LIBDOS__` for DOS. A macro may take a keyword's name, as `#define bool int` does, since keywords exist only after
preprocessing. `#pragma once` recognises one file reached by different paths, by its physical identity, and `#line`
changes the presumed file and line without moving physical offsets
([diagnostics.md](./diagnostics.md#presumed-locations-from-line)).

## Limits

| Feature | What ddc does |
| --- | --- |
| `nullptr` | A null pointer constant of type `void *`; there is no distinct `nullptr_t` |
| `constexpr` | An integer object becomes a named constant; on any other type it only makes the object `const` |
| `alignas` | Honoured up to 16 bytes on Windows and 2 on DOS; a stricter request is `ddc.limit.over-alignment` |
| `long double` | Read as `double`, as MSVC does |
| `#pragma` | Only `once` has an effect; other pragmas, including `pack`, are ignored |
| Nesting | 256 levels; deeper is `ddc.limit.nesting-depth`, which is fatal. `#include` nests 32 deep; conditional directives nest 256 deep, even in skipped branches |
| Object size | An array, structure or union holds at most 2147483647 bytes; a larger one is `ddc.limit.object-size` |

C23's translation limits ask for at least 63 levels of parentheses and 127 of blocks. Each of these opens one level
until it closes: parentheses in an expression or declaration, including a call's and a parameter list's; a subscript;
an initialiser's braces; a unary operator, cast, `sizeof` or `alignof`; each `?:` and each assignment in a chain of
them; a block, and a statement controlled by `if`, `switch` or a loop; and a structure, union or enumeration body. In
`#if`, a parenthesis, a unary operator and each `?:` count, and in macro expansion, each call inside another's argument.
An `else if` chain counts each nested else arm, and a chain of labels counts each label. Expression trees are also
limited to 256 edges from root to leaf, including chains of binary, comma and postfix operators. An array's dimensions
do not count in a declarator, but descending into a subaggregate whose initializer omits braces does.

## Not supported

| Feature | Reported as |
| --- | --- |
| Bit-fields | `ddc.limit.bit-fields` |
| A structure or union passed or returned by value | `ddc.limit.aggregate-argument` or `ddc.limit.aggregate-return` |
| `float` and `double` at run time on DOS | `ddc.limit.floating-point` ([dos.md](./dos.md#floating-point)) |
| `thread_local` and `_Thread_local` | `ddc.limit.thread-local`, never ordinary static storage |
| Variable-length arrays | `ddc.sema.expected-constant`: an array bound must be a constant expression |
| `#embed` | `ddc.pp.unknown-directive` |
| The standard headers, including `<stdbit.h>` and `<stdckdint.h>` | `ddc.pp.include-not-found` |
| `_BitInt`, `_Complex`, `_Atomic` and the decimal floating types | An error; none is a keyword |

The aggregate limits apply at each call and at each definition that takes or returns one.
[runtime-headers.md](./runtime-headers.md) says which headers a program can include.

## Non-returning functions

`[[noreturn]]` and `_Noreturn` describe a function, not its type. The property survives later declarations that omit
it, and an ordinary function pointer does not acquire it from an initialiser or `typeof`, so assigning a returning
function to the same pointer stays valid. It applies only to functions and takes no arguments
(`ddc.sema.invalid-noreturn`).

A direct call to a non-returning function stays an effectful call, carries `IR_FLAG_NORETURN` and ends its IR path.
Evaluated arguments and earlier side effects are kept; a reachable alternative of `?:`, `&&` or `||` is not removed;
an unevaluated operand such as `sizeof(f())` makes no call. Termination through such a call does not run deferred
cleanup. Returning from an annotated function breaks its contract, which ddc does not check at run time.

## `defer` (N3199)

`-fdefer` enables it and `-fno-defer`, the default, disables it again; the later of the two wins. Disabled, `defer` is
an ordinary identifier.

`defer` never reaches the IR: it desugars while `lower.c` walks the AST, so the optimiser and both backends know
nothing of it. N3199 requires a return expression to be evaluated before the deferred statements run; SSA is built
during the walk, so the value is already captured, and a deferred statement that changes the variable cannot change
the result.

### How it works

A lexical prepass, `parse_control_flow`, records block ancestry, labels, deferred bodies and defer declarations before
any jump is checked. Secondary blocks, including unbraced loop bodies and `if` arms, are scopes of their own. Every
replay of a deferred body gets a fresh set of IR labels.

Each defer has an SSA activation flag, cleared on entry to its enclosing scope and set when execution reaches the
declaration. Reaching it again changes nothing: cleanup runs once, in reverse lexical order, however often the
declaration is reached. This also covers a backward `goto` to a return or other exit that comes before the
declaration in the source.

- `break` and `continue` replay the scopes exited on the way to their target;
- `goto` replays only the scopes below the common ancestor of source and target, and initialises the scopes it enters;
- `return` evaluates its result, then replays every active enclosing scope;
- falling off a block replays that block's active defers;
- nested defers run at the end of their deferred content, recursively.

A deferred statement reads its variables when it runs, not when it is registered: what is deferred is the statement,
not a closure. Every exit path receives its own copy of the deferred body.

### Restrictions

These are diagnosed, not miscompiled:

| Construct | Code |
| --- | --- |
| `return` inside a defer body | `ddc.sema.defer-jump` |
| `goto` entering or leaving a defer body | `ddc.sema.defer-jump` |
| `break` or `continue` leaving a defer body | `ddc.sema.defer-jump` |
| A switch dispatch entering a defer body | `ddc.sema.defer-jump` |
| `goto` or switch dispatch bypassing a defer in a destination scope | `ddc.sema.defer-bypass` |

Labels and jumps wholly inside one deferred body are allowed, including forward and backward jumps and jumps out of
ordinary nested scopes, as are `break` and `continue` bound by control statements inside that body. Duplicate labels
and undefined destinations are diagnosed (`ddc.sema.duplicate-label`, `ddc.sema.undefined-label`).

A jump may not pass over a registration on its way to the destination, even a forward jump within one block. Jumping
past an entire nested scope is allowed, as is entering a scope before its first defer. The check is lexical, so an
unreachable jump obeys it too. Nested defer statements are allowed. Non-local jumps and process termination do not run
cleanup.

## Where this lives

| What | Where |
| --- | --- |
| Keywords and the standard each needs | `src/lex.c`: `keyword_table`, `lex_keyword_lookup`, `lex_standard_from_name` |
| Predefined macros, `#pragma` | `src/pp.c`: `pp_run_config`, `define_target`, `handle_pragma` |
| Attributes and `noreturn` | `src/parse.c`: `parse_attribute_specifiers`, `check_noreturn_declaration` |
| `alignas` and `constexpr` | `src/parse.c`: `parse_alignment_specifier`, `parse_constexpr_declaration` |
| The nesting limit | `src/lex.h`: `DDC_MAX_NESTING`; `src/parse.c`: `nest_enter`, `note_expression_child`; `src/pp.c`: `cond_enter`, `expand_sequence`, `check_conditional_depth` |
| The aggregate and floating-point limits | `src/lower.c`: `lower_call`, `refuse_floating` |
| The `defer` checks | `src/parse.c`: `parse_control_flow`, `check_function_control_flow`, `check_defer_bypass` |
| The `defer` lowering | `src/lower.c`: `defer_register`, `defer_run_down_to`, `lower_goto`, `case_dispatch_block` |
| The tests | `tests/unit/unit_tests.c`, `tests/unit/conformance_tests.c` and the programs in `tests/exec/` |
| The `defer` and `noreturn` programs | `tests/exec/defer.c`, `tests/exec/defer_goto.c`, `tests/exec/noreturn_paths.c` |
