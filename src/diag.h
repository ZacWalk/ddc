/* Source buffers and diagnostic reporting.

   Diagnostics accumulate into a list rather than printing as they are raised,
   so that output can be ordered deterministically and rendered as either human
   text or machine-readable JSON. Nothing reaches the stream until diag_flush.
   See docs/diagnostics.md for the model and the rules it must satisfy. */
#ifndef DDC_DIAG_H
#define DDC_DIAG_H

#include "util.h"

#include <stdio.h>

typedef struct
{
	int offset;
	int physical_line;
	int line;
	char* name;
} SourceLineMap;

typedef struct
{
	char* name;
	char* text;
	size_t length;
	int base; /* offset of this file's first byte in the diagnostic offset space */
	IntVec line_starts;
	SourceLineMap* line_maps;
	int line_map_count;
	int line_map_capacity;
} SourceFile;

typedef enum
{
	DIAG_ERROR = 0,
	DIAG_WARNING,
	DIAG_NOTE,
	DIAG_HELP
} DiagSeverity;

typedef enum
{
	DIAG_FORMAT_TEXT = 0,
	DIAG_FORMAT_JSON
} DiagFormat;

/* How a warning group is treated. DEFAULT leaves it wherever the registry puts
   it, which for some groups means off until -Wall or -Wextra asks for them.
   ENABLED turns a group on but leaves it promotable by -Werror, which is what
   distinguishes it from WARNING — that one pins the group to a warning. */
typedef enum
{
	DIAG_GROUP_DEFAULT = 0,
	DIAG_GROUP_IGNORED,
	DIAG_GROUP_ENABLED,
	DIAG_GROUP_WARNING,
	DIAG_GROUP_ERROR
} DiagGroupSetting;

typedef struct DiagGroupOverride DiagGroupOverride;

struct DiagGroupOverride
{
	DiagGroupOverride* next;
	char* group;
	DiagGroupSetting setting;
};

typedef struct DiagExpansion DiagExpansion;

/* One step of a macro-expansion backtrace: which macro produced the token,
   where it was used and where it was defined. `outer` is the expansion this one
   happened inside, so a chain reads from the innermost macro outwards. The
   records are borrowed — the preprocessor allocates them in its arena, which
   outlives rendering. */
struct DiagExpansion
{
	const DiagExpansion* outer;
	const char* macro;
	int use;        /* offset of the invocation */
	int definition; /* offset of the macro's name in its #define, or -1 */
};

/* Byte offsets into the diagnostic offset space; `end` is exclusive. A span with
   no extent (end <= start) renders as a bare caret, and a negative `start` means
   the diagnostic carries no source location.

   With several files in play (once the preprocessor includes one), each file is
   registered at a distinct base offset, so a single integer still identifies a
   position uniquely and every existing call site keeps working. */
typedef struct
{
	int start;
	int end;
} DiagSpan;

/* Maps an invocation offset to the backtrace of everything expanded there. */
typedef struct
{
	int offset;
	const DiagExpansion* expansion;
} DiagExpansionEntry;

typedef struct DiagLabel DiagLabel;

/* A secondary span carrying the evidence for the primary message. */
struct DiagLabel
{
	DiagLabel* next;
	DiagSpan span;
	char* message;
};

typedef struct DiagEdit DiagEdit;

/* One mechanically applicable replacement of `span` by `replacement`. An empty
   span is an insertion; an empty replacement is a deletion. Edits within a fix
   are disjoint, so a consumer may apply them in any order. */
struct DiagEdit
{
	DiagEdit* next;
	DiagSpan span;
	char* replacement;
};

typedef struct DiagFix DiagFix;

/* A suggested repair: a description plus the edits that carry it out. A fix is
   offered only when applying it is known to be correct — see
   docs/diagnostics.md. Several fixes on one diagnostic are alternatives. */
struct DiagFix
{
	DiagFix* next;
	char* description;
	DiagEdit* edits;
	DiagEdit* edit_tail;
};

typedef struct Diagnostic Diagnostic;

struct Diagnostic
{
	Diagnostic* next;
	const char* code;  /* stable identifier, static storage */
	const char* group; /* warning group, static storage, may be NULL */
	DiagSeverity severity;
	DiagSpan span;
	char* message;
	DiagLabel* labels;
	DiagLabel* label_tail;
	Diagnostic* notes; /* attached notes, rendered with the parent */
	Diagnostic* note_tail;
	DiagFix* fixes; /* suggested repairs, alternatives to one another */
	DiagFix* fix_tail;
	int sequence; /* emission order, the tiebreaker for a total ordering */
};

typedef struct
{
	SourceFile* file;
	SourceFile** files; /* file table; entry 0 is the primary source */
	unsigned char* owns_file;
	int file_count;
	int file_capacity;
	int error_count;
	int warning_count;
	int max_errors;
	int fatal; /* set by diag_fatal: every later diagnostic is dropped */
	DiagFormat format;
	Diagnostic* first;
	Diagnostic* last;
	int count;
	int sequence;
	int warnings_are_errors;   /* -Werror */
	int suppress_all_warnings; /* -w */
	int enable_all;            /* -Wall */
	int enable_extra;          /* -Wextra */
	DiagGroupOverride* groups;
	DiagExpansionEntry* expansions;
	int expansion_count;
	int expansion_capacity;
} Diagnostics;

/* The code reported for call sites that have not been given a specific one. */
#define DIAG_CODE_UNCLASSIFIED "ddc.unclassified"

/* Takes owned_text. A file longer than INT_MAX bytes is refused through
   fatal, since its offsets are ints. */
void source_file_init(SourceFile* file, const char* name, char* owned_text, size_t length);
void source_file_free(SourceFile* file);
void source_file_position(const SourceFile* file, int offset, int* line_out, int* column_out);
/* Offsets, source_file_position and name always describe the physical file.
   Presumed locations apply #line only for presentation and predefined macros. */
const char* source_file_presumed_position(const SourceFile* file, int offset, long long* line_out, int* column_out);
void source_file_add_line_map(SourceFile* file, int offset, int line, const char* name);
void source_file_clear_line_maps(SourceFile* file);

void diag_init(Diagnostics* diagnostics, SourceFile* file);
/* Discards every accumulated diagnostic. Safe to call after diag_flush. */
void diag_free(Diagnostics* diagnostics);
void diag_set_format(Diagnostics* diagnostics, DiagFormat format);
/* Applies a -W argument such as "error", "no-unused" or "error=ub". Returns 0
   when the argument is not recognised. */
int diag_apply_warning_option(Diagnostics* diagnostics, const char* option);
void diag_set_group(Diagnostics* diagnostics, const char* group, DiagGroupSetting setting);

/* Renders every accumulated diagnostic and empties the list. Must run before
   the SourceFile is freed, because rendering quotes the source text. */
void diag_flush(Diagnostics* diagnostics, FILE* stream);
/* Renders every accumulated diagnostic, in order, in the given format and
   leaves the list as it is. */
void diag_render(Diagnostics* diagnostics, DiagFormat format, StrBuf* out);

DiagSpan diag_span(int start, int end);
DiagSpan diag_point(int offset);

/* Registers a file and assigns it a base in the diagnostic offset space.
   Returns the base; add it to a token's file-local offset. The Diagnostics
   object does not take ownership. Files that would carry the offset space past
   INT_MAX are refused through fatal. */
int diag_add_file(Diagnostics* diagnostics, SourceFile* file);
/* As diag_add_file, but the file and its text are freed by diag_free. Used for
   files the preprocessor opens, whose text must outlive rendering. */
int diag_add_owned_file(Diagnostics* diagnostics, SourceFile* file);
/* Finds the file containing a diagnostic offset, or NULL. */
SourceFile* diag_resolve(Diagnostics* diagnostics, int offset);

/* Records that whatever was expanded at `offset` carries this backtrace, so a
   diagnostic reported there is given the chain without every call site having to
   carry one. When two different expansions share an offset — one macro whose
   replacement list invokes two others — only the part of the chain they agree on
   is kept, because a backtrace that might be the wrong one is worse than a
   shorter true one. */
void diag_register_expansion(Diagnostics* diagnostics, int offset, const DiagExpansion* expansion);
const DiagExpansion* diag_expansion_at(const Diagnostics* diagnostics, int offset);

/* Records a diagnostic and returns it so labels and notes can be attached.
   Returns NULL when the error limit has been reached. */
Diagnostic* diag_report(Diagnostics* diagnostics, DiagSeverity severity, const char* code, const char* group,
                        DiagSpan span, const char* format, ...);
void diag_label(Diagnostics* diagnostics, Diagnostic* parent, DiagSpan span, const char* format, ...);
void diag_attach_note(Diagnostics* diagnostics, Diagnostic* parent, DiagSpan span, const char* format, ...);

/* Attaches a suggested repair and returns it so edits can be added. Returns
   NULL when the diagnostic was suppressed, which every diag_fix_* call tolerates,
   so a call site never has to test for it. */
DiagFix* diag_fix(Diagnostics* diagnostics, Diagnostic* parent, const char* format, ...);
/* Edits are dropped when the span has no location, since an edit that cannot be
   applied is worse than no suggestion at all. */
void diag_fix_replace(Diagnostics* diagnostics, DiagFix* fix, DiagSpan span, const char* replacement);
void diag_fix_insert(Diagnostics* diagnostics, DiagFix* fix, int offset, const char* text);
void diag_fix_remove(Diagnostics* diagnostics, DiagFix* fix, DiagSpan span);

/* Point-based reporting. The code is required so that an uncoded diagnostic
   cannot be raised by accident; see docs/diagnostic-codes.md for the registry.
   `group` names the -W group a warning belongs to. */
void diag_error(Diagnostics* diagnostics, const char* code, int offset, const char* format, ...);
/* An error after which nothing more is worth reporting, such as a source nested
   past ddc's limit: the stage that reports it stops, and every later
   diagnostic is dropped. */
void diag_fatal(Diagnostics* diagnostics, const char* code, int offset, const char* format, ...);
void diag_warning(Diagnostics* diagnostics, const char* code, const char* group, int offset, const char* format, ...);
void diag_note(Diagnostics* diagnostics, const char* code, int offset, const char* format, ...);

const char* diag_severity_name(DiagSeverity severity);

#endif
