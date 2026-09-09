/* ddc command line entry point. */
#include "ddc_config.h"
#include "driver.h"
#include "util.h"

#include <stdio.h>
#include <string.h>

static void print_usage(void) {
    printf("Usage: ddc [options] file.c\n");
    printf("\n");
    printf("Options:\n");
    printf("  -o FILE          write the final output to FILE\n");
    printf("  -S               stop after generating assembly\n");
    printf("  -c               stop after producing an object file\n");
    printf("  -O0              disable the optimiser\n");
    printf("  -O1 -O2          run equality saturation (default -O2)\n");
    printf("  -O3              as -O2 with a larger e-graph and saturation budget\n");
    printf("  --emit-ast       list the parsed declarations\n");
    printf("  --emit-ir        print the SSA intermediate representation and stop\n");
    printf("  --opt-stats      report e-graph size, saturation and modelled cost\n");
    printf("  --save-temps     keep intermediate .asm and .obj files\n");
    printf("  -v               echo the assembler and linker command lines\n");
    printf("  --version        print the version and exit\n");
    printf("  --help           print this message\n");
}

int main(int argc, char **argv) {
    DriverOptions options;
    int index;

    driver_defaults(&options);
    for (index = 1; index < argc; index += 1) {
        const char *argument = argv[index];
        if (strcmp(argument, "--help") == 0) {
            print_usage();
            return 0;
        }
        if (strcmp(argument, "--version") == 0) {
            printf("ddc %s\n", DDC_VERSION);
            return 0;
        }
        if (strcmp(argument, "--emit-ast") == 0) {
            options.emit_ast = 1;
            continue;
        }
        if (strcmp(argument, "--emit-ir") == 0) {
            options.emit_ir = 1;
            continue;
        }
        if (strcmp(argument, "--opt-stats") == 0) {
            options.show_optimiser_stats = 1;
            continue;
        }
        if (strcmp(argument, "--save-temps") == 0) {
            options.keep_temporaries = 1;
            continue;
        }
        if (strcmp(argument, "-v") == 0) {
            options.verbose = 1;
            continue;
        }
        if (strcmp(argument, "-S") == 0) {
            options.stage = STAGE_ASSEMBLY;
            continue;
        }
        if (strcmp(argument, "-c") == 0) {
            options.stage = STAGE_OBJECT;
            continue;
        }
        if (strcmp(argument, "-o") == 0 && index + 1 < argc) {
            index += 1;
            options.output = argv[index];
            continue;
        }
        if (argument[0] == '-' && argument[1] == 'O' && argument[2] != '\0') {
            options.optimisation = argument[2] - '0';
            continue;
        }
        if (argument[0] == '-') {
            fprintf(stderr, "ddc: unknown option '%s'\n", argument);
            return 2;
        }
        options.input = argument;
    }

    if (options.input == NULL) {
        print_usage();
        return 2;
    }
    return driver_run(&options);
}
