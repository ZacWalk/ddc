# Diagnostics and static analysis

The primary differentiator. See [strategy.md](./strategy.md) for why.

## Design principles

### 1. Proofs, not suspicions

A human reading a false positive shrugs and moves on. An automated consumer
reading a false positive **edits working code to silence it**. The cost of a
wrong diagnostic is therefore much higher than in a conventional compiler.

> Every diagnostic above the classic-warning tier must be a proof. If ddc cannot
> demonstrate that a fault occurs on some reachable path, it stays silent.

Where a check is useful but not provable, it belongs behind an explicit opt-in
group, off by default, and clearly labelled as heuristic.

### 2. Diagnostics must not vary with `-O`

If analysis is derived from the e-graph, there is an obvious trap: `-O0` skips
the optimiser, so `-O0` and `-O2` would report different faults. That is
unacceptable — a build that is quiet at `-O0` and noisy at `-O2` destroys trust
in both.

**Resolution:** the analysis pass runs unconditionally with its own fixed
saturation budget, independent of the `-O` level, which controls only the
*optimisation* budget. Analysis results are computed before extraction and are
never affected by which nodes extraction chooses.

### 3. Stable identifiers

Every diagnostic carries a stable code (for example `ddc.ub.shift-width`). Codes
are permanent once published. Consumers key on codes; message text may be
reworded freely. The registry is [diagnostic-codes.md](./diagnostic-codes.md).

### 4. Deterministic ordering

Diagnostics are emitted sorted by file, then byte offset, then code. Identical
input yields byte-identical diagnostic output — the same commitment already made
for COFF emission.

## The model

`Diagnostics` accumulates records and renders them once, at `diag_flush`, in
either `--diagnostics=text` (default) or `--diagnostics=json`. Nothing reaches
the stream as it is raised, which is what makes deterministic ordering and
machine-readable output possible.

Ordering is total and reproducible: located diagnostics sort by byte offset,
unlocated ones sort last, and emission order breaks ties.

Declared in `src/diag.h`:

```
Diagnostic
  code            stable identifier, e.g. "ddc.parse.expected-token"
  severity        error | warning | note | help
  primary         Span + message
  labels[]        secondary Spans with their own messages
  notes[]         attached explanatory Diagnostics
  fixes[]         suggested edits
  group           warning group for -W control, e.g. "unused"

Span
  file            index into the file table
  start, end      byte offsets
  expansion       optional macro/include backtrace

Fix
  description     human-readable summary
  edits[]         { span, replacement } — mechanically applicable
```

`Diagnostics` accumulates records in an arena and renders at the end, rather
than printing as it goes. Text rendering becomes one consumer of the model; JSON
becomes another.

## Output formats

`--diagnostics=text` (default, human-facing) and `--diagnostics=json`.

The JSON form is a stream of objects, one per line, so a consumer can process
diagnostics incrementally without a complete parse:

```json
{
  "code": "ddc.ub.shift-width",
  "severity": "error",
  "primary": {
    "file": "src/hash.c",
    "start": {"line": 42, "column": 12, "offset": 981},
    "end":   {"line": 42, "column": 20, "offset": 989},
    "message": "shift count 34 is not less than the width of 'int' (32)"
  },
  "labels": [
    {"file": "src/hash.c", "start": {"line": 39, "column": 9, "offset": 902},
     "end": {"line": 39, "column": 19, "offset": 912},
     "message": "'shift' is always 34 here"}
  ],
  "notes": [
    {"message": "shifting by more than the operand width is undefined behaviour (C23 6.5.7p3)"}
  ],
  "fixes": [],
  "group": "ub"
}
```

Design notes:

- Both line/column (human) and byte offset (machine) are given, so a consumer
  never has to recompute either.
- `labels` carry the *evidence*. For a provable fault, the label points at the
  reason the fault is provable — which is exactly what a corrective edit needs.
- Standard clause references in `notes` let a consumer look up the rule rather
  than guess at intent.

### Presumed locations from `#line`

`#line` changes the displayed filename and line of following source, including
`__FILE__`, `__LINE__`, primary diagnostics, labels and notes. It does not move
the physical bytes, change the directory used for quoted includes, or replace
the source excerpt. Columns and byte offsets still identify the physical text.

A JSON span from a source with line mappings includes `physicalFile` alongside
`file`, even when their names match. Consumers locating the byte range on disk use
`physicalFile` when present, otherwise `file`. Fix-it spans always use physical
filenames, lines and offsets, so an edit cannot accidentally target a virtual
filename introduced by `#line`.

## Fixes

A fix is a description plus the edits that carry it out, and each edit replaces
a byte range with a literal string: an empty range inserts, an empty string
deletes. Several fixes on one diagnostic are alternatives; the edits within one
fix are disjoint, so a consumer may apply them in any order.

Principle 1 applies with full force here, because a fix is applied, not read:

> A fix is offered only when applying it is known to produce the program the
> author meant. Where the repair is a guess, the diagnostic says what is wrong
> and offers nothing.

So `p.x` on a `struct P *` suggests `->` only after confirming the pointee
really has that member; without it the swap would not compile and no fix is
offered. Two further rules follow from the same principle:

- **No edit inside a macro expansion.** A token produced by an expansion carries
  the definition's position, so an edit there would rewrite the macro rather
  than the use. Tokens are marked as they are expanded and fixes are declined
  for them.
- **No edit without a location.** An edit whose span has no position cannot be
  applied, so it is discarded rather than published.

In text output a fix renders as a `help:` line followed by one located line per
edit; in JSON it is the `fixes` array, which is always present, carrying
`description` and `edits[]` with both line/column and byte offsets.

## Macro-expansion backtraces

A token from a macro's replacement list is reported **where the macro was
used**, because that is the position the author can act on, and the backtrace
supplies the rest: one note naming each macro in the chain and one giving its
definition, innermost first. A macro argument is different — it is text written
at the call — so it keeps its own position and needs no backtrace.

Provenance is per position, not per token, because a diagnostic identifies its
location with a byte offset. Several expansions can therefore land on one
offset: `#define PAIR(x) (BAD(x) + BAD(x))` puts tokens from two `BAD`
expansions, and from `PAIR` itself, at the position where `PAIR` was used.

> Where expansions share a position, only the steps they all agree on are
> reported.

So the example above names `PAIR` alone. A chain that is shorter than the truth
costs the reader one step of context; a chain that names the wrong macro sends
an automated consumer to edit the wrong definition, which is the failure
principle 1 exists to prevent.

## Analysis tiers

Each tier maps to a real stage of the existing pipeline.

| Tier | What | Where | Provable? |
| --- | --- | --- | --- |
| 0 | Syntax and type errors | `lex.c`, `parse.c` | yes |
| 1 | Classic warnings — unused, shadowing, lossy implicit conversion, missing return | `parse.c` | yes (syntactic) |
| 2 | Flow-sensitive — use before initialisation, unreachable code, dead stores | `lower.c` / `ir.c`, from SSA | yes |
| 3 | **Provable UB** — shift ≥ width, division by constant zero, null dereference, constant out-of-bounds index, provable signed overflow | `opt.c` / `egraph.c` | yes, by construction |
| 4 | Runtime instrumentation (UBSan-style) for what tier 3 cannot prove statically | `lower.c` + runtime | n/a — dynamic |

Tier 2 is nearly free: SSA is already constructed during the AST walk using the
Braun et al. algorithm, so a read of a variable with no reaching definition is
directly observable at construction time rather than requiring a separate
dataflow pass.

Tier 3 is the differentiator — see
[strategy.md](./strategy.md#3-equality-saturation-as-an-analysis-engine) for why
this is hard to copy. The work is to record *why* an e-class holds a constant so
a diagnostic can cite its evidence, and to surface that instead of discarding it.

## Warning groups and control

`-Wall`, `-Wextra`, `-Werror`, `-Wno-<group>`, `-Werror=<group>`, and
`-Wno-error=<group>`. Groups are named, not numbered. `ub` is an error group by
default: provable undefined behaviour is a defect, not a style preference.

A group may also be **off by default**. That is for reports about code which is
legal and frequently deliberate — an unused local, a shadowed name — where
reporting unconditionally would train the reader to ignore the output. Such a
group stays silent until `-W<group>`, `-Wall` or `-Wextra` asks for it; which
sets a group belongs to is recorded in
[diagnostic-codes.md](./diagnostic-codes.md#warning-groups).

Enabling a group and fixing its severity are separate: `-W<group>` turns one on
and leaves `-Werror` free to promote it, while `-Wno-error=<group>` pins it to a
warning.

## Documentation obligation

Every published code gets an entry in
[diagnostic-codes.md](./diagnostic-codes.md) explaining what the rule is and how
to fix it. A consumer that receives `ddc.ub.shift-width` should be able to
retrieve that entry from the code alone.

## Implementation order

Owned by [todo.md](./todo.md) — the model and formats sit in Phase 1, the
analysis tiers in Phase 8.
