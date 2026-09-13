#include "diag.h"

#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void source_file_init(SourceFile *file, const char *name, char *owned_text, size_t length) {
    size_t index;
    file->name = (char *)xmalloc(strlen(name) + 1);
    memcpy(file->name, name, strlen(name) + 1);
    file->text = owned_text;
    file->length = length;
    file->base = 0;
    file->line_maps = NULL;
    file->line_map_count = 0;
    file->line_map_capacity = 0;
    intvec_init(&file->line_starts);
    intvec_push(&file->line_starts, 0);
    for (index = 0; index < length; index += 1) {
        if (owned_text[index] == '\n') intvec_push(&file->line_starts, (int)index + 1);
    }
}

void source_file_free(SourceFile *file) {
    source_file_clear_line_maps(file);
    free(file->name);
    free(file->text);
    intvec_free(&file->line_starts);
    file->name = NULL;
    file->text = NULL;
    file->length = 0;
}

void source_file_position(const SourceFile *file, int offset, int *line_out, int *column_out) {
    int low = 0;
    int high = file->line_starts.count - 1;
    int best = 0;
    if (offset < 0) offset = 0;
    if ((size_t)offset > file->length) offset = (int)file->length;
    while (low <= high) {
        int middle = low + (high - low) / 2;
        if (file->line_starts.data[middle] <= offset) {
            best = middle;
            low = middle + 1;
        } else {
            high = middle - 1;
        }
    }
    *line_out = best + 1;
    *column_out = offset - file->line_starts.data[best] + 1;
}

void source_file_clear_line_maps(SourceFile *file) {
    int index;
    for (index = 0; index < file->line_map_count; index += 1) {
        free(file->line_maps[index].name);
    }
    free(file->line_maps);
    file->line_maps = NULL;
    file->line_map_count = 0;
    file->line_map_capacity = 0;
}

const char *source_file_presumed_position(const SourceFile *file, int offset,
                                          long long *line_out, int *column_out) {
    int line;
    int low = 0;
    int high = file->line_map_count - 1;
    int best = -1;
    source_file_position(file, offset, &line, column_out);
    while (low <= high) {
        int middle = low + (high - low) / 2;
        if (file->line_maps[middle].offset <= offset) {
            best = middle;
            low = middle + 1;
        } else {
            high = middle - 1;
        }
    }
    *line_out = line;
    if (best >= 0) {
        const SourceLineMap *map = &file->line_maps[best];
        *line_out = (long long)map->line + line - map->physical_line;
        return map->name;
    }
    return file->name;
}

void source_file_add_line_map(SourceFile *file, int offset, int line, const char *name) {
    SourceLineMap *map;
    long long previous_line;
    int column;
    char *copy;
    if (name == NULL) {
        name = source_file_presumed_position(file, offset, &previous_line, &column);
    }
    copy = (char *)xmalloc(strlen(name) + 1);
    strcpy(copy, name);
    if (file->line_map_count == file->line_map_capacity) {
        file->line_map_capacity = file->line_map_capacity != 0 ? file->line_map_capacity * 2 : 8;
        file->line_maps = (SourceLineMap *)xrealloc(
            file->line_maps, (size_t)file->line_map_capacity * sizeof(SourceLineMap));
    }
    map = &file->line_maps[file->line_map_count++];
    map->offset = offset;
    source_file_position(file, offset, &map->physical_line, &column);
    map->line = line;
    map->name = copy;
}

void diag_init(Diagnostics *diagnostics, SourceFile *file) {
    diagnostics->file = file;
    diagnostics->files = NULL;
    diagnostics->owns_file = NULL;
    diagnostics->file_count = 0;
    diagnostics->file_capacity = 0;
    diagnostics->error_count = 0;
    diagnostics->warning_count = 0;
    diagnostics->max_errors = 25;
    diagnostics->format = DIAG_FORMAT_TEXT;
    diagnostics->first = NULL;
    diagnostics->last = NULL;
    diagnostics->count = 0;
    diagnostics->sequence = 0;
    diagnostics->warnings_are_errors = 0;
    diagnostics->suppress_all_warnings = 0;
    diagnostics->enable_all = 0;
    diagnostics->enable_extra = 0;
    diagnostics->groups = NULL;
    diagnostics->expansions = NULL;
    diagnostics->expansion_count = 0;
    diagnostics->expansion_capacity = 0;
    if (file != NULL) diag_add_file(diagnostics, file);
}

static int add_file(Diagnostics *diagnostics, SourceFile *file, int owned) {
    int index;
    int base = 0;
    for (index = 0; index < diagnostics->file_count; index += 1) {
        if (diagnostics->files[index] == file) return diagnostics->files[index]->base;
    }
    if (diagnostics->file_count > 0) {
        SourceFile *last = diagnostics->files[diagnostics->file_count - 1];
        /* Leave a gap so an end-of-file position cannot land in the next file. */
        base = last->base + (int)last->length + 1;
    }
    file->base = base;
    if (diagnostics->file_count + 1 > diagnostics->file_capacity) {
        diagnostics->file_capacity =
            diagnostics->file_capacity != 0 ? diagnostics->file_capacity * 2 : 8;
        diagnostics->files = (SourceFile **)xrealloc(
            diagnostics->files, (size_t)diagnostics->file_capacity * sizeof(SourceFile *));
        diagnostics->owns_file = (unsigned char *)xrealloc(diagnostics->owns_file,
                                                           (size_t)diagnostics->file_capacity);
    }
    diagnostics->files[diagnostics->file_count] = file;
    diagnostics->owns_file[diagnostics->file_count] = (unsigned char)owned;
    diagnostics->file_count += 1;
    return base;
}

int diag_add_file(Diagnostics *diagnostics, SourceFile *file) {
    return add_file(diagnostics, file, 0);
}

int diag_add_owned_file(Diagnostics *diagnostics, SourceFile *file) {
    return add_file(diagnostics, file, 1);
}

SourceFile *diag_resolve(Diagnostics *diagnostics, int offset) {
    int index;
    if (offset < 0) return NULL;
    for (index = diagnostics->file_count - 1; index >= 0; index -= 1) {
        SourceFile *file = diagnostics->files[index];
        if (offset >= file->base) return file;
    }
    return diagnostics->file;
}

static int expansion_depth(const DiagExpansion *expansion) {
    int depth = 0;
    for (; expansion != NULL; expansion = expansion->outer) depth += 1;
    return depth;
}

/* Two records describe the same step when the same macro was used at the same
   place, even though each expansion allocates its own record. */
static int same_expansion_step(const DiagExpansion *left, const DiagExpansion *right) {
    if (left == right) return 1;
    if (left == NULL || right == NULL) return 0;
    return left->use == right->use && left->definition == right->definition &&
           strcmp(left->macro, right->macro) == 0;
}

/* The longest tail two chains agree on. What remains is true of every token at
   the offset, which is what makes the merged backtrace safe to report. */
static const DiagExpansion *common_expansion(const DiagExpansion *left,
                                             const DiagExpansion *right) {
    int left_depth = expansion_depth(left);
    int right_depth = expansion_depth(right);
    while (left_depth > right_depth) {
        left = left->outer;
        left_depth -= 1;
    }
    while (right_depth > left_depth) {
        right = right->outer;
        right_depth -= 1;
    }
    while (!same_expansion_step(left, right)) {
        left = left->outer;
        right = right->outer;
    }
    return left;
}

void diag_register_expansion(Diagnostics *diagnostics, int offset,
                             const DiagExpansion *expansion) {
    DiagExpansionEntry *entry;
    if (offset < 0 || expansion == NULL) return;
    /* Tokens sharing an offset are adjacent in the stream, so folding into the
       previous entry keeps the table one row per position. */
    if (diagnostics->expansion_count > 0) {
        entry = &diagnostics->expansions[diagnostics->expansion_count - 1];
        if (entry->offset == offset) {
            entry->expansion = common_expansion(entry->expansion, expansion);
            return;
        }
    }
    if (diagnostics->expansion_count + 1 > diagnostics->expansion_capacity) {
        diagnostics->expansion_capacity =
            diagnostics->expansion_capacity != 0 ? diagnostics->expansion_capacity * 2 : 16;
        diagnostics->expansions = (DiagExpansionEntry *)xrealloc(
            diagnostics->expansions,
            (size_t)diagnostics->expansion_capacity * sizeof(DiagExpansionEntry));
    }
    entry = &diagnostics->expansions[diagnostics->expansion_count];
    entry->offset = offset;
    entry->expansion = expansion;
    diagnostics->expansion_count += 1;
}

const DiagExpansion *diag_expansion_at(const Diagnostics *diagnostics, int offset) {
    const DiagExpansion *result = NULL;
    int found = 0;
    int index;
    if (offset < 0) return NULL;
    /* Folding across every matching row as well means the answer does not
       depend on the order rows were added in. */
    for (index = 0; index < diagnostics->expansion_count; index += 1) {
        if (diagnostics->expansions[index].offset != offset) continue;
        result = found ? common_expansion(result, diagnostics->expansions[index].expansion)
                       : diagnostics->expansions[index].expansion;
        found = 1;
    }
    return result;
}

void diag_set_group(Diagnostics *diagnostics, const char *group, DiagGroupSetting setting) {
    DiagGroupOverride *override = diagnostics->groups;
    size_t length;
    for (; override != NULL; override = override->next) {
        if (strcmp(override->group, group) == 0) {
            override->setting = setting;
            return;
        }
    }
    override = (DiagGroupOverride *)xcalloc(1, sizeof(DiagGroupOverride));
    length = strlen(group);
    override->group = (char *)xmalloc(length + 1);
    memcpy(override->group, group, length + 1);
    override->setting = setting;
    override->next = diagnostics->groups;
    diagnostics->groups = override;
}

static DiagGroupSetting group_setting(Diagnostics *diagnostics, const char *group) {
    DiagGroupOverride *override;
    if (group == NULL) return DIAG_GROUP_DEFAULT;
    for (override = diagnostics->groups; override != NULL; override = override->next) {
        if (strcmp(override->group, group) == 0) return override->setting;
    }
    return DIAG_GROUP_DEFAULT;
}

/* The warning groups ddc defines, and when each is on. A group that is off by
   default is one whose reports are useful but not wanted in every build; it
   stays silent until -W<group>, -Wall or -Wextra asks for it. The registry in
   docs/diagnostic-codes.md documents them. */
typedef struct {
    const char *name;
    unsigned char on_by_default;
    unsigned char in_all;   /* -Wall asks for it */
    unsigned char in_extra; /* -Wextra asks for it */
} DiagGroupInfo;

static const DiagGroupInfo group_registry[] = {
    {"preprocessor", 1, 0, 0},
    {"empty-record", 1, 0, 0},
    {"attributes", 1, 0, 0},
    {"implicit-function-declaration", 1, 0, 0},
    {"return-type", 1, 0, 0},
    {"unused", 0, 1, 0},
    {"unused-parameter", 0, 0, 1},
    {"shadow", 0, 0, 0},
    {NULL, 0, 0, 0}};

/* An unregistered group is treated as on, so a diagnostic is never lost to a
   missing table entry. */
static int group_is_on(Diagnostics *diagnostics, const char *group) {
    int index;
    if (group == NULL) return 1;
    for (index = 0; group_registry[index].name != NULL; index += 1) {
        if (strcmp(group_registry[index].name, group) != 0) continue;
        if (group_registry[index].on_by_default) return 1;
        if (diagnostics->enable_all && group_registry[index].in_all) return 1;
        if (diagnostics->enable_extra && group_registry[index].in_extra) return 1;
        return 0;
    }
    return 1;
}

int diag_apply_warning_option(Diagnostics *diagnostics, const char *option) {
    if (strcmp(option, "error") == 0) {
        diagnostics->warnings_are_errors = 1;
        return 1;
    }
    if (strcmp(option, "no-error") == 0) {
        diagnostics->warnings_are_errors = 0;
        return 1;
    }
    /* -Wall and -Wextra ask for the groups the registry assigns to them. */
    if (strcmp(option, "all") == 0) {
        diagnostics->enable_all = 1;
        return 1;
    }
    if (strcmp(option, "extra") == 0) {
        diagnostics->enable_extra = 1;
        return 1;
    }
    if (strcmp(option, "no-all") == 0) {
        diagnostics->enable_all = 0;
        return 1;
    }
    if (strcmp(option, "no-extra") == 0) {
        diagnostics->enable_extra = 0;
        return 1;
    }
    if (strncmp(option, "no-error=", 9) == 0) {
        if (option[9] == '\0') return 0;
        diag_set_group(diagnostics, option + 9, DIAG_GROUP_WARNING);
        return 1;
    }
    if (strncmp(option, "error=", 6) == 0) {
        if (option[6] == '\0') return 0;
        diag_set_group(diagnostics, option + 6, DIAG_GROUP_ERROR);
        return 1;
    }
    if (strncmp(option, "no-", 3) == 0) {
        if (option[3] == '\0') return 0;
        diag_set_group(diagnostics, option + 3, DIAG_GROUP_IGNORED);
        return 1;
    }
    if (option[0] == '\0') return 0;
    diag_set_group(diagnostics, option, DIAG_GROUP_ENABLED);
    return 1;
}

void diag_set_format(Diagnostics *diagnostics, DiagFormat format) {
    diagnostics->format = format;
}

const char *diag_severity_name(DiagSeverity severity) {
    switch (severity) {
    case DIAG_ERROR: return "error";
    case DIAG_WARNING: return "warning";
    case DIAG_NOTE: return "note";
    case DIAG_HELP: return "help";
    default: return "error";
    }
}

DiagSpan diag_span(int start, int end) {
    DiagSpan span;
    span.start = start;
    span.end = end;
    return span;
}

DiagSpan diag_point(int offset) { return diag_span(offset, offset); }

/* Formats into a freshly allocated string. The va_list is consumed. */
static char *format_message(const char *format, va_list arguments) {
    va_list measure;
    char *buffer;
    int length;
    va_copy(measure, arguments);
    length = vsnprintf(NULL, 0, format, measure);
    va_end(measure);
    if (length < 0) length = 0;
    buffer = (char *)xmalloc((size_t)length + 1);
    vsnprintf(buffer, (size_t)length + 1, format, arguments);
    buffer[length] = '\0';
    return buffer;
}

static char *duplicate_message(const char *text) {
    size_t length = strlen(text);
    char *buffer = (char *)xmalloc(length + 1);
    memcpy(buffer, text, length + 1);
    return buffer;
}

static void free_labels(DiagLabel *label) {    while (label != NULL) {
        DiagLabel *next = label->next;
        free(label->message);
        free(label);
        label = next;
    }
}

static void free_fixes(DiagFix *fix) {
    while (fix != NULL) {
        DiagFix *next_fix = fix->next;
        DiagEdit *edit = fix->edits;
        while (edit != NULL) {
            DiagEdit *next_edit = edit->next;
            free(edit->replacement);
            free(edit);
            edit = next_edit;
        }
        free(fix->description);
        free(fix);
        fix = next_fix;
    }
}

static void free_diagnostics(Diagnostic *diagnostic) {
    while (diagnostic != NULL) {
        Diagnostic *next = diagnostic->next;
        free_labels(diagnostic->labels);
        free_fixes(diagnostic->fixes);
        free_diagnostics(diagnostic->notes);
        free(diagnostic->message);
        free(diagnostic);
        diagnostic = next;
    }
}

/* Discards accumulated records but keeps the -W configuration, which must
   survive a flush. */
static void clear_diagnostics(Diagnostics *diagnostics) {
    free_diagnostics(diagnostics->first);
    diagnostics->first = NULL;
    diagnostics->last = NULL;
    diagnostics->count = 0;
}

void diag_free(Diagnostics *diagnostics) {
    DiagGroupOverride *override = diagnostics->groups;
    clear_diagnostics(diagnostics);
    while (override != NULL) {
        DiagGroupOverride *next = override->next;
        free(override->group);
        free(override);
        override = next;
    }
    diagnostics->groups = NULL;
    {
        int index;
        for (index = 0; index < diagnostics->file_count; index += 1) {
            if (!diagnostics->owns_file[index]) continue;
            source_file_free(diagnostics->files[index]);
            free(diagnostics->files[index]);
        }
    }
    free(diagnostics->files);
    free(diagnostics->owns_file);
    free(diagnostics->expansions);
    diagnostics->files = NULL;
    diagnostics->owns_file = NULL;
    diagnostics->expansions = NULL;
    diagnostics->expansion_count = 0;
    diagnostics->expansion_capacity = 0;
    diagnostics->file_count = 0;
    diagnostics->file_capacity = 0;
}

static Diagnostic *new_diagnostic(Diagnostics *diagnostics, DiagSeverity severity,
                                  const char *code, const char *group, DiagSpan span,
                                  char *message) {
    Diagnostic *diagnostic = (Diagnostic *)xcalloc(1, sizeof(Diagnostic));
    diagnostic->code = code != NULL ? code : DIAG_CODE_UNCLASSIFIED;
    diagnostic->group = group;
    diagnostic->severity = severity;
    diagnostic->span = span;
    diagnostic->message = message;
    diagnostic->sequence = diagnostics->sequence;
    diagnostics->sequence += 1;
    return diagnostic;
}

static void append(Diagnostics *diagnostics, Diagnostic *diagnostic) {
    if (diagnostics->last == NULL) {
        diagnostics->first = diagnostic;
    } else {
        diagnostics->last->next = diagnostic;
    }
    diagnostics->last = diagnostic;
    diagnostics->count += 1;
}

/* Notes where a token came from when it was produced by a macro. The chain is
   attached to the diagnostic itself, so it survives sorting and renders in both
   formats with the rest of the record. */
#define DIAG_BACKTRACE_LIMIT 8

static void attach_backtrace(Diagnostics *diagnostics, Diagnostic *parent) {
    const DiagExpansion *expansion = diag_expansion_at(diagnostics, parent->span.start);
    int depth = 0;
    for (; expansion != NULL; expansion = expansion->outer) {
        if (depth == DIAG_BACKTRACE_LIMIT) {
            diag_attach_note(diagnostics, parent, diag_span(-1, -1),
                             "%d further expansion(s) not shown", expansion_depth(expansion));
            return;
        }
        diag_attach_note(diagnostics, parent, diag_point(expansion->use),
                         "in expansion of macro '%s'", expansion->macro);
        if (expansion->definition >= 0) {
            diag_attach_note(diagnostics, parent, diag_point(expansion->definition),
                             "'%s' is defined here", expansion->macro);
        }
        depth += 1;
    }
}

/* Records the diagnostic unless the error limit has been reached, in which case
   a single unlocated "too many errors" report replaces the remainder. */
static Diagnostic *record(Diagnostics *diagnostics, DiagSeverity severity, const char *code,
                          const char *group, DiagSpan span, char *message) {
    Diagnostic *diagnostic;
    if (severity == DIAG_WARNING) {
        DiagGroupSetting setting = group_setting(diagnostics, group);
        if (setting == DIAG_GROUP_IGNORED ||
            (setting == DIAG_GROUP_DEFAULT && !group_is_on(diagnostics, group)) ||
            (diagnostics->suppress_all_warnings && setting != DIAG_GROUP_ERROR)) {
            free(message);
            return NULL;
        }
        if (setting == DIAG_GROUP_ERROR ||
            (diagnostics->warnings_are_errors && setting != DIAG_GROUP_WARNING)) {
            severity = DIAG_ERROR;
        }
    }
    if (severity == DIAG_ERROR) {
        if (diagnostics->error_count >= diagnostics->max_errors) {
            if (diagnostics->error_count == diagnostics->max_errors) {
                char *limit = duplicate_message("too many errors, stopping");
                diagnostic = new_diagnostic(diagnostics, DIAG_ERROR, "ddc.too-many-errors", NULL,
                                            diag_span(-1, -1), limit);
                append(diagnostics, diagnostic);
                diagnostics->error_count += 1;
            }
            free(message);
            return NULL;
        }
        diagnostics->error_count += 1;
    } else if (severity == DIAG_WARNING) {
        diagnostics->warning_count += 1;
    }
    diagnostic = new_diagnostic(diagnostics, severity, code, group, span, message);
    append(diagnostics, diagnostic);
    if (severity != DIAG_NOTE) attach_backtrace(diagnostics, diagnostic);
    return diagnostic;
}

Diagnostic *diag_report(Diagnostics *diagnostics, DiagSeverity severity, const char *code,
                        const char *group, DiagSpan span, const char *format, ...) {
    va_list arguments;
    char *message;
    va_start(arguments, format);
    message = format_message(format, arguments);
    va_end(arguments);
    return record(diagnostics, severity, code, group, span, message);
}

void diag_label(Diagnostics *diagnostics, Diagnostic *parent, DiagSpan span, const char *format,
                ...) {
    va_list arguments;
    DiagLabel *label;
    (void)diagnostics;
    if (parent == NULL) return;
    label = (DiagLabel *)xcalloc(1, sizeof(DiagLabel));
    label->span = span;
    va_start(arguments, format);
    label->message = format_message(format, arguments);
    va_end(arguments);
    if (parent->label_tail == NULL) {
        parent->labels = label;
    } else {
        parent->label_tail->next = label;
    }
    parent->label_tail = label;
}

void diag_attach_note(Diagnostics *diagnostics, Diagnostic *parent, DiagSpan span,
                      const char *format, ...) {
    va_list arguments;
    Diagnostic *note;
    char *message;
    if (parent == NULL) return;
    va_start(arguments, format);
    message = format_message(format, arguments);
    va_end(arguments);
    note = new_diagnostic(diagnostics, DIAG_NOTE, parent->code, parent->group, span, message);
    if (parent->note_tail == NULL) {
        parent->notes = note;
    } else {
        parent->note_tail->next = note;
    }
    parent->note_tail = note;
}

DiagFix *diag_fix(Diagnostics *diagnostics, Diagnostic *parent, const char *format, ...) {
    va_list arguments;
    DiagFix *fix;
    (void)diagnostics;
    if (parent == NULL) return NULL;
    fix = (DiagFix *)xcalloc(1, sizeof(DiagFix));
    va_start(arguments, format);
    fix->description = format_message(format, arguments);
    va_end(arguments);
    if (parent->fix_tail == NULL) {
        parent->fixes = fix;
    } else {
        parent->fix_tail->next = fix;
    }
    parent->fix_tail = fix;
    return fix;
}

void diag_fix_replace(Diagnostics *diagnostics, DiagFix *fix, DiagSpan span,
                      const char *replacement) {
    DiagEdit *edit;
    (void)diagnostics;
    if (fix == NULL || span.start < 0) return;
    if (span.end < span.start) span.end = span.start;
    edit = (DiagEdit *)xcalloc(1, sizeof(DiagEdit));
    edit->span = span;
    edit->replacement = duplicate_message(replacement != NULL ? replacement : "");
    if (fix->edit_tail == NULL) {
        fix->edits = edit;
    } else {
        fix->edit_tail->next = edit;
    }
    fix->edit_tail = edit;
}

void diag_fix_insert(Diagnostics *diagnostics, DiagFix *fix, int offset, const char *text) {
    diag_fix_replace(diagnostics, fix, diag_point(offset), text);
}

void diag_fix_remove(Diagnostics *diagnostics, DiagFix *fix, DiagSpan span) {
    diag_fix_replace(diagnostics, fix, span, "");
}

void diag_error(Diagnostics *diagnostics, const char *code, int offset, const char *format, ...) {
    va_list arguments;
    char *message;
    va_start(arguments, format);
    message = format_message(format, arguments);
    va_end(arguments);
    record(diagnostics, DIAG_ERROR, code, NULL, diag_point(offset), message);
}

void diag_warning(Diagnostics *diagnostics, const char *code, const char *group, int offset,
                  const char *format, ...) {
    va_list arguments;
    char *message;
    va_start(arguments, format);
    message = format_message(format, arguments);
    va_end(arguments);
    record(diagnostics, DIAG_WARNING, code, group, diag_point(offset), message);
}

void diag_note(Diagnostics *diagnostics, const char *code, int offset, const char *format, ...) {
    va_list arguments;
    char *message;
    va_start(arguments, format);
    message = format_message(format, arguments);
    va_end(arguments);
    record(diagnostics, DIAG_NOTE, code, NULL, diag_point(offset), message);
}

/* Renders the offending source line with a caret under the primary column, and
   tildes across the remainder of the span. Zero-extent spans render exactly as
   they did before spans existed: a bare caret. */
static void render_snippet(FILE *stream, const SourceFile *file, DiagSpan span, int line,
                           int column) {
    int start;
    int end;
    int index;
    int extent;
    int local_start = span.start - file->base;
    if (file == NULL || line <= 0 || line > file->line_starts.count) return;
    start = file->line_starts.data[line - 1];
    end = line < file->line_starts.count ? file->line_starts.data[line] : (int)file->length;
    while (end > start && (file->text[end - 1] == '\n' || file->text[end - 1] == '\r')) end -= 1;
    fprintf(stream, "  %.*s\n  ", end - start, file->text + start);
    for (index = 1; index < column; index += 1) {
        fputc(file->text[start + index - 1] == '\t' ? '\t' : ' ', stream);
    }
    fputc('^', stream);
    extent = span.end - span.start;
    if (local_start + extent > end) extent = end - local_start;
    for (index = 1; index < extent; index += 1) fputc('~', stream);
    fputc('\n', stream);
}

/* A fix renders as a help line and one line per edit, each located like any
   other diagnostic position so a human can apply it by hand and a tool by
   offset. */
static void render_fix_text(FILE *stream, Diagnostics *diagnostics, const DiagFix *fix) {
    const DiagEdit *edit;
    fprintf(stream, "  %s: %s\n", diag_severity_name(DIAG_HELP), fix->description);
    for (edit = fix->edits; edit != NULL; edit = edit->next) {
        const SourceFile *file = diag_resolve(diagnostics, edit->span.start);
        int line = 0;
        int column = 0;
        if (file == NULL) continue;
        source_file_position(file, edit->span.start - file->base, &line, &column);
        fprintf(stream, "    %s(%d,%d): ", file->name, line, column);
        if (edit->span.end <= edit->span.start) {
            fprintf(stream, "insert \"%s\"\n", edit->replacement);
        } else if (edit->replacement[0] != '\0') {
            fprintf(stream, "replace with \"%s\"\n", edit->replacement);
        } else {
            fputs("remove\n", stream);
        }
    }
}

static void render_text(FILE *stream, Diagnostics *diagnostics, Diagnostic *diagnostic,
                        int nested) {
    const SourceFile *file = diag_resolve(diagnostics, diagnostic->span.start);
    const char *severity = diag_severity_name(diagnostic->severity);
    DiagLabel *label;
    Diagnostic *note;
    DiagFix *fix;
    int line = 0;
    long long presumed_line = 0;
    int column = 0;
    int located = file != NULL && diagnostic->span.start >= 0;

    if (nested) fputs("  ", stream);
    if (located) {
        const char *name = source_file_presumed_position(
            file, diagnostic->span.start - file->base, &presumed_line, &column);
        fprintf(stream, "%s(%lld,%d): %s: ", name, presumed_line, column, severity);
    } else {
        fprintf(stream, "ddc: %s: ", severity);
    }
    fputs(diagnostic->message, stream);
    fputc('\n', stream);
    if (located && !nested) {
        source_file_position(file, diagnostic->span.start - file->base, &line, &column);
        render_snippet(stream, file, diagnostic->span, line, column);
    }

    for (label = diagnostic->labels; label != NULL; label = label->next) {
        const SourceFile *label_file = diag_resolve(diagnostics, label->span.start);
        if (label_file != NULL && label->span.start >= 0) {
            const char *name = source_file_presumed_position(
                label_file, label->span.start - label_file->base, &presumed_line, &column);
            fprintf(stream, "  %s(%lld,%d): %s\n", name, presumed_line, column, label->message);
        } else {
            fprintf(stream, "  %s\n", label->message);
        }
    }
    for (note = diagnostic->notes; note != NULL; note = note->next) {
        render_text(stream, diagnostics, note, 1);
    }
    for (fix = diagnostic->fixes; fix != NULL; fix = fix->next) {
        render_fix_text(stream, diagnostics, fix);
    }
}

static void render_json_string(FILE *stream, const char *text) {
    fputc('"', stream);
    if (text != NULL) {
        for (; *text != '\0'; text += 1) {
            unsigned char c = (unsigned char)*text;
            switch (c) {
            case '"': fputs("\\\"", stream); break;
            case '\\': fputs("\\\\", stream); break;
            case '\n': fputs("\\n", stream); break;
            case '\r': fputs("\\r", stream); break;
            case '\t': fputs("\\t", stream); break;
            case '\b': fputs("\\b", stream); break;
            case '\f': fputs("\\f", stream); break;
            default:
                if (c < 0x20) {
                    fprintf(stream, "\\u%04x", (unsigned int)c);
                } else {
                    fputc((int)c, stream);
                }
                break;
            }
        }
    }
    fputc('"', stream);
}

/* Emits both line/column and byte offset so a consumer never has to recompute
   either. Omitted entirely when the diagnostic carries no location. */
static void render_json_position(FILE *stream, const SourceFile *file, const char *key,
                                 int offset, int presumed) {
    int line = 0;
    long long displayed_line;
    int column = 0;
    source_file_position(file, offset - file->base, &line, &column);
    displayed_line = line;
    if (presumed) {
        source_file_presumed_position(file, offset - file->base, &displayed_line, &column);
    }
    fprintf(stream, "\"%s\":{\"line\":%lld,\"column\":%d,\"offset\":%d}", key, displayed_line, column,
            offset - file->base);
}

static void render_json_span(FILE *stream, Diagnostics *diagnostics, DiagSpan span,
                             const char *message) {
    int end = span.end > span.start ? span.end : span.start;
    const SourceFile *file = diag_resolve(diagnostics, span.start);
    fputc('{', stream);
    if (file != NULL && span.start >= 0) {
        long long line;
        int column;
        const char *name = source_file_presumed_position(
            file, span.start - file->base, &line, &column);
        fputs("\"file\":", stream);
        render_json_string(stream, name);
        if (file->line_map_count > 0) {
            fputs(",\"physicalFile\":", stream);
            render_json_string(stream, file->name);
        }
        fputc(',', stream);
        render_json_position(stream, file, "start", span.start, 1);
        fputc(',', stream);
        render_json_position(stream, file, "end", end, 1);
        fputc(',', stream);
    }
    fputs("\"message\":", stream);
    render_json_string(stream, message);
    fputc('}', stream);
}

static void render_json_edit(FILE *stream, Diagnostics *diagnostics, const DiagEdit *edit) {
    int end = edit->span.end > edit->span.start ? edit->span.end : edit->span.start;
    const SourceFile *file = diag_resolve(diagnostics, edit->span.start);
    fputc('{', stream);
    if (file != NULL) {
        fputs("\"file\":", stream);
        render_json_string(stream, file->name);
        fputc(',', stream);
        render_json_position(stream, file, "start", edit->span.start, 0);
        fputc(',', stream);
        render_json_position(stream, file, "end", end, 0);
        fputc(',', stream);
    }
    fputs("\"replacement\":", stream);
    render_json_string(stream, edit->replacement);
    fputc('}', stream);
}

static void render_json_fix(FILE *stream, Diagnostics *diagnostics, const DiagFix *fix) {
    const DiagEdit *edit;
    int first = 1;
    fputs("{\"description\":", stream);
    render_json_string(stream, fix->description);
    fputs(",\"edits\":[", stream);
    for (edit = fix->edits; edit != NULL; edit = edit->next) {
        if (!first) fputc(',', stream);
        first = 0;
        render_json_edit(stream, diagnostics, edit);
    }
    fputs("]}", stream);
}

static void render_json(FILE *stream, Diagnostics *diagnostics, Diagnostic *diagnostic) {
    DiagLabel *label;
    Diagnostic *note;
    DiagFix *fix;
    int first;

    fputs("{\"code\":", stream);
    render_json_string(stream, diagnostic->code);
    fputs(",\"severity\":", stream);
    render_json_string(stream, diag_severity_name(diagnostic->severity));
    fputs(",\"group\":", stream);
    if (diagnostic->group != NULL) {
        render_json_string(stream, diagnostic->group);
    } else {
        fputs("null", stream);
    }

    fputs(",\"primary\":", stream);
    render_json_span(stream, diagnostics, diagnostic->span, diagnostic->message);

    fputs(",\"labels\":[", stream);
    first = 1;
    for (label = diagnostic->labels; label != NULL; label = label->next) {
        if (!first) fputc(',', stream);
        first = 0;
        render_json_span(stream, diagnostics, label->span, label->message);
    }
    fputs("],\"notes\":[", stream);
    first = 1;
    for (note = diagnostic->notes; note != NULL; note = note->next) {
        if (!first) fputc(',', stream);
        first = 0;
        render_json_span(stream, diagnostics, note->span, note->message);
    }
    fputs("],\"fixes\":[", stream);
    first = 1;
    for (fix = diagnostic->fixes; fix != NULL; fix = fix->next) {
        if (!first) fputc(',', stream);
        first = 0;
        render_json_fix(stream, diagnostics, fix);
    }
    fputs("]}\n", stream);
}

/* Located diagnostics sort by byte offset; unlocated ones sort last. Emission
   order breaks ties so the ordering is total and reproducible. */
static int compare_diagnostics(const void *left, const void *right) {
    const Diagnostic *a = *(const Diagnostic *const *)left;
    const Diagnostic *b = *(const Diagnostic *const *)right;
    int a_key = a->span.start < 0 ? INT_MAX : a->span.start;
    int b_key = b->span.start < 0 ? INT_MAX : b->span.start;
    if (a_key != b_key) return a_key < b_key ? -1 : 1;
    if (a->sequence != b->sequence) return a->sequence < b->sequence ? -1 : 1;
    return 0;
}

void diag_flush(Diagnostics *diagnostics, FILE *stream) {
    Diagnostic **ordered;
    Diagnostic *diagnostic;
    int index = 0;

    if (diagnostics->count == 0) return;
    ordered = (Diagnostic **)xmalloc((size_t)diagnostics->count * sizeof(Diagnostic *));
    for (diagnostic = diagnostics->first; diagnostic != NULL; diagnostic = diagnostic->next) {
        ordered[index] = diagnostic;
        index += 1;
    }
    qsort(ordered, (size_t)diagnostics->count, sizeof(Diagnostic *), compare_diagnostics);
    for (index = 0; index < diagnostics->count; index += 1) {
        if (diagnostics->format == DIAG_FORMAT_JSON) {
            render_json(stream, diagnostics, ordered[index]);
        } else {
            render_text(stream, diagnostics, ordered[index], 0);
        }
    }
    free(ordered);
    fflush(stream);
    clear_diagnostics(diagnostics);
}
