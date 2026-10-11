# Diagnostic codes

Every diagnostic ddc emits carries a stable code. **Codes are permanent once published**; message wording may change
freely, so an automated consumer keys on the code and never on the text. The model, the output formats and the rules a
diagnostic satisfies are in [diagnostics.md](diagnostics.md); this file is the registry.

The `ddc_diagnostic_registry` test compares the code literals in the compiler's sources and headers with the rows
below. Every emitted code needs a row of its own - a mention in prose is not a registration - and no code has two. A
code stays in the registry, reserved, when the restriction it reported is lifted.

## Namespaces

| Prefix | Meaning |
| --- | --- |
| `ddc.input.*` | Compilation arguments, source loading and working memory |
| `ddc.lex.*` | Lexical: malformed tokens, literals, escapes |
| `ddc.pp.*` | Preprocessor |
| `ddc.parse.*` | Syntax: unexpected or missing tokens |
| `ddc.type.*` | Type rules: operands, conversions, member access |
| `ddc.sema.*` | Declarations, scope, control-flow context |
| `ddc.limit.*` | Valid C that ddc does not implement |
| `ddc.backend.*` | Code generation limits |
| `ddc.coff.*` | Direct COFF backend limits |
| `ddc.dos.*` | Linking a DOS program |
| `ddc.internal.*` | Compiler defects - report these as bugs |
| `ddc.ub.*` | Provable undefined behaviour in a constant operation: a shift or division C leaves undefined ([below](#undefined-behaviour)) |

`ddc.limit.*` and `ddc.internal.*` are worth telling apart in a consumer: a `ddc.limit.*` code means the program is
fine and the compiler is not, and a `ddc.internal.*` code means ddc has a bug and the input should be reported.

## Warning groups

Groups are controlled with `-W<group>`, `-Wno-<group>`, `-Werror=<group>` and `-Wno-error=<group>`. `-Werror`
promotes every warning and `-Wno-error` undoes it; `-w` suppresses every warning except those of groups promoted to
errors. A group name ddc does not define is accepted and changes nothing; an option with no name, such as `-Werror=`,
is refused.

| Group | Codes | Default |
| --- | --- | --- |
| `preprocessor` | `ddc.pp.warning-directive` | warning |
| `empty-record` | `ddc.sema.empty-record` | warning |
| `attributes` | `ddc.sema.unknown-attribute` | warning |
| `implicit-function-declaration` | `ddc.sema.implicit-function-declaration` | warning |
| `return-type` | `ddc.sema.missing-return-value` | warning |
| `multichar` | `ddc.lex.multichar-truncated` | warning |
| `unused` | `ddc.sema.unused-variable` | off; `-Wall` |
| `unused-parameter` | `ddc.sema.unused-parameter` | off; `-Wextra` |
| `shadow` | `ddc.sema.shadowed-declaration` | off; `-Wshadow` |

A group that is off by default reports something legal and often deliberate, so it waits to be asked for. `-Wall` and
`-Wextra` name the sets above, `-Wno-all` and `-Wno-extra` withdraw them, and they are independent of each other:
`-Wall` does not imply `-Wextra`. `-W<group>` enables one group without fixing its severity, so `-Werror` still
promotes it; `-Wno-error=<group>` is what pins a group to a warning.

## Registry

### Lexical

| Code | Meaning |
| --- | --- |
| `ddc.lex.unterminated-comment` | Block comment reached end of file |
| `ddc.lex.unterminated-string` | String literal reached end of line or file |
| `ddc.lex.unterminated-char` | Character literal reached end of line or file |
| `ddc.lex.empty-char` | `''` has no value |
| `ddc.lex.invalid-digit` | Digit is not valid in the literal's base |
| `ddc.lex.invalid-number` | Malformed numeric literal, or a value outside its representable range: a decimal constant with no `u` suffix that exceeds `long long` is one |
| `ddc.lex.invalid-hex-escape` | `\x` with no hexadecimal digits |
| `ddc.lex.invalid-universal-character` | `\u` or `\U` too short, or naming a surrogate or a value past Unicode |
| `ddc.lex.invalid-utf8` | A prefixed literal contains bytes that are not valid UTF-8 |
| `ddc.lex.multi-unit-char` | A prefixed character constant needs more than one code unit |
| `ddc.lex.multichar-truncated` | A character constant holds more characters than the integer it has keeps; only the last fit (group `multichar`) |
| `ddc.lex.u8-char-requires-c23` | `u8'c'` before `--std=c23`; the string form is C11 |
| `ddc.lex.unknown-escape` | Unrecognised `\` escape |
| `ddc.lex.unexpected-character` | Character cannot begin any token |

### Compilation inputs and resources

| Code | Meaning |
| --- | --- |
| `ddc.input.no-units` | Compilation requested with no translation units |
| `ddc.input.not-found` | The source loader could not find a translation unit |
| `ddc.input.out-of-memory` | The compiler ran out of working memory |
| `ddc.input.read` | The source loader reported a read failure other than a missing file |
| `ddc.input.warning-option` | The compiler is given an ill-formed warning option |

### Preprocessor

| Code | Meaning |
| --- | --- |
| `ddc.pp.include-not-found` | `#include` file could not be opened on any search path |
| `ddc.pp.include-depth` | `#include` nesting limit reached, usually a cycle |
| `ddc.pp.malformed-include` | `#include` is not followed by `"file"` or `<file>` |
| `ddc.pp.malformed-define` | `#define` has no macro name, or a bad parameter list |
| `ddc.pp.malformed-line` | `#line` needs a decimal from 1 to 2147483647, then optionally an ordinary string |
| `ddc.pp.malformed-pragma-once` | Extra tokens follow `#pragma once`; remove them |
| `ddc.pp.malformed-pragma-pack` | `#pragma pack` takes `()`, `(n)`, `(push)`, `(push, n)` or `(pop)`, with n 1, 2, 4, 8 or 16 |
| `ddc.pp.malformed-pragma-comment` | `#pragma comment` takes `(lib, "name")` |
| `ddc.pp.file-identity` | The physical identity of a `#pragma once` file cannot be read |
| `ddc.pp.malformed-condition` | `#if` expression is not a valid constant expression, or has tokens after it |
| `ddc.pp.unbalanced-conditional` | `#else`, `#elif` or `#endif` without `#if`, or an unterminated `#if` |
| `ddc.pp.conditional-depth` | Conditional directives nested more than 256 levels deep; fatal |
| `ddc.pp.unknown-directive` | Unrecognised `#` directive |
| `ddc.pp.unterminated-arguments` | Argument list of a function-like macro is not closed |
| `ddc.pp.macro-arguments` | A function-like macro is invoked with the wrong number of arguments |
| `ddc.pp.error-directive` | `#error` |
| `ddc.pp.warning-directive` | `#warning` (group `preprocessor`) |

### Syntax

| Code | Meaning |
| --- | --- |
| `ddc.parse.expected-token` | A specific token is required here |
| `ddc.parse.expected-type-specifier` | Declaration has no type |
| `ddc.parse.unknown-type-name` | A declaration starts with an undeclared name, as `itn x`; it is read as `int` |
| `ddc.parse.invalid-type-specifiers` | Specifiers that name no type together, as `int char` or `struct s int` |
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
| `ddc.type.invalid-conversion` | No conversion exists between the two types |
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
| `ddc.sema.negative-array-size` | An array is declared with a negative size |
| `ddc.sema.excess-initialisers` | More initialisers than the array, struct or union holds |
| `ddc.sema.non-constant-initialiser` | Static initialiser is not a constant |
| `ddc.sema.expected-constant` | A constant expression is required |
| `ddc.sema.unexpected-storage-class` | Storage class not permitted here |
| `ddc.sema.empty-record` | `struct` or `union` has no members |
| `ddc.sema.incomplete-member` | Member type incomplete (an undefined tag, its own record), `void` or a function |
| `ddc.sema.incomplete-type` | The size of an incomplete type is needed |
| `ddc.sema.case-outside-switch` | `case` outside a `switch` |
| `ddc.sema.default-outside-switch` | `default` outside a `switch` |
| `ddc.sema.duplicate-case` | Two `case` labels of one `switch` are equal once converted to its controlling type |
| `ddc.sema.duplicate-default` | A `switch` has more than one `default` label; keep one |
| `ddc.sema.break-outside-loop` | `break` outside a loop or `switch` |
| `ddc.sema.continue-outside-loop` | `continue` outside a loop |
| `ddc.sema.missing-return-value` | `return;` in a function returning a value |
| `ddc.sema.static-assert-failed` | `static_assert` condition evaluated to zero |
| `ddc.sema.defer-jump` | A jump would enter or leave a `defer` body |
| `ddc.sema.defer-bypass` | A jump bypasses a `defer` registration; move the registration before the jump |
| `ddc.sema.duplicate-label` | A function defines the same label more than once; rename one label and its jumps |
| `ddc.sema.undefined-label` | A `goto` names a label not defined in the function |
| `ddc.sema.auto-needs-initialiser` | C23 `auto` declared without an initialiser |
| `ddc.sema.auto-declarator` | `auto` combined with a pointer or array declarator |
| `ddc.sema.unknown-attribute` | Unrecognised `[[attribute]]`, ignored |
| `ddc.sema.invalid-noreturn` | `noreturn` on anything but a function declaration, or with arguments |
| `ddc.sema.designator-kind` | Designator does not match the aggregate being initialised |
| `ddc.sema.designator-range` | Array designator is negative or past the end |
| `ddc.sema.generic-no-match` | No `_Generic` association matches, and there is no `default` |
| `ddc.sema.generic-duplicate-type` | Two `_Generic` associations name the same type |
| `ddc.sema.generic-duplicate-default` | More than one `_Generic` `default` |
| `ddc.sema.constexpr-needs-initialiser` | `constexpr` declared without an initialiser |
| `ddc.sema.enum-underlying-type` | Enumeration underlying type is not an integer type |
| `ddc.sema.enum-value-range` | An enumerator does not fit the enumeration's type (below) |
| `ddc.sema.invalid-alignment` | `alignas` value is not a positive power of two |
| `ddc.sema.alignment-too-weak` | `alignas` is weaker than the type's own alignment |
| `ddc.sema.unexpected-alignas` | `alignas` on a function, parameter or typedef |
| `ddc.sema.mismatched-string-prefix` | Concatenating string literals with different encoding prefixes |
| `ddc.sema.unused-variable` | A local never named after its declaration (group `unused`) |
| `ddc.sema.unused-parameter` | A parameter never named (group `unused-parameter`) |
| `ddc.sema.shadowed-declaration` | Declaration hides one from an enclosing scope (group `shadow`) |
| `ddc.sema.intrinsic-immediate` | A vector intrinsic's immediate operand is not a constant from 0 to 255 |
| `ddc.sema.invalid-args-builtin` | `__args`, which `va_start` uses, is given something other than a parameter of the function it is in |

An enumerator must fit the enumeration's fixed underlying type, or without one an `int`, signed or unsigned: 32 bits
for Windows and 16 for DOS. `[[maybe_unused]]` on a declaration silences either unused report; so does writing
`(void)name;`, which names it.

### Undefined behaviour

A shift or division that C leaves undefined is reported when both its operands are constant and control reaches it, or
it is evaluated in a constant expression or an `#if`. Each code has one meaning on every target, and the width is that
of the operands' type: `1 << 15` is `ddc.ub.shift-overflow` on DOS, where `int` has 16 bits. The rules are in
[c23-conformance.md](c23-conformance.md#constant-operations).

| Code | Meaning |
| --- | --- |
| `ddc.ub.shift-width` | Shift count is negative or not less than the width of the promoted left operand |
| `ddc.ub.shift-overflow` | Left shift of a negative value, or whose result the type cannot hold |
| `ddc.ub.division-by-zero` | Division or remainder by zero |
| `ddc.ub.division-overflow` | The most negative value divided, or taken modulo, by -1, which the type cannot represent |

### Language and target limits

Valid C that ddc does not accept; [c23-conformance.md](c23-conformance.md#not-supported) lists it by feature.

| Code | Meaning |
| --- | --- |
| `ddc.limit.bit-fields` | Bit-fields |
| `ddc.limit.flexible-array-initialiser` | Initialising a structure's flexible array member |
| `ddc.limit.aggregate-argument` | DOS: passing a struct or union by value |
| `ddc.limit.aggregate-return` | DOS: returning a struct or union by value |
| `ddc.limit.over-alignment` | An `alignas` stricter than the target honours: 16 bytes for Windows, 2 for DOS |
| `ddc.limit.thread-local` | `thread_local` / `_Thread_local` storage |
| `ddc.limit.floating-point` | DOS: floating point at run time; a constant expression may still fold through `double` |
| `ddc.limit.defer-label` | Reserved, not emitted: labels inside a `defer` body are supported |
| `ddc.limit.defer-goto` | Reserved, not emitted: `goto` with a pending `defer` is supported |
| `ddc.limit.nesting-depth` | Source nested more than 256 levels deep ([what counts](c23-conformance.md#limits)); fatal |
| `ddc.limit.object-size` | An array, struct or union larger than 2147483647 bytes, or an initialiser placed past that |

### Backend

| Code | Meaning |
| --- | --- |
| `ddc.backend.stack-frame-too-large` | Frame exceeds signed 32-bit offsets, or for DOS 32000 bytes |

### Direct COFF

Raised only with `--direct-coff`, which never falls back to MASM, so these are hard failures.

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
| `ddc.coff.missing-branch-target` | A branch names a block the direct path never emitted |
| `ddc.coff.encoding-failed` | Instruction encoder rejected an instruction |
| `ddc.coff.object-write-failed` | Object file could not be serialised |

### DOS linking

Raised with `--target=dos`, where ddc links the program itself ([dos.md](dos.md#linking)).

| Code | Meaning |
| --- | --- |
| `ddc.dos.undefined-symbol` | A name the program reaches is defined by no translation unit and not by the runtime |
| `ddc.dos.duplicate-symbol` | Two translation units define the same external name |
| `ddc.dos.image-too-large` | A segment exceeds 64 KiB: a `.COM`'s one, or an `.EXE`'s code or data and stack |
| `ddc.dos.invalid-relocation` | An address is stored in initialised data narrower than a 16-bit word |

### Internal

A `ddc.internal.*` diagnostic is a compiler defect, not a problem with the input; report the program that produced it.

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
| `ddc.unclassified` | Fallback for a diagnostic given no code; should not appear |

## Where this lives

| Part | File | Symbols |
| --- | --- | --- |
| Warning groups and options | `src/diag.c` | `group_registry`, `group_is_on`, `diag_apply_warning_option` |
| The meta codes | `src/diag.c`, `src/diag.h` | `record`, `DIAG_CODE_UNCLASSIFIED` |
| The registry check | `tests/check_diagnostic_registry.cmake`, `CMakeLists.txt` | `ddc_diagnostic_registry` |
| The check's own tests | `tests/diagnostic_registry_tests.cmake` | `ddc_diagnostic_registry_tests` |
| Constant operations | `src/constant.c`, `src/parse.c`, `src/lower.c`, `src/pp.c` | `const_report`, `eval_const`, `check_constant_operation`, `cond_fault` |
