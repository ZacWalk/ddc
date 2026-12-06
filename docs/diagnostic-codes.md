# Diagnostic codes

Every diagnostic ddc emits carries a stable code. **Codes are permanent once
published**; message wording may change freely, so an automated consumer should
key on the code and never on the text.

The model, output formats and the rules a diagnostic must satisfy are in
[diagnostics.md](./diagnostics.md). This file is the registry.

The `ddc_diagnostic_registry` CTest check compares diagnostic code literals in
the compiler sources and headers with the entries below. Every emitted code
needs its own table row; a mention in prose is not a registration. Reserved
codes remain in the registry when a restriction is lifted.

## Namespaces

| Prefix | Meaning |
| --- | --- |
| `ddc.lex.*` | Lexical: malformed tokens, literals, escapes |
| `ddc.pp.*` | Preprocessor |
| `ddc.parse.*` | Syntax: unexpected or missing tokens |
| `ddc.type.*` | Type rules: operands, conversions, member access |
| `ddc.sema.*` | Declarations, scope, control-flow context |
| `ddc.limit.*` | Valid C that ddc does not implement |
| `ddc.backend.*` | Code generation limits |
| `ddc.coff.*` | Direct COFF backend limits |
| `ddc.dos.*` | Linking a DOS program |
| `ddc.internal.*` | Compiler defects — report these as bugs |
| `ddc.ub.*` | Provable undefined behaviour (reserved; no code in it is emitted) |

`ddc.limit.*` and `ddc.internal.*` are worth distinguishing in a consumer.
A `ddc.limit.*` code means the program is fine and the compiler is not; a
`ddc.internal.*` code means ddc has a bug and the input should be reported.

## Warning groups

Groups are controlled with `-W<group>`, `-Wno-<group>`, `-Werror=<group>` and
`-Wno-error=<group>`. `-Werror` promotes every warning; `-w` suppresses all
warnings except groups explicitly promoted to errors.

| Group | Codes | Default |
| --- | --- | --- |
| `preprocessor` | `ddc.pp.warning-directive` | warning |
| `empty-record` | `ddc.sema.empty-record` | warning |
| `attributes` | `ddc.sema.unknown-attribute` | warning |
| `implicit-function-declaration` | `ddc.sema.implicit-function-declaration` | warning |
| `return-type` | `ddc.sema.missing-return-value` | warning |
| `unused` | `ddc.sema.unused-variable` | off; `-Wall` |
| `unused-parameter` | `ddc.sema.unused-parameter` | off; `-Wextra` |
| `shadow` | `ddc.sema.shadowed-declaration` | off; `-Wshadow` |

A group that is off by default reports something legal and often deliberate, so
it waits to be asked for. `-Wall` and `-Wextra` name the sets above and are
independent of each other: `-Wall` does not imply `-Wextra`. `-W<group>` enables
one group without fixing its severity, so `-Werror` still promotes it;
`-Wno-error=<group>` is what pins a group to a warning.

## Registry

### Lexical

| Code | Meaning |
| --- | --- |
| `ddc.lex.unterminated-comment` | Block comment reached end of file |
| `ddc.lex.unterminated-string` | String literal reached end of line or file |
| `ddc.lex.unterminated-char` | Character literal reached end of line or file |
| `ddc.lex.empty-char` | `''` has no value |
| `ddc.lex.invalid-digit` | Digit is not valid in the literal's base |
| `ddc.lex.invalid-number` | Malformed numeric literal or a value outside its representable range; correct the prefix, exponent, suffix or value |
| `ddc.lex.invalid-hex-escape` | `\x` with no hexadecimal digits |
| `ddc.lex.invalid-universal-character` | `\u`/`\U` with too few digits, or naming a surrogate or a value outside Unicode |
| `ddc.lex.invalid-utf8` | A prefixed literal contains bytes that are not valid UTF-8 |
| `ddc.lex.multi-unit-char` | A prefixed character constant needs more than one code unit |
| `ddc.lex.u8-char-requires-c23` | `u8'c'` before `--std=c23`; the string form is C11 |
| `ddc.lex.unknown-escape` | Unrecognised `\` escape |
| `ddc.lex.unexpected-character` | Character cannot begin any token |

### Preprocessor

| Code | Meaning |
| --- | --- |
| `ddc.pp.include-not-found` | `#include` file could not be opened on any search path |
| `ddc.pp.include-depth` | `#include` nesting limit reached, usually a cycle |
| `ddc.pp.malformed-include` | `#include` is not followed by `"file"` or `<file>` |
| `ddc.pp.malformed-define` | `#define` has no macro name, or a bad parameter list |
| `ddc.pp.malformed-line` | `#line` needs a decimal number from 1 through 2147483647 and an optional ordinary string filename; correct the expanded operands |
| `ddc.pp.malformed-pragma-once` | Extra tokens follow `#pragma once`; remove them |
| `ddc.pp.file-identity` | The physical identity of a `#pragma once` source cannot be read; check that its file exists and is accessible |
| `ddc.pp.malformed-condition` | `#if` expression is not a valid constant expression |
| `ddc.pp.unbalanced-conditional` | `#else`, `#elif` or `#endif` without `#if`, or an unterminated `#if` |
| `ddc.pp.conditional-depth` | Conditional directives nested too deeply |
| `ddc.pp.unknown-directive` | Unrecognised `#` directive |
| `ddc.pp.unterminated-arguments` | Argument list of a function-like macro is not closed |
| `ddc.pp.error-directive` | `#error` |
| `ddc.pp.warning-directive` | `#warning` (group `preprocessor`) |

### Syntax

| Code | Meaning |
| --- | --- |
| `ddc.parse.expected-token` | A specific token was required here |
| `ddc.parse.expected-type-specifier` | Declaration has no type |
| `ddc.parse.unknown-type-name` | A declaration starts with a name that is neither a type nor declared, as in `itn x`; correct the spelling or declare the type (the declaration is read with type `int` to go on) |
| `ddc.parse.invalid-type-specifiers` | Type specifiers that name no type together, such as `int char`, `unsigned float` or `long long long`, or a basic type after a struct, union, enum or typedef name |
| `ddc.parse.unexpected-token-in-expression` | Token cannot start or continue an expression |
| `ddc.parse.unexpected-top-level-token` | Token cannot begin an external declaration |
| `ddc.parse.missing-declarator-name` | Declarator declares nothing |

### Types

| Code | Meaning |
| --- | --- |
| `ddc.type.invalid-condition` | Controlling expression is not scalar |
| `ddc.type.not-assignable` | Target is not a modifiable lvalue |
| `ddc.type.invalid-addition` | Operands are not valid for `+` |
| `ddc.type.invalid-subtraction` | Operands are not valid for `-` |
| `ddc.type.invalid-arithmetic` | Operands are not arithmetic types |
| `ddc.type.expected-integer` | Operator requires an integer operand |
| `ddc.type.invalid-shift-operand` | Shift operand is not an integer |
| `ddc.type.invalid-comparison` | Operands cannot be compared |
| `ddc.type.invalid-negation` | Unary `-` needs an arithmetic operand |
| `ddc.type.invalid-bitnot` | `~` needs an integer operand |
| `ddc.type.invalid-switch-condition` | `switch` needs an integer condition |
| `ddc.type.not-callable` | Called object is not a function |
| `ddc.type.argument-count` | Wrong number of call arguments |
| `ddc.type.arrow-on-non-pointer` | `->` applied to a non-pointer |
| `ddc.type.member-on-non-record` | Member access on a non-struct type |
| `ddc.type.unknown-member` | No such member in the struct or union |
| `ddc.type.not-subscriptable` | Subscripted value is not a pointer or array |
| `ddc.type.not-addressable` | Expression has no address |
| `ddc.type.not-dereferenceable` | Cannot dereference a non-pointer |
| `ddc.type.return-value-in-void` | `return expr;` in a `void` function |

### Declarations and control flow

| Code | Meaning |
| --- | --- |
| `ddc.sema.undeclared-identifier` | Name is not in scope |
| `ddc.sema.implicit-function-declaration` | Call to an undeclared function |
| `ddc.sema.redeclaration` | Name already declared in this scope |
| `ddc.sema.redefinition` | Function or object already defined |
| `ddc.sema.conflicting-declaration` | Declaration disagrees with a previous one |
| `ddc.sema.array-unknown-size` | Array size cannot be determined |
| `ddc.sema.excess-initialisers` | More initialisers than the array, struct or union holds |
| `ddc.sema.non-constant-initialiser` | Static initialiser is not a constant |
| `ddc.sema.expected-constant` | A constant expression was required |
| `ddc.sema.unexpected-storage-class` | Storage class not permitted here |
| `ddc.sema.empty-record` | `struct` or `union` has no members |
| `ddc.sema.incomplete-member` | A struct or union member has an incomplete type — a record still being defined (often its own), an undefined tag, `void` or a function; use a pointer |
| `ddc.sema.case-outside-switch` | `case` outside a `switch` |
| `ddc.sema.default-outside-switch` | `default` outside a `switch` |
| `ddc.sema.duplicate-case` | Two `case` labels of one `switch` have the same value once converted to the controlling type; remove or change one |
| `ddc.sema.duplicate-default` | A `switch` has more than one `default` label; keep one |
| `ddc.sema.break-outside-loop` | `break` outside a loop or `switch` |
| `ddc.sema.continue-outside-loop` | `continue` outside a loop |
| `ddc.sema.missing-return-value` | `return;` in a function returning a value |
| `ddc.sema.static-assert-failed` | `static_assert` condition evaluated to zero |
| `ddc.sema.defer-jump` | A jump would enter or leave a `defer` body; keep the jump and its destination within the same deferred body |
| `ddc.sema.defer-bypass` | A jump bypasses a `defer` registration; move the registration before the jump or restructure the scopes |
| `ddc.sema.duplicate-label` | A function defines the same label more than once; rename one label and its jumps |
| `ddc.sema.undefined-label` | A `goto` names a label not defined in the function; provide or correct the destination |
| `ddc.sema.auto-needs-initialiser` | C23 `auto` declared without an initialiser |
| `ddc.sema.auto-declarator` | `auto` combined with a pointer or array declarator |
| `ddc.sema.unknown-attribute` | Unrecognised `[[attribute]]`, ignored |
| `ddc.sema.invalid-noreturn` | Use `noreturn` only on function declarations and without attribute arguments; remove it from objects, parameters or typedefs |
| `ddc.sema.designator-kind` | Designator does not match the aggregate being initialised |
| `ddc.sema.designator-range` | Array designator is negative or past the end |
| `ddc.sema.generic-no-match` | No `_Generic` association matches, and there is no `default` |
| `ddc.sema.generic-duplicate-type` | Two `_Generic` associations name the same type |
| `ddc.sema.generic-duplicate-default` | More than one `_Generic` `default` |
| `ddc.sema.constexpr-needs-initialiser` | `constexpr` declared without an initialiser |
| `ddc.sema.enum-underlying-type` | Enumeration underlying type is not an integer type |
| `ddc.sema.enum-value-range` | Enumerator value does not fit the enumeration's fixed underlying type, or when it has none the width of `int`, signed or unsigned (32 bits for Windows, 16 for DOS); give the enumeration a wide enough fixed type |
| `ddc.sema.invalid-alignment` | `alignas` value is not a positive power of two |
| `ddc.sema.alignment-too-weak` | `alignas` is weaker than the type's own alignment |
| `ddc.sema.unexpected-alignas` | `alignas` on a function, parameter or typedef |
| `ddc.sema.mismatched-string-prefix` | Concatenating string literals with different encoding prefixes |
| `ddc.sema.unused-variable` | Local declared and never read (group `unused`) |
| `ddc.sema.unused-parameter` | Parameter never read (group `unused-parameter`) |
| `ddc.sema.shadowed-declaration` | Declaration hides one from an enclosing scope (group `shadow`) |
| `ddc.sema.invalid-args-builtin` | DOS: `__args` is given something other than a parameter of the function it is in |

`[[maybe_unused]]` on a declaration silences either unused report; so does
writing `(void)name;`, which counts as a read.

### Language and target limits

Valid C that ddc does not accept;
[c23-conformance.md](./c23-conformance.md#not-supported) lists it by feature.

| Code | Meaning |
| --- | --- |
| `ddc.limit.bit-fields` | Bit-fields |
| `ddc.limit.aggregate-argument` | Passing a struct or union by value |
| `ddc.limit.aggregate-return` | Returning a struct or union by value |
| `ddc.limit.over-alignment` | An `alignas` stricter than the target honours: 16 bytes for Windows, 2 for DOS |
| `ddc.limit.thread-local` | `thread_local` / `_Thread_local` storage |
| `ddc.limit.floating-point` | DOS: floating-point arithmetic at run time; a constant expression may still fold through `double` |
| `ddc.limit.defer-label` | Reserved, not emitted: labels inside a `defer` body are supported |
| `ddc.limit.defer-goto` | Reserved, not emitted: `goto` with a pending `defer` is supported |

### Backend

| Code | Meaning |
| --- | --- |
| `ddc.backend.stack-frame-too-large` | Frame exceeds signed 32-bit offsets, or for DOS 32000 bytes |

### Direct COFF

Raised only with `--direct-coff`. This backend never falls back to MASM, so
these are hard failures.

| Code | Meaning |
| --- | --- |
| `ddc.coff.unsupported-signature` | Function signature the direct path cannot emit |
| `ddc.coff.unsupported-instruction` | IR operation the direct path cannot emit |
| `ddc.coff.unsupported-assembly` | Assembly emission requested from the direct path |
| `ddc.coff.unsupported-copy` | Copy form the direct path cannot emit |
| `ddc.coff.unsupported-alignment` | Global alignment the object writer cannot express |
| `ddc.coff.duplicate-symbol` | Symbol defined more than once |
| `ddc.coff.invalid-relocation` | Relocation could not be formed |
| `ddc.coff.invalid-initializer-relocation` | Initialiser relocation could not be formed |
| `ddc.coff.invalid-branch-target` | Branch target is not a known block |
| `ddc.coff.missing-branch-target` | Branch target was never emitted |
| `ddc.coff.encoding-failed` | Instruction encoder rejected an instruction |
| `ddc.coff.object-write-failed` | Object file could not be serialised |

### DOS linking

Raised with `--target=dos`, where ddc links the program itself
([dos.md](./dos.md#linking)).

| Code | Meaning |
| --- | --- |
| `ddc.dos.undefined-symbol` | A function or object the program reaches is defined by no translation unit and not by the runtime |
| `ddc.dos.duplicate-symbol` | Two translation units define the same external name |
| `ddc.dos.image-too-large` | Program exceeds its 64 KiB segment limit (code, data, zeroed storage and stack in `.COM`, or either the code or data+stack segment in small-model `.EXE`) |
| `ddc.dos.invalid-relocation` | An address is stored in initialised data narrower than a 16-bit word |

### Internal

A `ddc.internal.*` diagnostic is a compiler defect, not a problem with the
input. Please report the program that produced it.

| Code | Meaning |
| --- | --- |
| `ddc.internal.cannot-lower` | AST node with no lowering rule |
| `ddc.internal.cannot-emit` | IR operation with no emission rule |
| `ddc.internal.unsupported-binary-operator` | Binary operator with no handler |
| `ddc.internal.unsupported-branch-condition` | Branch condition with no handler |
| `ddc.internal.invalid-select` | `select` operands disagree in type |
| `ddc.internal.negative-memory-size` | Memory operation with a negative size |
| `ddc.internal.address-of-register-local` | Address taken of a register-allocated local |

### Meta

| Code | Meaning |
| --- | --- |
| `ddc.too-many-errors` | Error limit reached; remaining errors suppressed |
| `ddc.unclassified` | Fallback when no code was supplied; should not appear |
