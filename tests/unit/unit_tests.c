/* Unit tests for the compiler's internal components. Each check reports through
   a tiny harness so failures print a useful location. */
#include "egraph.h"
#include "lex.h"
#include "lower.h"
#include "opt.h"
#include "parse.h"
#include "type.h"
#include "util.h"

#include <stdio.h>
#include <string.h>

static int checks_run = 0;
static int checks_failed = 0;

static void check(int condition, const char *what, const char *file, int line) {
    checks_run += 1;
    if (!condition) {
        checks_failed += 1;
        printf("FAIL %s (%s:%d)\n", what, file, line);
    }
}

#define CHECK(expression) check((expression) ? 1 : 0, #expression, __FILE__, __LINE__)

typedef struct {
    Arena arena;
    SourceFile file;
    Diagnostics diagnostics;
    TokenStream tokens;
    TranslationUnit unit;
} Fixture;

static void fixture_init(Fixture *fixture, const char *source) {
    size_t length = strlen(source);
    char *copy = (char *)xmalloc(length + 1);
    memcpy(copy, source, length + 1);
    arena_init(&fixture->arena);
    source_file_init(&fixture->file, "test.c", copy, length);
    diag_init(&fixture->diagnostics, &fixture->file);
    memset(&fixture->unit, 0, sizeof(fixture->unit));
    lex_file(&fixture->file, &fixture->diagnostics, &fixture->arena, &fixture->tokens);
}

static void fixture_free(Fixture *fixture) {
    free(fixture->tokens.tokens);
    source_file_free(&fixture->file);
    arena_free(&fixture->arena);
}

static void test_lexer_basics(void) {
    Fixture fixture;
    fixture_init(&fixture, "int main(void) { return 0x2A + 010 - 'a'; }");
    CHECK(fixture.diagnostics.error_count == 0);
    CHECK(fixture.tokens.tokens[0].kind == T_KW_INT);
    CHECK(fixture.tokens.tokens[1].kind == T_IDENT);
    CHECK(strcmp(fixture.tokens.tokens[1].text, "main") == 0);
    CHECK(fixture.tokens.tokens[6].kind == T_KW_RETURN);
    CHECK(fixture.tokens.tokens[7].kind == T_INT_LIT);
    CHECK(fixture.tokens.tokens[7].value == 42);
    CHECK(fixture.tokens.tokens[9].value == 8);
    CHECK(fixture.tokens.tokens[11].kind == T_CHAR_LIT);
    CHECK(fixture.tokens.tokens[11].value == 'a');
    fixture_free(&fixture);
}

static void test_lexer_strings_and_comments(void) {
    Fixture fixture;
    fixture_init(&fixture, "/* c */ \"a\\nb\" // line\n\"x\"");
    CHECK(fixture.diagnostics.error_count == 0);
    CHECK(fixture.tokens.tokens[0].kind == T_STR_LIT);
    CHECK(fixture.tokens.tokens[0].string_length == 3);
    CHECK(fixture.tokens.tokens[0].string_data[1] == '\n');
    CHECK(fixture.tokens.tokens[1].kind == T_STR_LIT);
    CHECK(fixture.tokens.tokens[2].kind == T_EOF);
    fixture_free(&fixture);
}

static void test_lexer_punctuators(void) {
    Fixture fixture;
    fixture_init(&fixture, "<<= >>= ... -> ++ -- << >> <= >= == != && ||");
    CHECK(fixture.tokens.tokens[0].kind == T_SHL_ASSIGN);
    CHECK(fixture.tokens.tokens[1].kind == T_SHR_ASSIGN);
    CHECK(fixture.tokens.tokens[2].kind == T_ELLIPSIS);
    CHECK(fixture.tokens.tokens[3].kind == T_ARROW);
    CHECK(fixture.tokens.tokens[4].kind == T_INC);
    CHECK(fixture.tokens.tokens[5].kind == T_DEC);
    CHECK(fixture.tokens.tokens[6].kind == T_SHL);
    CHECK(fixture.tokens.tokens[7].kind == T_SHR);
    CHECK(fixture.tokens.tokens[8].kind == T_LE);
    CHECK(fixture.tokens.tokens[9].kind == T_GE);
    CHECK(fixture.tokens.tokens[10].kind == T_EQ);
    CHECK(fixture.tokens.tokens[11].kind == T_NE);
    CHECK(fixture.tokens.tokens[12].kind == T_ANDAND);
    CHECK(fixture.tokens.tokens[13].kind == T_OROR);
    fixture_free(&fixture);
}

static Obj *find_object(TranslationUnit *unit, const char *name) {
    Obj *object;
    for (object = unit->globals; object != NULL; object = object->next) {
        if (object->name != NULL && strcmp(object->name, name) == 0) return object;
    }
    return NULL;
}

static void test_parse_function(void) {
    Fixture fixture;
    Obj *function;
    fixture_init(&fixture, "int add(int a, int b) { return a + b; }");
    parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.unit);
    CHECK(fixture.diagnostics.error_count == 0);
    function = find_object(&fixture.unit, "add");
    CHECK(function != NULL);
    if (function != NULL) {
        CHECK(function->kind == OBJ_FUNCTION);
        CHECK(function->is_definition == 1);
        CHECK(function->type->kind == TY_FUNC);
        CHECK(function->type->param_count == 2);
        CHECK(function->local_count == 2);
        CHECK(function->body != NULL && function->body->kind == ND_BLOCK);
    }
    fixture_free(&fixture);
}

static void test_type_layout(void) {
    Fixture fixture;
    Obj *object;
    fixture_init(&fixture,
                 "struct Point { char tag; int x; int y; };\n"
                 "struct Point origin;\n"
                 "union Small { int a; char b[7]; };\n"
                 "union Small small;\n");
    parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.unit);
    CHECK(fixture.diagnostics.error_count == 0);
    object = find_object(&fixture.unit, "origin");
    CHECK(object != NULL);
    if (object != NULL) {
        CHECK(object->type->size == 12);
        CHECK(object->type->align == 4);
        CHECK(type_find_member(object->type, "x")->offset == 4);
        CHECK(type_find_member(object->type, "y")->offset == 8);
    }
    object = find_object(&fixture.unit, "small");
    CHECK(object != NULL);
    if (object != NULL) {
        CHECK(object->type->size == 8);
        CHECK(object->type->align == 4);
    }
    fixture_free(&fixture);
}

static void test_pointer_arithmetic_scaling(void) {
    Fixture fixture;
    Obj *function;
    Node *statement;
    fixture_init(&fixture, "int at(int *p, int i) { return p[i]; }");
    parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.unit);
    CHECK(fixture.diagnostics.error_count == 0);
    function = find_object(&fixture.unit, "at");
    CHECK(function != NULL);
    if (function != NULL) {
        statement = function->body->body;
        CHECK(statement != NULL && statement->kind == ND_RETURN);
        /* return *(p + i*4) */
        CHECK(statement->lhs->kind == ND_DEREF);
        CHECK(statement->lhs->lhs->kind == ND_ADD);
        CHECK(statement->lhs->lhs->rhs->kind == ND_MUL);
        CHECK(statement->lhs->lhs->rhs->rhs->kind == ND_NUM);
        CHECK(statement->lhs->lhs->rhs->rhs->int_value == 4);
    }
    fixture_free(&fixture);
}

static void test_global_initialiser_image(void) {
    Fixture fixture;
    Obj *object;
    fixture_init(&fixture, "int table[4] = {1, 2, 3, 4};\nchar text[8] = \"hi\";\n");
    parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.unit);
    CHECK(fixture.diagnostics.error_count == 0);
    object = find_object(&fixture.unit, "table");
    CHECK(object != NULL);
    if (object != NULL) {
        CHECK(object->init_size == 16);
        CHECK(object->init_bytes[0] == 1);
        CHECK(object->init_bytes[4] == 2);
        CHECK(object->init_bytes[8] == 3);
        CHECK(object->init_bytes[12] == 4);
    }
    object = find_object(&fixture.unit, "text");
    CHECK(object != NULL);
    if (object != NULL) {
        CHECK(object->init_size == 8);
        CHECK(object->init_bytes[0] == 'h');
        CHECK(object->init_bytes[1] == 'i');
        CHECK(object->init_bytes[2] == '\0');
    }
    fixture_free(&fixture);
}

static void test_typedef_and_enum(void) {
    Fixture fixture;
    Obj *object;
    fixture_init(&fixture,
                 "typedef unsigned long long u64;\n"
                 "enum Colour { Red, Green = 4, Blue };\n"
                 "u64 mask;\n"
                 "int blue = Blue;\n");
    parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.unit);
    CHECK(fixture.diagnostics.error_count == 0);
    object = find_object(&fixture.unit, "mask");
    CHECK(object != NULL && object->type->kind == TY_ULLONG);
    object = find_object(&fixture.unit, "blue");
    CHECK(object != NULL && object->init_bytes[0] == 5);
    fixture_free(&fixture);
}

static void test_declarator_shapes(void) {
    Fixture fixture;
    Obj *object;
    fixture_init(&fixture,
                 "int (*callback)(int, char *);\n"
                 "char *names[3];\n"
                 "int matrix[2][3];\n");
    parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.unit);
    CHECK(fixture.diagnostics.error_count == 0);
    object = find_object(&fixture.unit, "callback");
    CHECK(object != NULL);
    if (object != NULL) {
        CHECK(object->type->kind == TY_PTR);
        CHECK(object->type->base->kind == TY_FUNC);
        CHECK(object->type->base->param_count == 2);
    }
    object = find_object(&fixture.unit, "names");
    CHECK(object != NULL && object->type->kind == TY_ARRAY && object->type->size == 24);
    object = find_object(&fixture.unit, "matrix");
    CHECK(object != NULL && object->type->size == 24);
    if (object != NULL) CHECK(object->type->base->size == 12);
    fixture_free(&fixture);
}

static void test_egraph_congruence(void) {
    EGraph graph;
    int x;
    int y;
    int left;
    int right;
    egraph_init(&graph, 10000);

    x = egraph_add(&graph, IR_ARG, IRT_I32, NULL, 0, 0, NULL);
    y = egraph_add(&graph, IR_ARG, IRT_I32, NULL, 0, 1, NULL);
    {
        int children[2];
        children[0] = x;
        children[1] = y;
        left = egraph_add(&graph, IR_ADD, IRT_I32, children, 2, 0, NULL);
        /* The same expression must hash-cons to the same class. */
        CHECK(egraph_add(&graph, IR_ADD, IRT_I32, children, 2, 0, NULL) == left);
        children[0] = y;
        children[1] = x;
        right = egraph_add(&graph, IR_ADD, IRT_I32, children, 2, 0, NULL);
    }
    CHECK(egraph_find(&graph, left) != egraph_find(&graph, right));

    /* After merging x and y the two sums become congruent. */
    egraph_union(&graph, x, y);
    egraph_rebuild(&graph);
    CHECK(egraph_find(&graph, left) == egraph_find(&graph, right));
    egraph_free(&graph);
}

static void test_egraph_constant_folding(void) {
    EGraph graph;
    int three;
    int four;
    int sum;
    long long value = 0;
    egraph_init(&graph, 10000);
    three = egraph_add_constant(&graph, IRT_I32, 3);
    four = egraph_add_constant(&graph, IRT_I32, 4);
    {
        int children[2];
        children[0] = three;
        children[1] = four;
        sum = egraph_add(&graph, IR_MUL, IRT_I32, children, 2, 0, NULL);
    }
    egraph_rebuild(&graph);
    CHECK(egraph_class_is_constant(&graph, sum, &value));
    CHECK(value == 12);

    /* Constants are canonically sign extended from their own width. */
    CHECK(egraph_add_constant(&graph, IRT_I32, 4294967295LL) ==
          egraph_add_constant(&graph, IRT_I32, -1));
    egraph_free(&graph);
}

/* Compiles a snippet all the way to optimised IR and counts operations. */
typedef struct {
    Fixture fixture;
    IrModule module;
    OptStats stats;
} Pipeline;

static IrFunc *pipeline_run(Pipeline *pipeline, const char *source, int level) {
    OptOptions options;
    fixture_init(&pipeline->fixture, source);
    parse_translation_unit(&pipeline->fixture.tokens, &pipeline->fixture.diagnostics,
                           &pipeline->fixture.arena, &pipeline->fixture.unit);
    lower_translation_unit(&pipeline->fixture.unit, &pipeline->fixture.diagnostics,
                           &pipeline->fixture.arena, &pipeline->module);
    opt_defaults(&options, level);
    memset(&pipeline->stats, 0, sizeof(pipeline->stats));
    opt_module(&pipeline->module, &options, &pipeline->stats);
    return pipeline->module.functions;
}

static int count_op(IrFunc *function, IrOp op) {
    int total = 0;
    int index;
    for (index = 0; index < function->rpo.count; index += 1) {
        int block = function->rpo.data[index];
        int cursor;
        for (cursor = 0; cursor < function->blocks[block].instructions.count; cursor += 1) {
            int id = function->blocks[block].instructions.data[cursor];
            if (function->insts[id].op == op) total += 1;
        }
    }
    return total;
}

static void test_strength_reduction(void) {
    Pipeline pipeline;
    IrFunc *function = pipeline_run(&pipeline, "int f(int x) { return x * 8; }", 2);
    CHECK(function != NULL);
    if (function != NULL) {
        CHECK(count_op(function, IR_MUL) == 0);
        CHECK(count_op(function, IR_SHL) == 1);
    }
    fixture_free(&pipeline.fixture);
}

static void test_algebraic_identities(void) {
    Pipeline pipeline;
    IrFunc *function =
        pipeline_run(&pipeline, "int f(int x, int y) { return (x + y) - y + x * 0 + x * 1; }", 2);
    CHECK(function != NULL);
    if (function != NULL) {
        /* Everything collapses to x + x, which becomes a single shift or add. */
        CHECK(count_op(function, IR_MUL) == 0);
        CHECK(count_op(function, IR_SUB) == 0);
    }
    fixture_free(&pipeline.fixture);
}

static void test_constant_propagation(void) {
    Pipeline pipeline;
    IrFunc *function =
        pipeline_run(&pipeline, "int f(void) { int a = 6; int b = 7; return a * b + 100 / 4; }", 2);
    CHECK(function != NULL);
    if (function != NULL) {
        CHECK(count_op(function, IR_MUL) == 0);
        CHECK(count_op(function, IR_SDIV) == 0);
        CHECK(count_op(function, IR_ADD) == 0);
    }
    fixture_free(&pipeline.fixture);
}

static void test_loop_invariant_hoisting(void) {
    Pipeline pipeline;
    IrFunc *function = pipeline_run(&pipeline,
                                    "int f(int n, int a, int b) {\n"
                                    "  int total = 0;\n"
                                    "  int i;\n"
                                    "  for (i = 0; i < n; i = i + 1) total = total + a * b;\n"
                                    "  return total;\n"
                                    "}",
                                    2);
    CHECK(function != NULL);
    if (function != NULL) {
        /* a * b does not change inside the loop, so global code motion must
           place its single evaluation outside every loop. */
        int index;
        int inside = 0;
        for (index = 0; index < function->rpo.count; index += 1) {
            int block = function->rpo.data[index];
            int cursor;
            if (function->blocks[block].loop_depth == 0) continue;
            for (cursor = 0; cursor < function->blocks[block].instructions.count; cursor += 1) {
                int id = function->blocks[block].instructions.data[cursor];
                if (function->insts[id].op == IR_MUL) inside += 1;
            }
        }
        CHECK(count_op(function, IR_MUL) == 1);
        CHECK(inside == 0);
    }
    fixture_free(&pipeline.fixture);
}

static void test_optimiser_reduces_cost(void) {
    Pipeline pipeline;
    IrFunc *function = pipeline_run(
        &pipeline, "int f(int x) { return x * 8 + x * 0 + (x + x) - x + x / 1; }", 2);
    CHECK(function != NULL);
    CHECK(pipeline.stats.cost_after < pipeline.stats.cost_before);
    CHECK(pipeline.stats.instructions_after <= pipeline.stats.instructions_before);
    fixture_free(&pipeline.fixture);
}

int main(void) {
    test_lexer_basics();
    test_lexer_strings_and_comments();
    test_lexer_punctuators();
    test_parse_function();
    test_type_layout();
    test_pointer_arithmetic_scaling();
    test_global_initialiser_image();
    test_typedef_and_enum();
    test_declarator_shapes();
    test_egraph_congruence();
    test_egraph_constant_folding();
    test_strength_reduction();
    test_algebraic_identities();
    test_constant_propagation();
    test_loop_invariant_hoisting();
    test_optimiser_reduces_cost();

    printf("%d checks, %d failures\n", checks_run, checks_failed);
    return checks_failed == 0 ? 0 : 1;
}
