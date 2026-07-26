#ifndef DDC_DRIVER_H
#define DDC_DRIVER_H

#include "lex.h"

typedef enum {
    STAGE_ASSEMBLY = 0, /* stop after writing .asm */
    STAGE_OBJECT,       /* stop after producing .obj */
    STAGE_EXECUTABLE    /* link into an executable */
} DriverStage;

typedef struct {
    const char *input; /* single-input API, used when input_count is zero */
    const char **inputs;
    int input_count;
    const char *output;
    DriverStage stage;
    int optimisation;
    int emit_ast;
    int emit_ir;
    int keep_temporaries;
    int verbose;
    int show_optimiser_stats;
    int direct_coff;
    int diagnostics_json;
    const char **warning_options;
    int warning_option_count;
    int suppress_warnings;
    LangOptions language;
    const char **include_paths;
    int include_path_count;
} DriverOptions;

void driver_defaults(DriverOptions *options);
/* Runs the whole pipeline. Returns a process exit status. */
int driver_run(const DriverOptions *options);

#endif
