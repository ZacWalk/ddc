/* Compilation driver: runs the front end, the optimiser and the backend, then
   hands the generated assembly to ml64 and link. */
#include "driver.h"

#include "ddc_config.h"
#include "diag.h"
#include "ir.h"
#include "lex.h"
#include "lower.h"
#include "opt.h"
#include "parse.h"
#include "util.h"
#include "x64.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void driver_defaults(DriverOptions *options) {
    memset(options, 0, sizeof(*options));
    options->stage = STAGE_EXECUTABLE;
    options->optimisation = 2;
}

/* Replaces the extension of `path`, or appends one when there is none. */
static char *with_extension(const char *path, const char *extension) {
    size_t length = strlen(path);
    size_t cut = length;
    size_t index;
    char *result;
    for (index = length; index > 0; index -= 1) {
        char c = path[index - 1];
        if (c == '/' || c == '\\') break;
        if (c == '.') {
            cut = index - 1;
            break;
        }
    }
    result = (char *)xmalloc(cut + strlen(extension) + 1);
    memcpy(result, path, cut);
    memcpy(result + cut, extension, strlen(extension) + 1);
    return result;
}

/* Duplicates a NUL terminated string with malloc. */
static char *duplicate(const char *text) {
    size_t length = strlen(text);
    char *copy = (char *)xmalloc(length + 1);
    memcpy(copy, text, length + 1);
    return copy;
}

/* Runs a command through the shell. Windows needs the whole command wrapped in
   an extra pair of quotes when the program path itself is quoted. */
static int run_command(const char *command, int verbose) {
    StrBuf wrapped;
    int status;
    sb_init(&wrapped);
#ifdef _WIN32
    sb_add(&wrapped, "\"");
    sb_add(&wrapped, command);
    sb_add(&wrapped, "\"");
#else
    sb_add(&wrapped, command);
#endif
    if (verbose) fprintf(stderr, "ddc: %s\n", command);
    status = system(wrapped.data != NULL ? wrapped.data : "");
    sb_free(&wrapped);
    return status;
}

static void append_quoted(StrBuf *buffer, const char *text) {
    sb_add(buffer, "\"");
    sb_add(buffer, text);
    sb_add(buffer, "\"");
}

static int assemble(const char *assembly_path, const char *object_path, int verbose) {
    StrBuf command;
    int status;
    sb_init(&command);
    append_quoted(&command, DDC_ML64_PATH[0] != '\0' ? DDC_ML64_PATH : "ml64.exe");
    sb_add(&command, " /nologo /c /Fo");
    append_quoted(&command, object_path);
    sb_add(&command, " ");
    append_quoted(&command, assembly_path);
    sb_add(&command, " >nul");
    status = run_command(command.data, verbose);
    sb_free(&command);
    return status;
}

static int link_executable(const char *object_path, const char *executable_path, int verbose) {
    StrBuf command;
    int status;
    const char *libs = DDC_LIB_PATHS;
    sb_init(&command);
    append_quoted(&command, DDC_LINK_PATH[0] != '\0' ? DDC_LINK_PATH : "link.exe");
    sb_add(&command, " /nologo /subsystem:console /defaultlib:libcmt /defaultlib:libucrt");
    sb_add(&command, " /defaultlib:libvcruntime /defaultlib:kernel32 /defaultlib:legacy_stdio_definitions");
    sb_add(&command, " /out:");
    append_quoted(&command, executable_path);
    sb_add(&command, " ");
    append_quoted(&command, object_path);

    /* Library search paths recorded by CMake, separated by ';'. */
    while (libs != NULL && *libs != '\0') {
        const char *separator = strchr(libs, ';');
        size_t length = separator != NULL ? (size_t)(separator - libs) : strlen(libs);
        if (length > 0) {
            char *entry = (char *)xmalloc(length + 1);
            memcpy(entry, libs, length);
            entry[length] = '\0';
            sb_add(&command, " /LIBPATH:");
            append_quoted(&command, entry);
            free(entry);
        }
        libs = separator != NULL ? separator + 1 : NULL;
    }
    status = run_command(command.data, verbose);
    sb_free(&command);
    return status;
}

int driver_run(const DriverOptions *options) {
    Arena arena;
    SourceFile file;
    Diagnostics diagnostics;
    TokenStream tokens;
    TranslationUnit unit;
    IrModule module;
    StrBuf assembly;
    char *text;
    char *assembly_path = NULL;
    char *object_path = NULL;
    char *executable_path = NULL;
    size_t length = 0;
    int status = 0;

    text = read_entire_file(options->input, &length);
    if (text == NULL) {
        fprintf(stderr, "ddc: cannot open '%s'\n", options->input);
        return 2;
    }

    arena_init(&arena);
    source_file_init(&file, options->input, text, length);
    diag_init(&diagnostics, &file);
    memset(&unit, 0, sizeof(unit));
    sb_init(&assembly);

    if (!lex_file(&file, &diagnostics, &arena, &tokens)) {
        status = 1;
        goto cleanup;
    }
    if (!parse_translation_unit(&tokens, &diagnostics, &arena, &unit)) {
        status = 1;
        goto cleanup;
    }
    if (options->emit_ast) {
        Obj *object;
        for (object = unit.globals; object != NULL; object = object->next) {
            if (object->is_string_literal) continue;
            printf("%s %s : %s%s\n", object->kind == OBJ_FUNCTION ? "function" : "object",
                   object->name != NULL ? object->name : "<anonymous>",
                   type_to_string(&arena, object->type), object->is_definition ? " (defined)" : "");
        }
    }

    if (!lower_translation_unit(&unit, &diagnostics, &arena, &module)) {
        status = 1;
        goto cleanup;
    }

    {
        OptOptions optimisation;
        OptStats statistics;
        opt_defaults(&optimisation, options->optimisation);
        memset(&statistics, 0, sizeof(statistics));
        opt_module(&module, &optimisation, &statistics);
        if (options->show_optimiser_stats && optimisation.level > 0) {
            printf("optimiser: %d function(s), %d e-graph nodes in %d class(es), %d saturation "
                   "round(s), %d fully saturated\n",
                   statistics.functions, statistics.egraph_nodes, statistics.egraph_classes,
                   statistics.iterations, statistics.saturated);
            printf("optimiser: instructions %d -> %d, modelled cost %lld -> %lld\n",
                   statistics.instructions_before, statistics.instructions_after,
                   statistics.cost_before, statistics.cost_after);
        }
    }

    if (options->emit_ir) {
        StrBuf dump;
        sb_init(&dump);
        ir_print_module(&module, &dump);
        if (dump.data != NULL) fputs(dump.data, stdout);
        sb_free(&dump);
        goto cleanup;
    }

    if (!x64_generate(&module, &unit, &diagnostics, &assembly)) {
        status = 1;
        goto cleanup;
    }

    if (options->stage == STAGE_ASSEMBLY) {
        assembly_path = options->output != NULL ? duplicate(options->output)
                                                : with_extension(options->input, ".asm");
    } else {
        assembly_path = with_extension(options->input, ".ddc.asm");
    }
    if (!write_entire_file(assembly_path, assembly.data != NULL ? assembly.data : "", assembly.count)) {
        fprintf(stderr, "ddc: cannot write '%s'\n", assembly_path);
        status = 2;
        goto cleanup;
    }
    if (options->stage == STAGE_ASSEMBLY) goto cleanup;

    object_path = options->stage == STAGE_OBJECT && options->output != NULL
                      ? duplicate(options->output)
                      : with_extension(options->input, ".obj");
    if (assemble(assembly_path, object_path, options->verbose) != 0) {
        fprintf(stderr, "ddc: assembler failed on '%s'\n", assembly_path);
        status = 3;
        goto cleanup;
    }
    if (options->stage == STAGE_OBJECT) goto cleanup;

    executable_path = options->output != NULL ? duplicate(options->output)
                                              : with_extension(options->input, ".exe");
    if (link_executable(object_path, executable_path, options->verbose) != 0) {
        fprintf(stderr, "ddc: linker failed\n");
        status = 4;
        goto cleanup;
    }

cleanup:
    if (!options->keep_temporaries && options->stage != STAGE_ASSEMBLY && assembly_path != NULL) {
        remove(assembly_path);
    }
    if (!options->keep_temporaries && options->stage == STAGE_EXECUTABLE && object_path != NULL) {
        remove(object_path);
    }
    free(assembly_path);
    free(object_path);
    free(executable_path);
    sb_free(&assembly);
    free(tokens.tokens);
    source_file_free(&file);
    arena_free(&arena);
    return status;
}
