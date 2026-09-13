# C23 conformance and `defer`

## Scope

Two separate claims, deliberately kept distinct:

- **C23** (ISO/IEC 9899:2024) — the target standard.
- **`defer`** — *not* C23. It is [N3199][n3199], a Technical Specification
  targeting C2y. ddc implements it as a documented extension, enabled with
  `-fdefer` and reported as an extension by conformance-checking modes.

Conflating the two would make the conformance claim dishonest. They are tracked
separately below.

[n3199]: https://www.open-std.org/jtc1/sc22/wg14/www/docs/n3199.htm

## Scope of the C23 work

C23 is a large standard and ddc does not implement all of it. Three groups are
worth separating, because they have different costs and different blockers:

- **Syntax and keywords** — cheap. Keywords are gated on the standard that
  introduced them, so `--std=c11` keeps `bool`, `true` and
  `static_assert` as ordinary identifiers, and existing sources that use
  those spellings as names still compile.
- **Typed-AST features** — `typeof`, `auto`, `nullptr` and attributes are
  cheap here because every AST node already carries a fully resolved
  `Type *`.
- **Library features** — `<stdbit.h>` and `<stdckdint.h>` are type-generic
  macros, so they now depend on [runtime-headers.md](./runtime-headers.md)
  rather than on further language work.

Deliberately out of scope:

| Feature | Why |
| --- | --- |
| `_BitInt(N)` for N > 64 | Touches the type system, the IR, the cost model and both backends |
| `_Decimal32/64/128` | Optional in C23, and not shipped by the compilers ddc is measured against |

**Status for every individual feature lives in [todo.md](./todo.md).**

## `thread_local` requires TLS backend support

`thread_local` requires storage and addressing semantics below the front end,
not just a keyword or an object flag.

Windows gives each thread a copy of any data placed in a section named `.tls$*`;
the linker gathers those sections, the CRT's `tlssup.obj` supplies `_tls_index`
and the TLS directory, and an access compiles to a lookup through the thread
environment block followed by a section-relative reference to the variable.

MASM can express both the placement and the access. `OPTION DOTNAME`, also
emitted by ddc's assembly generator, permits a segment named `.tls$`:

```asm
OPTION DOTNAME
.tls$ SEGMENT ALIGN(8)
tls_object DD 0
.tls$ ENDS
```

`ml64` also provides `SECTIONREL` for section-relative references. An `_TLS`
segment is not interchangeable with `.tls$`: it creates ordinary data rather
than a thread-local template.

Both backend paths must agree on the TLS template, relocations, `_tls_index`
lookup and CRT directory integration. Tests must distinguish per-thread
initialization and mutation from shared static storage. Direct-COFF becoming
the default is not a requirement of the ABI.

An unsupported TLS path is diagnosed with `ddc.limit.thread-local`, never
silently implemented as ordinary static storage. The feature's status is
recorded in [todo.md](./todo.md#phase-2--c23-quick-wins).

## Non-returning functions

`[[noreturn]]` and `_Noreturn` describe a function entity, not its type. The
annotation survives later declarations of that function without the annotation.
It cannot be applied to an object, parameter or typedef, and the attribute takes
no arguments.

A direct call to a non-returning function remains an effectful call, carries
`IR_FLAG_NORETURN`, and terminates its IR path. Evaluated arguments and preceding
side effects are preserved. A terminating subexpression does not remove a
reachable alternative of `?:`, `&&` or `||`; an unevaluated expression such as
`sizeof(f())` does not make a call. Process termination through a non-returning
call does not unwind deferred cleanup.

Ordinary function pointers do not acquire the annotation from an initializer
or `typeof` expression: assigning a returning function to the same pointer must
remain valid. Returning from an annotated function violates its contract;
the annotation is not a request for runtime return-value checking.

## `defer` (N3199)

Enabled with `-fdefer`. Without the flag `defer` stays an ordinary identifier,
so existing code that uses it as a name still compiles.

### Why it is cheap here

Two properties of the existing design make this much easier than in a
conventional compiler:

1. **It never reaches the IR.** `defer` desugars during the AST walk in
   `lower.c`, so `opt.c`, `egraph.c`, `x64.c` and the COFF path need **no
   changes**.
2. **Return semantics fall out for free.** N3199 requires the return expression
   to be evaluated *before* deferred statements run. Because SSA is built during
   the walk, `lower_expression` has already captured the value id, so a deferred
   statement that mutates the variable cannot corrupt the result.

### How it works

A lexical prepass records block ancestry, labels, deferred-body boundaries and
defer declarations before checking any jump. Secondary blocks, including
unbraced loop bodies and `if` arms, have their own scope. Function-scope label
names remain unique in the source; every replay of a deferred body receives a
fresh IR-label namespace.

Each defer has an SSA activation flag, cleared on entry to its enclosing
scope and set when execution reaches the declaration. Reaching the same
declaration again is idempotent; cleanup runs once in reverse **lexical** order,
not once per visit. This also handles a backward `goto` to a return or another
exit that appears before the declaration in the source.

- `break` and `continue` replay the scopes exited on the way to their target;
- `goto` replays only scopes below the common ancestor of source and target,
  and initializes the scopes it enters;
- `return` evaluates its result before replaying all active enclosing scopes;
- falling off a block replays that block's active defers;
- nested defers run at the end of their deferred content, recursively.

A deferred statement reads its variables **when it runs**, not when it is
registered, because what is deferred is the statement rather than a closure.

### Restrictions

These are diagnosed, not miscompiled:

| Construct | Code |
| --- | --- |
| `return` inside a defer body | `ddc.sema.defer-jump` |
| `goto` entering or leaving a defer body | `ddc.sema.defer-jump` |
| `break` or `continue` leaving a defer body | `ddc.sema.defer-jump` |
| A switch dispatch entering a defer body | `ddc.sema.defer-jump` |
| `goto` or switch dispatch bypassing a defer in a destination scope | `ddc.sema.defer-bypass` |

Labels and jumps wholly inside the same deferred body are allowed, including
forward and backward jumps and jumps that leave ordinary nested scopes.
`break` and `continue` bound by control statements *inside* that deferred body
are allowed. The label namespace is still function-wide; duplicate definitions
and undefined destinations are diagnosed.

N3199 §6.4, examples 1 and 6, forbids jumping over registration, including a
forward jump within the same enclosing block. Jumping past an *entire* nested
scope is allowed, as is entering a scope before its first defer. Unreachable
jumps are subject to the same constraints. The optional prohibition on nested
defer statements in N3199 §6.5 is not adopted.

Non-local jumps and process termination do not trigger cleanup unwinding.

### Code growth

Every exit path receives a copy of the defer body. This is normal — it is how
Go's open-coded defers and C++ destructors work — and
[tests/exec/defer.c](../tests/exec/defer.c) covers several returns under one
defer. [tests/exec/defer_goto.c](../tests/exec/defer_goto.c) exercises replayed
labels, scope-crossing jumps, repeated registration and nested control flow.

## Measuring conformance

A claim of conformance requires a number, not an adjective.

1. **c-testsuite** — roughly 1,400 small programs, wires directly into the
   existing `tests/exec` harness. This is the cheapest large win.
2. **GCC torture tests** — a stretch goal, valuable for the optimiser as much as
   the front end.
3. **The checklist in [todo.md](./todo.md), published** — kept honest, in the repository, updated with the
   commit that changes behaviour.
4. **`__STDC_VERSION__`** is set to `202311L` only when the checklist justifies it.
   Not before.
5. **`--std=` selection** — `c11`, `c17`, `c23` (default `c23`), implemented.
   Keywords are gated on the standard that introduced them, so C11 sources may
   still use `bool`, `true` and `static_assert` as ordinary identifiers.
   Extensions such as `defer` are gated separately.

A public, honest checklist is itself a differentiator. It is precisely what users
of the incumbent Windows toolchain cannot get.
