#include "lex.h"
#include "parse.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int conformance_checks_run;
static int conformance_checks_failed;

static void check_parse(const char *source, LangStandard standard, int expected,
                        const char *description) {
    Arena arena;
    SourceFile file;
    Diagnostics diagnostics;
    TokenStream tokens;
    TranslationUnit unit;
    LangOptions options;
    size_t length = strlen(source);
    char *copy = (char *)xmalloc(length + 1);
    int parsed;
    memcpy(copy, source, length + 1);
    arena_init(&arena);
    lang_options_defaults(&options);
    options.standard = standard;
    source_file_init(&file, "parameters.c", copy, length);
    diag_init(&diagnostics, &file);
    memset(&tokens, 0, sizeof(tokens));
    memset(&unit, 0, sizeof(unit));
    parsed = lex_file(&file, &diagnostics, &arena, &options, &tokens);
    if (parsed) parsed = parse_translation_unit(&tokens, &diagnostics, &arena, &options, &unit);
    conformance_checks_run += 1;
    if ((parsed && diagnostics.error_count == 0) != expected ||
        (!expected && diagnostics.error_count == 0)) {
        conformance_checks_failed += 1;
        printf("FAIL conformance: %s\n", description);
        diag_flush(&diagnostics, stderr);
    }
    free(tokens.tokens);
    diag_free(&diagnostics);
    source_file_free(&file);
    arena_free(&arena);
}

int run_conformance_tests(void) {
    conformance_checks_run = 0;
    conformance_checks_failed = 0;
    check_parse("int f(int, double, int *);", LANG_C11, 1,
                "unnamed prototype parameters in C11");
    check_parse("int f(int, double, int *);", LANG_C17, 1,
                "unnamed prototype parameters in C17");
    check_parse("int f(int, double, int *);", LANG_C23, 1,
                "unnamed prototype parameters in C23");
    check_parse("int f(int, int value) { return value; }", LANG_C23, 1,
                "unnamed definition parameter in C23");
    check_parse("int f(int (*)(int), int value) { return value; }", LANG_C23, 1,
                "unnamed function-pointer definition parameter");
    check_parse("int f(int [], int value) { return value; }", LANG_C23, 1,
                "unnamed array definition parameter");
    check_parse("int f(int, int); int f(int, int value) { return value; }", LANG_C23, 1,
                "prototype followed by an unnamed-parameter definition");
    check_parse("int f(a, b) int a; int b; { return a + b; }", LANG_C23, 0,
                "K&R declaration-list definition is rejected");
    check_parse("int f(a) { return a; }", LANG_C23, 0,
                "K&R identifier-list definition is rejected");
    check_parse("f(a) int a; { return a; }", LANG_C23, 0,
                "K&R implicit-int definition is rejected");
    printf("conformance: %d checks, %d failed\n",
           conformance_checks_run, conformance_checks_failed);
    return conformance_checks_failed;
}
