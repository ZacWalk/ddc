#ifndef DDC_DRIVER_H
#define DDC_DRIVER_H

typedef enum {
    STAGE_ASSEMBLY = 0, /* stop after writing .asm */
    STAGE_OBJECT,       /* stop after ml64 produces .obj */
    STAGE_EXECUTABLE    /* link into an executable */
} DriverStage;

typedef struct {
    const char *input;
    const char *output;
    DriverStage stage;
    int optimisation;
    int emit_ast;
    int emit_ir;
    int keep_temporaries;
    int verbose;
    int show_optimiser_stats;
} DriverOptions;

void driver_defaults(DriverOptions *options);
/* Runs the whole pipeline. Returns a process exit status. */
int driver_run(const DriverOptions *options);

#endif
