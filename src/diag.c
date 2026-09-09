#include "diag.h"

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
    intvec_init(&file->line_starts);
    intvec_push(&file->line_starts, 0);
    for (index = 0; index < length; index += 1) {
        if (owned_text[index] == '\n') intvec_push(&file->line_starts, (int)index + 1);
    }
}

void source_file_free(SourceFile *file) {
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

void diag_init(Diagnostics *diagnostics, SourceFile *file) {
    diagnostics->file = file;
    diagnostics->error_count = 0;
    diagnostics->warning_count = 0;
    diagnostics->max_errors = 25;
}

/* Prints the offending source line with a caret under the reported column. */
static void print_snippet(const SourceFile *file, int line, int column) {
    int start;
    int end;
    int index;
    if (file == NULL || line <= 0 || line > file->line_starts.count) return;
    start = file->line_starts.data[line - 1];
    end = line < file->line_starts.count ? file->line_starts.data[line] : (int)file->length;
    while (end > start && (file->text[end - 1] == '\n' || file->text[end - 1] == '\r')) end -= 1;
    fprintf(stderr, "  %.*s\n  ", end - start, file->text + start);
    for (index = 1; index < column; index += 1) {
        fputc(file->text[start + index - 1] == '\t' ? '\t' : ' ', stderr);
    }
    fprintf(stderr, "^\n");
}

static void emit(Diagnostics *diagnostics, const char *label, int offset, const char *format,
                 va_list arguments) {
    int line = 0;
    int column = 0;
    if (diagnostics->file != NULL && offset >= 0) {
        source_file_position(diagnostics->file, offset, &line, &column);
        fprintf(stderr, "%s(%d,%d): %s: ", diagnostics->file->name, line, column, label);
    } else {
        fprintf(stderr, "ddc: %s: ", label);
    }
    vfprintf(stderr, format, arguments);
    fprintf(stderr, "\n");
    if (diagnostics->file != NULL && offset >= 0) print_snippet(diagnostics->file, line, column);
}

void diag_error(Diagnostics *diagnostics, int offset, const char *format, ...) {
    va_list arguments;
    if (diagnostics->error_count >= diagnostics->max_errors) {
        if (diagnostics->error_count == diagnostics->max_errors) {
            fprintf(stderr, "ddc: error: too many errors, stopping\n");
            diagnostics->error_count += 1;
        }
        return;
    }
    va_start(arguments, format);
    emit(diagnostics, "error", offset, format, arguments);
    va_end(arguments);
    diagnostics->error_count += 1;
}

void diag_warning(Diagnostics *diagnostics, int offset, const char *format, ...) {
    va_list arguments;
    va_start(arguments, format);
    emit(diagnostics, "warning", offset, format, arguments);
    va_end(arguments);
    diagnostics->warning_count += 1;
}

void diag_note(Diagnostics *diagnostics, int offset, const char *format, ...) {
    va_list arguments;
    va_start(arguments, format);
    emit(diagnostics, "note", offset, format, arguments);
    va_end(arguments);
}
