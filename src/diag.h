/* Source buffers and diagnostic reporting. */
#ifndef DDC_DIAG_H
#define DDC_DIAG_H

#include "util.h"

typedef struct {
    char *name;
    char *text;
    size_t length;
    IntVec line_starts;
} SourceFile;

typedef struct {
    SourceFile *file;
    int error_count;
    int warning_count;
    int max_errors;
} Diagnostics;

void source_file_init(SourceFile *file, const char *name, char *owned_text, size_t length);
void source_file_free(SourceFile *file);
void source_file_position(const SourceFile *file, int offset, int *line_out, int *column_out);

void diag_init(Diagnostics *diagnostics, SourceFile *file);
void diag_error(Diagnostics *diagnostics, int offset, const char *format, ...);
void diag_warning(Diagnostics *diagnostics, int offset, const char *format, ...);
void diag_note(Diagnostics *diagnostics, int offset, const char *format, ...);

#endif
