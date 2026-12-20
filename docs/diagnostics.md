# Diagnostics

Diagnostics are ddc's primary product; [strategy.md](strategy.md) explains why. This document holds the model, the
output formats and the rules every diagnostic satisfies; the codes and warning groups are registered in
[diagnostic-codes.md](diagnostic-codes.md).

Every diagnostic comes from the lexer, the preprocessor, the parser or lowering - syntax, type and declaration errors,
implementation limits, and the warning groups in the registry - or is a limit or failure of a backend or of the DOS
linker, or, from the library, a problem with its input (`ddc.input.*`). The optimiser reports nothing: no diagnostic
about the source comes from an analysis of the IR or the e-graph.

## Design principles

### 1. Proofs, not suspicions

A human reading a false positive shrugs and moves on. An automated consumer **edits working code to silence it**, so a
wrong diagnostic costs far more than in a conventional compiler.

> Every diagnostic beyond classic warnings must be a proof. If ddc cannot demonstrate that a fault occurs on some
> reachable path, it stays silent.

A check that is useful but not provable belongs in an opt-in group, off by default and labelled as heuristic.

### 2. Diagnostics must not vary with `-O`

A build that is quiet at `-O0` and noisy at `-O2` destroys trust in both. Every diagnostic about the source comes from
a stage before the optimiser, so `-O` changes none of them; only what a backend or the DOS linker reports - a frame or
an image too large, an undefined name the code still calls - can depend on the code the optimiser leaves. An analysis
that reads the e-graph to report on the source must keep this: it runs on a fixed saturation budget of its own,
whatever `-O` says, and takes its results before extraction, never from the nodes extraction chooses.

### 3. Stable identifiers

Every diagnostic carries a stable code, such as `ddc.type.invalid-shift-operand`. Codes are permanent once published;
message text may be reworded freely, so a consumer keys on the code, never the text.

### 4. Deterministic ordering

Diagnostics are rendered sorted by position, with emission order breaking ties and unlocated diagnostics last. Each
file of a translation unit has its own range in one offset space, assigned as the file is opened, so this orders by
file, then by byte offset. Identical input yields byte-identical output, as COFF emission also does.

## The model

`Diagnostics`, declared in `src/diag.h`, accumulates records and renders them once, at `diag_flush` (or `diag_render`
into a buffer, as the library does). Nothing reaches the stream as it is raised, which is what makes the ordering and
the machine-readable format possible.

```
Diagnostic
  code            stable identifier, e.g. "ddc.parse.expected-token"
  severity        error | warning | note | help
  group           warning group for -W control, e.g. "unused", or none
  span, message   the primary location and text
  labels[]        secondary spans with their own messages
  notes[]         attached explanatory diagnostics
  fixes[]         suggested repairs

DiagSpan
  start, end      byte offsets in the shared offset space; end is exclusive,
                  and a negative start means no location

DiagFix
  description     human-readable summary
  edits[]         { span, replacement }, mechanically applicable
```

A span's file is found from its offset, and macro-expansion backtraces are kept per offset. Past 25 errors, further
errors are dropped behind a single unlocated `ddc.too-many-errors`. A fatal error, such as `ddc.limit.nesting-depth`,
is the last: every diagnostic after it is dropped.

## Output formats

`--diagnostics=text` is the default: a `file(line,column): severity: message` line, then the source line with a caret
at the start of the span and tildes across the rest. Labels and notes follow, indented, and each fix is a `help:` line
followed by one located line per edit. A diagnostic with no location starts `ddc: severity:` instead.

```
broken.c(3,5): error: expected ';' but found 'return'
      return x;
      ^
  help: insert the missing ';'
    broken.c(2,14): insert ";"
```

`--diagnostics=json` prints each diagnostic as one JSON object on one line, without spaces, so a consumer can process
them incrementally. The same diagnostic, wrapped and spaced here for reading:

```json
{"code": "ddc.parse.expected-token", "severity": "error", "group": null,
 "primary": {"file": "broken.c",
             "start": {"line": 3, "column": 5, "offset": 35},
             "end": {"line": 3, "column": 5, "offset": 35},
             "message": "expected ';' but found 'return'"},
 "labels": [], "notes": [],
 "fixes": [{"description": "insert the missing ';'",
            "edits": [{"file": "broken.c",
                       "start": {"line": 2, "column": 14, "offset": 30},
                       "end": {"line": 2, "column": 14, "offset": 30},
                       "replacement": ";"}]}]}
```

- `group` is the warning group, or `null`.
- `primary`, each label and each note carry `file`, `start`, `end` and `message`; all but `message` are omitted when
  there is no location. Each position gives line and column for people and the byte offset for tools, so a consumer
  never recomputes either.
- `labels` carry the *evidence*: for a provable fault, the reason it is provable, which is exactly what a corrective
  edit needs.
- `labels`, `notes` and `fixes` are always present, possibly empty.

The command line writes both formats to standard error. Problems outside the program - a bad command line, an input
it cannot open, a failure of the assembler or linker a Win64 build runs - are not diagnostics but plain `ddc: ...`
lines whatever the format, told apart by the exit status: 1 for diagnosed errors, 2 for command-line and file
problems, 3 when the assembler fails and 4 when the linker fails. The library has no command line: its input
problems - no units, a unit not found or unreadable, an ill-formed `-W` option, no memory - are unlocated diagnostics
with `ddc.input.*` codes, beside the status it returns.

### Presumed locations from `#line`

`#line` changes the displayed filename and line of the source that follows, including `__FILE__`, `__LINE__`, primary
diagnostics, labels and notes. It does not move the physical bytes, change the directory used for quoted includes, or
replace the source excerpt; columns and byte offsets still identify the physical text.

A JSON span from a source with line mappings includes `physicalFile` alongside `file`, even when their names match. A
consumer locating the byte range on disk uses `physicalFile` when present, otherwise `file`. Fix edits always use
physical filenames, lines and offsets, so an edit cannot target a virtual filename introduced by `#line`.

## Fixes

A fix is a description plus the edits that carry it out. Each edit replaces a byte range with a literal string: an
empty range inserts, an empty string deletes. Several fixes on one diagnostic are alternatives; the edits within one
fix are disjoint, so a consumer may apply them in any order. Only the parser offers fixes.

Principle 1 applies with full force, because a fix is applied, not read:

> A fix is offered only when applying it is known to produce the program the author meant. Where the repair is a
> guess, the diagnostic says what is wrong and offers nothing.

A missing token is offered as an insertion after the token it belongs to, and a missing `;` only when that declaration
or statement has no earlier error. `p.x` on a `struct P *` suggests `->`, and the reverse, only after confirming the
member exists there; otherwise the swap would not compile and no fix is offered. Two further rules follow:

- **No edit inside a macro expansion.** A token from a replacement list carries the position of the macro's use, where
  an edit would change the call rather than the definition the token came from; a token in a macro's invocation is
  surrounded by the call; and the result of `#` or `##` covers no range of source. Tokens are marked as they are
  expanded and collected, and fixes are declined for all three.
- **No edit without a location.** An edit whose span has no position cannot be applied, so it is discarded rather than
  published.

## Macro-expansion backtraces

A token from a macro's replacement list is reported **where the macro is used**, the position the author can act on,
and the backtrace supplies the rest: a note naming each macro in the chain and, where it has one, a note giving its
definition, innermost first, for up to eight macros, then one note counting the expansions not shown. A macro argument
is text written at the call, so it keeps its own position and needs no backtrace.

```
sample.c(5,12): error: operand of shift operator is not an integer
      return OUTER(a);
             ^
  sample.c(5,12): note: in expansion of macro 'HEADER_BAD'
  header.h(1,9): note: 'HEADER_BAD' is defined here
  sample.c(5,12): note: in expansion of macro 'OUTER'
  sample.c(2,9): note: 'OUTER' is defined here
```

Provenance is per position, not per token, because a diagnostic identifies its location with a byte offset, so several
expansions can land on one offset: `#define PAIR(x) (BAD(x) + BAD(x))` puts tokens from two `BAD` expansions, and from
`PAIR` itself, at the position of the use of `PAIR`.

> Where expansions share a position, only the steps they all agree on are reported.

So that example names `PAIR` alone. A chain shorter than the truth costs the reader one step of context; a chain that
names the wrong macro sends an automated consumer to edit the wrong definition, the failure principle 1 exists to
prevent.

## Warning groups

Warnings belong to named groups controlled by `-W` options; the groups, their defaults and how options combine are
owned by [diagnostic-codes.md](diagnostic-codes.md#warning-groups).

## Where this lives

| Part | File | Symbols |
| --- | --- | --- |
| The model and the error limit | `src/diag.h`, `src/diag.c` | `Diagnostics`, `diag_report`, `record` |
| Ordering | `src/diag.c` | `compare_diagnostics`, `diag_render` |
| Text output | `src/diag.c` | `render_text`, `render_fix_text`, `diag_flush` |
| JSON output | `src/diag.c` | `render_json` |
| Backtraces | `src/pp.c`, `src/diag.c` | `record_expansion`, `diag_register_expansion`, `attach_backtrace` |
| `#line` | `src/pp.c`, `src/diag.c` | `source_file_add_line_map`, `source_file_presumed_position` |
| Fixes | `src/parse.c` | `token_is_editable`, `expect_with_fix`, `expect_terminator` |
| The member-operator fix | `src/parse.c` | `suggest_member_operator` |
| The library's input diagnostics | `src/api.c` | `input_error`, `compile_unit`, `finish_out_of_memory` |
| Driver messages and exit statuses | `src/main.c`, `src/driver.c` | `ddc_main`, `driver_run`, `driver_run_dos` |
