/* Unit tests for the compiler's internal components. */
#include "../dd_test.h"
#include "egraph.h"
#include "lex.h"
#include "lower.h"
#include "opt.h"
#include "parse.h"
#include "pp.h"
#include "type.h"
#include "util.h"
#include "x64.h"

#include <stdio.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <unistd.h>
#endif

static dd_test* core_test;

int run_coff_tests(void);
int run_x64_encode_tests(void);
int run_pp_directive_tests(void);
int run_conformance_tests(void);
int run_dos_tests(void);

static void check(int condition, const char* what, const char* file, int line)
{
	(void)dd_test_expect(core_test, condition != 0, what, file, line);
}

#define CHECK(expression) DD_EXPECT(core_test, expression)

typedef struct
{
	Arena arena;
	SourceFile file;
	Diagnostics diagnostics;
	TokenStream tokens;
	TranslationUnit unit;
	LangOptions options;
} Fixture;

static void fixture_init_std(Fixture* fixture, const char* source, LangStandard standard)
{
	size_t length = strlen(source);
	char* copy = (char*)xmalloc(length + 1);
	memcpy(copy, source, length + 1);
	arena_init(&fixture->arena);
	lang_options_defaults(&fixture->options);
	fixture->options.standard = standard;
	source_file_init(&fixture->file, "test.c", copy, length);
	diag_init(&fixture->diagnostics, &fixture->file);
	memset(&fixture->unit, 0, sizeof(fixture->unit));
	lex_file(&fixture->file, &fixture->diagnostics, &fixture->arena, &fixture->options, &fixture->tokens);
}

static void fixture_init(Fixture* fixture, const char* source)
{
	fixture_init_std(fixture, source, LANG_C23);
}

static void fixture_free(Fixture* fixture)
{
	free(fixture->tokens.tokens);
	diag_free(&fixture->diagnostics);
	source_file_free(&fixture->file);
	arena_free(&fixture->arena);
}

/* Sizes ddc cannot describe: each request is refused through the out-of-memory
   handler rather than wrapped. Kept apart from the setjmp frame, so nothing it
   changes is a local of that frame. */
typedef struct
{
	int request;
	Arena arena;
	Diagnostics diagnostics;
	SourceFile files[2];
	char text[1];
} Oversized;

static void make_oversized_request(Oversized* state)
{
	switch (state->request)
	{
	case 0: (void)arena_alloc(&state->arena, (size_t)-1); break;
	case 1: (void)arena_alloc(&state->arena, (size_t)-1 - 15); break;
	case 2: source_file_init(&state->files[0], "big.c", state->text, (size_t)INT_MAX + 1); break;
	default: (void)diag_add_file(&state->diagnostics, &state->files[1]); break;
	}
}

static int refused(Oversized* state, int request)
{
	OomJump oom;
	OomJump* previous = util_set_oom_handler(&oom);
	state->request = request;
	if (setjmp(oom.env) == 0)
	{
		make_oversized_request(state);
		util_set_oom_handler(previous);
		return 0;
	}
	util_set_oom_handler(previous);
	return 1;
}

static void test_size_limits(void)
{
	Oversized state;
	memset(&state, 0, sizeof(state));
	arena_init(&state.arena);
	CHECK(refused(&state, 0));
	(void)arena_alloc(&state.arena, 32);
	/* The first block cannot hold it, so a block is asked for, and that fails. */
	util_fail_allocation_after(1);
	CHECK(refused(&state, 1));
	util_fail_allocation_after(0);
	arena_free(&state.arena);

	CHECK(refused(&state, 2));
	diag_init(&state.diagnostics, NULL);
	state.files[0].length = (size_t)INT_MAX - 1;
	state.files[1].length = 1;
	CHECK(diag_add_file(&state.diagnostics, &state.files[0]) == 0);
	CHECK(refused(&state, 3));
	CHECK(state.diagnostics.file_count == 1);
	diag_free(&state.diagnostics);
}

static void test_lexer_basics(void)
{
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

static void test_lexer_strings_and_comments(void)
{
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

static void test_lexer_punctuators(void)
{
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

static Obj* find_object(TranslationUnit* unit, const char* name)
{
	Obj* object;
	for (object = unit->globals; object != NULL; object = object->next)
	{
		if (object->name != NULL && strcmp(object->name, name) == 0) return object;
	}
	return NULL;
}

static void test_parse_function(void)
{
	Fixture fixture;
	Obj* function;
	fixture_init(&fixture, "int add(int a, int b) { return a + b; }");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	CHECK(fixture.diagnostics.error_count == 0);
	function = find_object(&fixture.unit, "add");
	CHECK(function != NULL);
	if (function != NULL)
	{
		CHECK(function->kind == OBJ_FUNCTION);
		CHECK(function->is_definition == 1);
		CHECK(function->type->kind == TY_FUNC);
		CHECK(function->type->param_count == 2);
		CHECK(function->local_count == 2);
		CHECK(function->body != NULL && function->body->kind == ND_BLOCK);
	}
	fixture_free(&fixture);
}

static void test_type_layout(void)
{
	Fixture fixture;
	Obj* object;
	fixture_init(&fixture, "struct Point { char tag; int x; int y; };\n"
	                       "struct Point origin;\n"
	                       "union Small { int a; char b[7]; };\n"
	                       "union Small small;\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	CHECK(fixture.diagnostics.error_count == 0);
	object = find_object(&fixture.unit, "origin");
	CHECK(object != NULL);
	if (object != NULL)
	{
		CHECK(object->type->size == 12);
		CHECK(object->type->align == 4);
		CHECK(type_find_member(object->type, "x")->offset == 4);
		CHECK(type_find_member(object->type, "y")->offset == 8);
	}
	object = find_object(&fixture.unit, "small");
	CHECK(object != NULL);
	if (object != NULL)
	{
		CHECK(object->type->size == 8);
		CHECK(object->type->align == 4);
	}
	fixture_free(&fixture);
}

static void test_pointer_arithmetic_scaling(void)
{
	Fixture fixture;
	Obj* function;
	Node* statement;
	fixture_init(&fixture, "int at(int *p, int i) { return p[i]; }");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	CHECK(fixture.diagnostics.error_count == 0);
	function = find_object(&fixture.unit, "at");
	CHECK(function != NULL && function->body != NULL);
	if (function != NULL && function->body != NULL)
	{
		statement = function->body->body;
		CHECK(statement != NULL && statement->kind == ND_RETURN);
		/* return *(p + i*4) */
		if (statement != NULL)
		{
			Node* load = statement->lhs;
			Node* add = load != NULL ? load->lhs : NULL;
			Node* mul = add != NULL ? add->rhs : NULL;
			Node* scale = mul != NULL ? mul->rhs : NULL;
			CHECK(load != NULL && load->kind == ND_DEREF);
			CHECK(add != NULL && add->kind == ND_ADD);
			CHECK(mul != NULL && mul->kind == ND_MUL);
			CHECK(scale != NULL && scale->kind == ND_NUM && scale->int_value == 4);
		}
	}
	fixture_free(&fixture);
}

static void test_global_initialiser_image(void)
{
	Fixture fixture;
	Obj* object;
	fixture_init(&fixture, "int table[4] = {1, 2, 3, 4};\nchar text[8] = \"hi\";\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	CHECK(fixture.diagnostics.error_count == 0);
	object = find_object(&fixture.unit, "table");
	CHECK(object != NULL);
	if (object != NULL)
	{
		CHECK(object->init_size == 16);
		CHECK(object->init_bytes[0] == 1);
		CHECK(object->init_bytes[4] == 2);
		CHECK(object->init_bytes[8] == 3);
		CHECK(object->init_bytes[12] == 4);
	}
	object = find_object(&fixture.unit, "text");
	CHECK(object != NULL);
	if (object != NULL)
	{
		CHECK(object->init_size == 8);
		CHECK(object->init_bytes[0] == 'h');
		CHECK(object->init_bytes[1] == 'i');
		CHECK(object->init_bytes[2] == '\0');
	}
	fixture_free(&fixture);
}

static void test_typedef_and_enum(void)
{
	Fixture fixture;
	Obj* object;
	fixture_init(&fixture, "typedef unsigned long long u64;\n"
	                       "enum Colour { Red, Green = 4, Blue };\n"
	                       "u64 mask;\n"
	                       "int blue = Blue;\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	CHECK(fixture.diagnostics.error_count == 0);
	object = find_object(&fixture.unit, "mask");
	CHECK(object != NULL && object->type->kind == TY_ULLONG);
	object = find_object(&fixture.unit, "blue");
	CHECK(object != NULL && object->init_bytes[0] == 5);
	fixture_free(&fixture);
}

static void test_declarator_shapes(void)
{
	Fixture fixture;
	Obj* object;
	fixture_init(&fixture, "int (*callback)(int, char *);\n"
	                       "char *names[3];\n"
	                       "int matrix[2][3];\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	CHECK(fixture.diagnostics.error_count == 0);
	object = find_object(&fixture.unit, "callback");
	CHECK(object != NULL);
	if (object != NULL)
	{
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

static void test_egraph_congruence(void)
{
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

static void test_egraph_constant_folding(void)
{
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
	CHECK(egraph_add_constant(&graph, IRT_I32, 4294967295LL) == egraph_add_constant(&graph, IRT_I32, -1));
	egraph_free(&graph);
}

static void test_egraph_wrapping_arithmetic(void)
{
	static const struct
	{
		IrOp op;
		IrType type;
		long long a;
		long long b;
		long long expected;
	} cases[] = {
		{IR_ADD, IRT_I64, LLONG_MAX, 1, LLONG_MIN},
		{IR_SUB, IRT_I64, LLONG_MIN, 1, LLONG_MAX},
		{IR_MUL, IRT_I64, LLONG_MAX, LLONG_MAX, 1},
		{IR_NEG, IRT_I64, LLONG_MIN, 0, LLONG_MIN},
		{IR_SHL, IRT_I64, 1, 63, LLONG_MIN},
		{IR_ADD, IRT_I32, 2147483647LL, 1, -2147483647LL - 1},
		{IR_MUL, IRT_I32, 2147483647LL, 2147483647LL, 1},
	};
	size_t index;
	for (index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1)
	{
		EGraph graph;
		int children[2];
		int result;
		long long value = 0;
		egraph_init(&graph, 100);
		children[0] = egraph_add_constant(&graph, cases[index].type, cases[index].a);
		children[1] = egraph_add_constant(&graph, cases[index].type, cases[index].b);
		result = egraph_add(&graph, (unsigned short)cases[index].op, cases[index].type, children,
		                    cases[index].op == IR_NEG ? 1 : 2, 0, NULL);
		egraph_rebuild(&graph);
		CHECK(egraph_class_is_constant(&graph, result, &value));
		CHECK(value == cases[index].expected);
		egraph_free(&graph);
	}
}

static void test_egraph_budget(void)
{
	EGraph graph;
	int x;
	int one;
	int sum;
	int children[2];
	egraph_init(&graph, 2);
	x = egraph_add(&graph, IR_ARG, IRT_I32, NULL, 0, 0, NULL);
	one = egraph_add_constant(&graph, IRT_I32, 1);
	children[0] = x;
	children[1] = one;
	sum = egraph_add(&graph, IR_ADD, IRT_I32, children, 2, 0, NULL);
	CHECK(sum == EG_NO_CLASS);
	CHECK(egraph_add_constant(&graph, IRT_I32, 2) == EG_NO_CLASS);
	CHECK(egraph_add_constant(&graph, IRT_I32, 1) == one);
	CHECK(egraph_node_count(&graph) == 2);
	CHECK(egraph_class_count(&graph) == 2);
	CHECK(egraph_union(&graph, x, sum) == 0);
	children[0] = EG_NO_CLASS;
	CHECK(egraph_add(&graph, IR_ADD, IRT_I32, children, 2, 0, NULL) == EG_NO_CLASS);
	egraph_free(&graph);
}

/* Compiles a snippet all the way to optimised IR and counts operations. */
typedef struct
{
	Fixture fixture;
	IrModule module;
	OptStats stats;
} Pipeline;

static void pipeline_free(Pipeline* pipeline)
{
	ir_module_free(&pipeline->module);
	fixture_free(&pipeline->fixture);
}

static IrFunc* pipeline_run(Pipeline* pipeline, const char* source, int level)
{
	OptOptions options;
	fixture_init(&pipeline->fixture, source);
	parse_translation_unit(&pipeline->fixture.tokens, &pipeline->fixture.diagnostics, &pipeline->fixture.arena,
	                       &pipeline->fixture.options, &pipeline->fixture.unit);
	lower_translation_unit(&pipeline->fixture.unit, &pipeline->fixture.diagnostics, &pipeline->fixture.arena,
	                       &pipeline->module);
	opt_defaults(&options, level);
	memset(&pipeline->stats, 0, sizeof(pipeline->stats));
	opt_module(&pipeline->module, &options, &pipeline->stats);
	return pipeline->module.functions;
}

static int count_op(IrFunc* function, IrOp op)
{
	int total = 0;
	int index;
	for (index = 0; index < function->rpo.count; index += 1)
	{
		int block = function->rpo.data[index];
		int cursor;
		for (cursor = 0; cursor < function->blocks[block].instructions.count; cursor += 1)
		{
			int id = function->blocks[block].instructions.data[cursor];
			if (function->insts[id].op == op) total += 1;
		}
	}
	return total;
}

/* #206: both operators are parsed in loops, but each adds a tree edge. */
static void test_expression_depth(dd_test* t)
{
	StrBuf source;
	int variant;
	sb_init(&source);
	for (variant = 0; variant < 2; variant += 1)
	{
		int excess;
		for (excess = 0; excess < 2; excess += 1)
		{
			Fixture fixture;
			int index;
			size_t last_operator;
			int parsed;
			sb_clear(&source);
			sb_add(&source, "int f(int x) { return x");
			for (index = 0; index < 255 + excess; index += 1)
			{
				sb_add(&source, variant == 0 ? " + x" : ", x");
			}
			last_operator = source.count + (variant == 0 ? 1u : 0u);
			sb_add(&source, variant == 0 ? " + x; }\n" : ", x; }\n");
			fixture_init(&fixture, source.data);
			parsed = parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options,
			                                &fixture.unit);
			if (excess == 0)
			{
				IrModule module;
				DD_EXPECT(t, parsed && fixture.diagnostics.error_count == 0);
				if (parsed)
				{
					DD_EXPECT(t, lower_translation_unit(&fixture.unit, &fixture.diagnostics, &fixture.arena, &module));
					if (variant == 0)
					{
						DD_EXPECT(t, module.functions != NULL && count_op(module.functions, IR_ADD) == 256);
					}
					ir_module_free(&module);
				}
			}
			else
			{
				const Diagnostic* diagnostic = fixture.diagnostics.first;
				DD_EXPECT(t, !parsed && fixture.diagnostics.fatal && fixture.diagnostics.error_count == 1);
				DD_EXPECT(t, diagnostic != NULL && strcmp(diagnostic->code, "ddc.limit.nesting-depth") == 0 &&
				                 diagnostic->span.start >= 0 && (size_t)diagnostic->span.start == last_operator);
			}
			fixture_free(&fixture);
		}
	}
	sb_free(&source);
}

static void test_natural_loop_depth(dd_test* t)
{
	Arena arena;
	IrModule module;
	IrFunc* function;
	int index;
	arena_init(&arena);
	ir_module_init(&module, &arena);
	function = ir_func_new(&module, "loops", IRT_VOID, 0);
	for (index = 0; index < 6; index += 1) (void)ir_block_new(function, "loop");
	ir_emit_jump(function, 0, 1);
	ir_emit_branch(function, 1, ir_emit_const(function, 1, IRT_I32, 1), 2, 4);
	ir_emit_branch(function, 2, ir_emit_const(function, 2, IRT_I32, 1), 1, 3);
	ir_emit_branch(function, 3, ir_emit_const(function, 3, IRT_I32, 1), 1, 3);
	ir_emit_return(function, 4, IR_NONE);
	ir_emit_jump(function, 5, 2); /* Unreachable predecessor of both natural loops headed at 1. */

	ir_analyze(function);
	DD_EXPECT_EQ_I64(t, 0, function->blocks[0].loop_depth);
	DD_EXPECT_EQ_I64(t, 2, function->blocks[1].loop_depth);
	DD_EXPECT_EQ_I64(t, 2, function->blocks[2].loop_depth);
	DD_EXPECT_EQ_I64(t, 2, function->blocks[3].loop_depth);
	DD_EXPECT_EQ_I64(t, 0, function->blocks[4].loop_depth);
	DD_EXPECT_EQ_I64(t, 0, function->blocks[5].loop_depth);
	ir_module_free(&module);
	arena_free(&arena);
}

static void test_else_if_depth(dd_test* t)
{
	StrBuf source;
	int excess;
	sb_init(&source);
	for (excess = 0; excess < 2; excess += 1)
	{
		Fixture fixture;
		int index;
		int parsed;
		sb_clear(&source);
		sb_add(&source, "int f(int x) { if (x) return 1;\n");
		for (index = 0; index < 254 + excess; index += 1) sb_add(&source, "else if (x) return 1;\n");
		sb_add(&source, "return 0; }\n");
		fixture_init(&fixture, source.data);
		parsed = parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options,
		                                &fixture.unit);
		if (excess == 0)
		{
			IrModule module;
			DD_EXPECT(t, parsed && fixture.diagnostics.error_count == 0);
			if (parsed)
			{
				DD_EXPECT(t, lower_translation_unit(&fixture.unit, &fixture.diagnostics, &fixture.arena, &module));
				ir_module_free(&module);
			}
		}
		else
		{
			const Diagnostic* diagnostic = fixture.diagnostics.first;
			DD_EXPECT(t, !parsed && fixture.diagnostics.fatal && fixture.diagnostics.error_count == 1);
			DD_EXPECT(t, diagnostic != NULL && strcmp(diagnostic->code, "ddc.limit.nesting-depth") == 0);
		}
		fixture_free(&fixture);
	}
	sb_free(&source);
}

static void test_label_depth(dd_test* t)
{
	StrBuf source;
	int excess;
	sb_init(&source);
	for (excess = 0; excess < 2; excess += 1)
	{
		Fixture fixture;
		int index;
		int parsed;
		sb_clear(&source);
		sb_add(&source, "int f(void) {\n");
		for (index = 0; index < 255 + excess; index += 1) sb_addf(&source, "label%d:\n", index);
		sb_add(&source, "return 1; }\n");
		fixture_init(&fixture, source.data);
		parsed = parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options,
		                                &fixture.unit);
		if (excess == 0)
		{
			IrModule module;
			DD_EXPECT(t, parsed && fixture.diagnostics.error_count == 0);
			if (parsed)
			{
				DD_EXPECT(t, lower_translation_unit(&fixture.unit, &fixture.diagnostics, &fixture.arena, &module));
				ir_module_free(&module);
			}
		}
		else
		{
			const Diagnostic* diagnostic = fixture.diagnostics.first;
			DD_EXPECT(t, !parsed && fixture.diagnostics.fatal && fixture.diagnostics.error_count == 1);
			DD_EXPECT(t, diagnostic != NULL && strcmp(diagnostic->code, "ddc.limit.nesting-depth") == 0);
		}
		fixture_free(&fixture);
	}
	sb_free(&source);
}

static void test_elided_initializer_depth(dd_test* t)
{
	StrBuf source;
	int excess;
	sb_init(&source);
	for (excess = 0; excess < 2; excess += 1)
	{
		Fixture fixture;
		int index;
		int parsed;
		sb_clear(&source);
		sb_add(&source, "int a");
		for (index = 0; index < 256 + excess; index += 1) sb_add(&source, "[1]");
		sb_add(&source, " = {7};\n");
		fixture_init(&fixture, source.data);
		parsed = parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options,
		                                &fixture.unit);
		if (excess == 0)
		{
			const Obj* object = fixture.unit.globals;
			DD_EXPECT(t, parsed && fixture.diagnostics.error_count == 0);
			DD_EXPECT(t, object != NULL && object->init_size == 4 && object->init_bytes[0] == 7);
		}
		else
		{
			const Diagnostic* diagnostic = fixture.diagnostics.first;
			DD_EXPECT(t, !parsed && fixture.diagnostics.fatal && fixture.diagnostics.error_count == 1);
			DD_EXPECT(t, diagnostic != NULL && strcmp(diagnostic->code, "ddc.limit.nesting-depth") == 0);
		}
		fixture_free(&fixture);
	}
	sb_free(&source);
}

static void test_switch_after_flat_statements(dd_test* t)
{
	StrBuf source;
	Fixture fixture;
	IrModule module;
	int index;
	int parsed;
	sb_init(&source);
	sb_add(&source, "int f(int x) { switch (x) {\n");
	for (index = 0; index < 4096; index += 1) sb_add(&source, "x += 1;\n");
	sb_add(&source, "case 7: return 1; default: return 0; } }\n");
	fixture_init(&fixture, source.data);
	parsed = parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options,
	                                &fixture.unit);
	DD_EXPECT(t, parsed && fixture.diagnostics.error_count == 0);
	if (parsed)
	{
		DD_EXPECT(t, lower_translation_unit(&fixture.unit, &fixture.diagnostics, &fixture.arena, &module));
		DD_EXPECT(t, module.functions != NULL && count_op(module.functions, IR_EQ) == 1);
		ir_module_free(&module);
	}
	fixture_free(&fixture);
	sb_free(&source);
}

/* Functions as long as generated code makes them: a chain of blocks, and a
   block of statements, each deeper than the C stack could recurse. */
static void test_long_functions(void)
{
	enum
	{
		LENGTH = 100000
	};
	static const char head[] = "int f(int x) {\n";
	static const char statement[] = "x += 1;\n";
	static const char tail[] = "return x; }\n";
	const int exit_block = 2 * LENGTH + 1;
	Fixture fixture;
	IrModule module;
	IrFunc* function;
	Pipeline pipeline;
	char* source;
	size_t used;
	int block;
	int ordered;

	/* Block 0 branches to blocks 1 and 2, blocks 2k-1 and 2k both branch to
	   2k+1 and 2k+2, and the last pair jumps to the exit. A depth-first walk goes
	   down the odd blocks, as deep as the function is long, while every block's
	   immediate dominator stays block 0. The order is the one a recursive walk
	   gives, taking a branch's first target first. */
	fixture_init(&fixture, "");
	ir_module_init(&module, &fixture.arena);
	function = ir_func_new(&module, "braid", IRT_VOID, 0);
	for (block = 0; block <= exit_block; block += 1) (void)ir_block_new(function, "braid");
	for (block = 0; block < exit_block; block += 1)
	{
		int pair = (block + 1) / 2;
		if (pair == LENGTH) ir_emit_jump(function, block, exit_block);
		else ir_emit_branch(function, block, ir_emit_const(function, block, IRT_I32, 1), 2 * pair + 1, 2 * pair + 2);
	}
	ir_emit_return(function, exit_block, IR_NONE);
	ir_analyze(function);
	ordered = function->rpo.count == exit_block + 1 && function->rpo.data[0] == 0 &&
	          function->rpo.data[exit_block] == exit_block;
	for (block = 1; ordered && block < exit_block; block += 1)
	{
		ordered = function->rpo.data[block] == (block % 2 == 1 ? block + 1 : block - 1);
	}
	CHECK(ordered);
	ir_module_free(&module);
	fixture_free(&fixture);

	source = (char*)xmalloc(sizeof(head) - 1 + (size_t)LENGTH * (sizeof(statement) - 1) + sizeof(tail));
	memcpy(source, head, sizeof(head) - 1);
	used = sizeof(head) - 1;
	for (block = 0; block < LENGTH; block += 1)
	{
		memcpy(source + used, statement, sizeof(statement) - 1);
		used += sizeof(statement) - 1;
	}
	memcpy(source + used, tail, sizeof(tail));
	function = pipeline_run(&pipeline, source, 0);
	CHECK(pipeline.fixture.diagnostics.error_count == 0 && function != NULL && count_op(function, IR_ADD) == LENGTH);
	pipeline_free(&pipeline);
	xfree(source);
}

static void test_strength_reduction(void)
{
	Pipeline pipeline;
	IrFunc* function = pipeline_run(&pipeline, "int f(int x) { return x * 8; }", 2);
	CHECK(function != NULL);
	if (function != NULL)
	{
		CHECK(count_op(function, IR_MUL) == 0);
		CHECK(count_op(function, IR_SHL) == 1);
	}
	pipeline_free(&pipeline);
}

static void test_optimiser_budget(void)
{
	Pipeline pipeline;
	OptOptions options;
	IrFunc* function = pipeline_run(&pipeline, "int f(int x) { return x * 8; }", 0);
	CHECK(function != NULL);
	if (function != NULL)
	{
		opt_defaults(&options, 3);
		options.max_nodes = 2;
		opt_function(function, &options, NULL);
		CHECK(count_op(function, IR_MUL) == 1);
	}
	pipeline_free(&pipeline);
}

static void test_algebraic_identities(void)
{
	Pipeline pipeline;
	IrFunc* function = pipeline_run(&pipeline, "int f(int x, int y) { return (x + y) - y + x * 0 + x * 1; }", 2);
	CHECK(function != NULL);
	if (function != NULL)
	{
		/* Everything collapses to x + x, which becomes a single shift or add. */
		CHECK(count_op(function, IR_MUL) == 0);
		CHECK(count_op(function, IR_SUB) == 0);
	}
	pipeline_free(&pipeline);
}

static void test_constant_propagation(void)
{
	Pipeline pipeline;
	IrFunc* function = pipeline_run(&pipeline, "int f(void) { int a = 6; int b = 7; return a * b + 100 / 4; }", 2);
	CHECK(function != NULL);
	if (function != NULL)
	{
		CHECK(count_op(function, IR_MUL) == 0);
		CHECK(count_op(function, IR_SDIV) == 0);
		CHECK(count_op(function, IR_ADD) == 0);
	}
	pipeline_free(&pipeline);
}

/* -1 as a signed divisor traps on INT_MIN, so the division stays, however the
   -1 is written. */
static void test_signed_division_by_minus_one(void)
{
	static const char* const sources[] = {
		"int f(int x) { return x / -1; }",
		"int f(int x) { return x / (int)4294967295u; }",
		"int f(int x) { return x % -1; }",
		"int f(int x) { return x % (int)4294967295u; }",
	};
	int index;
	for (index = 0; index < (int)(sizeof(sources) / sizeof(sources[0])); index += 1)
	{
		Pipeline pipeline;
		IrFunc* function = pipeline_run(&pipeline, sources[index], 2);
		CHECK(function != NULL);
		if (function != NULL)
		{
			CHECK(count_op(function, index < 2 ? IR_SDIV : IR_SREM) == 1);
			CHECK(count_op(function, IR_NEG) == 0);
		}
		pipeline_free(&pipeline);
	}
}

static void test_loop_invariant_hoisting(void)
{
	Pipeline pipeline;
	IrFunc* function = pipeline_run(&pipeline,
	                                "int f(int n, int a, int b) {\n"
	                                "  int total = 0;\n"
	                                "  int i;\n"
	                                "  for (i = 0; i < n; i = i + 1) total = total + a * b;\n"
	                                "  return total;\n"
	                                "}",
	                                2);
	CHECK(function != NULL);
	if (function != NULL)
	{
		/* a * b does not change inside the loop, so global code motion must
		   place its single evaluation outside every loop. */
		int index;
		int inside = 0;
		for (index = 0; index < function->rpo.count; index += 1)
		{
			int block = function->rpo.data[index];
			int cursor;
			if (function->blocks[block].loop_depth == 0) continue;
			for (cursor = 0; cursor < function->blocks[block].instructions.count; cursor += 1)
			{
				int id = function->blocks[block].instructions.data[cursor];
				if (function->insts[id].op == IR_MUL) inside += 1;
			}
		}
		CHECK(count_op(function, IR_MUL) == 1);
		CHECK(inside == 0);
	}
	pipeline_free(&pipeline);
}

static void test_optimiser_reduces_cost(void)
{
	Pipeline pipeline;
	IrFunc* function = pipeline_run(&pipeline, "int f(int x) { return x * 8 + x * 0 + (x + x) - x + x / 1; }", 2);
	CHECK(function != NULL);
	CHECK(pipeline.stats.cost_after < pipeline.stats.cost_before);
	CHECK(pipeline.stats.instructions_after <= pipeline.stats.instructions_before);
	pipeline_free(&pipeline);
}

static void check_assembly(const char* source, int level, const char* required, const char* forbidden)
{
	Pipeline pipeline;
	StrBuf assembly;
	pipeline_run(&pipeline, source, level);
	sb_init(&assembly);
	CHECK(pipeline.fixture.diagnostics.error_count == 0);
	CHECK(x64_generate(&pipeline.module, &pipeline.fixture.unit, &pipeline.fixture.diagnostics, &assembly));
	check(strstr(assembly.data, required) != NULL, required, __FILE__, __LINE__);
	if (forbidden != NULL)
	{
		check(strstr(assembly.data, forbidden) == NULL, forbidden, __FILE__, __LINE__);
	}
	sb_free(&assembly);
	pipeline_free(&pipeline);
}

static void test_address_selection(void)
{
	int level;
	for (level = 0; level <= 2; level += 2)
	{
		check_assembly("int f(int *p, long long i) { return p[i]; }", level, "*4", "    shl ");
		check_assembly("short f(short *p, long long i) { return p[i]; }", level, "*2", "    imul ");
		check_assembly("double f(double *p, long long i) { return p[i]; }", level, "*8", "    shl ");
		check_assembly("void f(float *p, long long i, float v) { p[i] = v; }", level, "*4", "    imul ");
		check_assembly("void f(int *p, long long i) { p[i] = 123; }", level, "], 123", "    shl ");
		check_assembly("int f(int *p, int i) { return p[i]; }", level, "    movsxd ", "    shl ");
		check_assembly("long long f(long long x, long long y) { return x + y * 8; }", level, "    lea ", "    shl ");
		check_assembly("int f(int *p, unsigned int i) { return p[i * 4u]; }", level, "*4", NULL);
	}
}

static void test_global_relocation_emission(void)
{
	int level;
	for (level = 0; level <= 2; level += 2)
	{
		check_assembly("int table[4] = {1, 2, 3, 4};"
		               "struct R { int tag; int *first; int *second; char tail; };"
		               "struct R r = {23, table + 1, table + 2, 7};",
		               level,
		               "r LABEL BYTE\n"
		               "    DB 017H, 000H, 000H, 000H, 000H, 000H, 000H, 000H\n"
		               "    DQ table + 4\n"
		               "    DQ table + 8\n"
		               "    DB 007H, 000H, 000H, 000H, 000H, 000H, 000H, 000H\n",
		               NULL);
	}
}

static void test_address_displacements(void)
{
	Fixture fixture;
	IrModule module;
	IrFunc* function;
	StrBuf assembly;
	int block;
	int base;
	int index;
	int scale;
	int scaled;
	int address;
	int load;
	fixture_init(&fixture, "");
	ir_module_init(&module, &fixture.arena);
	function = ir_func_new(&module, "address_test", IRT_I32, 2);
	block = ir_block_new(function, "entry");
	base = ir_emit(function, block, IR_ARG, IRT_I64, IR_NONE, IR_NONE, IR_NONE);
	index = ir_emit(function, block, IR_ARG, IRT_I64, IR_NONE, IR_NONE, IR_NONE);
	function->insts[index].imm = 1;
	scale = ir_emit_const(function, block, IRT_I64, 4);
	scaled = ir_emit(function, block, IR_MUL, IRT_I64, index, scale, IR_NONE);
	address = ir_emit(function, block, IR_ADD, IRT_I64, base, scaled, IR_NONE);
	load = ir_emit_load(function, block, IRT_I32, address, -24);
	ir_emit_return(function, block, load);
	sb_init(&assembly);
	CHECK(x64_generate(&module, &fixture.unit, &fixture.diagnostics, &assembly));
	CHECK(strstr(assembly.data, "*4-24]") != NULL);
	CHECK(strstr(assembly.data, "    imul ") == NULL);
	CHECK(strstr(assembly.data, "    add ") == NULL);
	sb_free(&assembly);
	ir_module_free(&module);
	fixture_free(&fixture);

	check_assembly("long long f(long long x) { return x + 2147483648LL; }", 0, "2147483648", "+2147483648]");
	check_assembly("long long f(long long x) { return x - 2147483648LL; }", 0, "2147483648", NULL);
	check_assembly("unsigned long long f(unsigned int x) { return x * 4u; }", 0, "    imul ", "    lea ");
	check_assembly("unsigned long long f(unsigned int x) { return x * 4u; }", 2, "    shl ", "    lea ");
	check_assembly("char f(char *p) { return p[2147483647LL]; }", 2, "+2147483647]", NULL);
	check_assembly("char f(char *p) { return p[-2147483648LL]; }", 2, "-2147483648]", NULL);
	check_assembly("char f(char *p) { return p[2147483648LL]; }", 2, "2147483648", "+2147483648]");
	check_assembly("int f(int *p, long long i) { return (p + i)[6]; }", 2, "*4+24]", "    shl ");
	check_assembly("int f(int *p, long long i) { return (p + i)[-6]; }", 2, "*4-24]", "    shl ");
	check_assembly("char f(char *p, long long i) { return p[i * 16]; }", 2, "    shl ", "*16");
	check_assembly("char f(char *p, long long i) { return p[i * 12]; }", 0, "    imul ", "*12");
}

static void test_address_spills(void)
{
	const char* source = "long long f(int *p, long long i, int v,"
						 " long long a, long long b, long long c, long long d,"
						 " long long e, long long f, long long g, long long h,"
						 " long long j, long long k, long long l, long long m, int n) {"
						 " long long total = 0; int r;"
						 " for (r = 0; r < n; r = r + 1) total = total + a + b + c + d + e + f + g + h + j + k + l + m;"
						 " p[i] = v; p[i + 1] = v + 1; return p[i] + p[i + 1] + total; }";
	/* The loop makes the sum's operands outweigh p, i and v, which are read
	   only after it, so all three operands of the stores spill. */
	check_assembly(source, 0, "lea r10, [r10+r11*4", NULL);
	check_assembly(source, 0, "mov DWORD PTR [r10], r11d", NULL);
}

static void test_register_coalescing(void)
{
	/* Arguments stay in the registers they arrive in; a result takes the
	   register of an operand that dies where it is made, never that of an
	   operand still live (the forbidden form). */
	check_assembly("int f(int x, int y) { return x + y; }", 0, "add ecx, edx", "mov eax, ecx\n    add");
	check_assembly("int f(int x, int y) { int t = x + y; return t - x; }", 0, "add edx, ecx\n    sub edx, ecx",
	               "add ecx, edx");
	check_assembly("int f(int x, int y) { int t = x - y; return t + x; }", 0, "mov eax, ecx\n    sub eax, edx",
	               "sub ecx, edx");
	check_assembly("int f(int x, int y) { return (x + y) * 7; }", 0, "imul ecx, ecx, 7", "mov edx, ecx");
	check_assembly("int f(int x, int y) { return x * y; }", 0, "imul ecx, edx", "mov eax, ecx\n    imul");
	check_assembly("int f(int x, int y) { int t = x * y; return t - x; }", 0, "imul edx, ecx", "imul ecx, edx");
	check_assembly("int f(int x) { return -x; }", 0, "neg ecx", "mov eax, ecx\n    neg");
	check_assembly("int f(int x) { return ~x; }", 0, "not ecx", "mov eax, ecx\n    not");
	check_assembly("int f(int x) { return x << 3; }", 0, "shl ecx, 3", "mov eax, ecx\n    shl");
	/* A variable shift's count arrives in cl, and the shifted value stays out of it. */
	check_assembly("int f(int x, int n) { return x >> n; }", 0, "mov cl, dl\n    sar eax, cl", "r10d");
	check_assembly("double f(double x, double y) { return (x - y) / y; }", 0, "subsd xmm0, xmm1\n    divsd xmm0, xmm1",
	               "movaps");
	check_assembly("float f(float x, float y) { return (x + y) * y; }", 0, "addss xmm0, xmm1\n    mulss xmm0, xmm1",
	               "movaps");
	check_assembly("double f(double x, double y) { double t = x - y; return t + x; }", 0,
	               "movaps xmm2, xmm0\n    subsd xmm2, xmm1", NULL);
	check_assembly("double f(double x) { return -x; }", 0, "xorpd xmm0, xmm5", "movaps");
	check_assembly("int f(int x) { return x * x; }", 0, "imul ecx, ecx", "mov eax, ecx\n    imul");
	check_assembly("int f(int x, int y) { return y << x; }", 0, "shl edx, cl", "r10d");
	/* y is a divisor, so it cannot stay in rdx, and it is still live when t is made. */
	check_assembly("int f(int x, int y, int z) { int t = x + y; return t + z / y + z % y; }", 0, "add ecx, r9d",
	               "add r9d, ecx");
	check_assembly("int f(int x, int y, int z) { int t = y + z; return t + (x << (z & 7)); }", 0, "add edx, r8d",
	               "add r8d, edx");
	/* t lives across the call, so it is made in a callee-saved register. */
	check_assembly("int identity(int x); int f(int x, int y) { int t = x + y; return t + identity(y); }", 0,
	               "lea ebx, [rcx+rdx]", "add ecx, edx");
	check_assembly("int identity(int x); double f(double x, double y) {"
	               " double t = x + y; int v = identity(5); return t * v; }",
	               0, "addsd xmm6, xmm1", "addsd xmm0, xmm1");
}

static void test_direct_coff_scope(void)
{
	const char* sources[] = {
		"struct P { int x; }; void f(struct P *p, struct P *q) { *p = *q; }",
		"struct P { double x; }; void f(struct P *p, struct P *q) { *p = *q; }",
		"double f(int x, ...) { return 1.0; }",
		"double f(int x) { double a[1024]; a[x] = 3.0; return a[x]; }",
		"int f(int x, ...) { return x; }",
		"int f(int x) { int a[2048]; a[x] = 3; return a[x]; }",
	};
	int index;
	for (index = 0; index < 6; index += 1)
	{
		Pipeline pipeline;
		StrBuf object;
		pipeline_run(&pipeline, sources[index], 0);
		sb_init(&object);
		CHECK(x64_generate_object(&pipeline.module, &pipeline.fixture.unit, &pipeline.fixture.diagnostics, &object));
		CHECK(pipeline.fixture.diagnostics.error_count == 0);
		CHECK(object.count != 0);
		sb_free(&object);
		pipeline_free(&pipeline);
	}
}

static IrFunc* select_fixture(Pipeline* pipeline, IrType condition_type, IrType value_type)
{
	IrFunc* function;
	int block;
	int arguments[3];
	int index;
	int result;
	fixture_init(&pipeline->fixture, "");
	ir_module_init(&pipeline->module, &pipeline->fixture.arena);
	function = ir_func_new(&pipeline->module, "select_test", value_type, 3);
	block = ir_block_new(function, "entry");
	for (index = 0; index < 3; index += 1)
	{
		IrType type = index == 0 ? condition_type : value_type;
		function->param_types[index] = type;
		arguments[index] = ir_emit(function, block, IR_ARG, type, IR_NONE, IR_NONE, IR_NONE);
		function->insts[arguments[index]].imm = index;
	}
	result = ir_emit(function, block, IR_SELECT, value_type, arguments[0], arguments[1], arguments[2]);
	ir_emit_return(function, block, result);
	return function;
}

static void test_select_types(void)
{
	int condition_type;
	int value_type;
	int direct;
	for (condition_type = IRT_I8; condition_type <= IRT_I64; condition_type += 1)
	{
		for (value_type = IRT_I8; value_type <= IRT_F64; value_type += 1)
		{
			for (direct = 0; direct <= 1; direct += 1)
			{
				Pipeline pipeline;
				StrBuf output;
				const char* message = NULL;
				IrFunc* function = select_fixture(&pipeline, (IrType)condition_type, (IrType)value_type);
				ir_analyze(function);
				CHECK(ir_verify(function, &message));
				sb_init(&output);
				CHECK(direct ? x64_generate_object(&pipeline.module, &pipeline.fixture.unit,
				                                   &pipeline.fixture.diagnostics, &output)
				             : x64_generate(&pipeline.module, &pipeline.fixture.unit, &pipeline.fixture.diagnostics,
				                            &output));
				CHECK(pipeline.fixture.diagnostics.error_count == 0);
				CHECK(output.count != 0);
				CHECK(count_op(function, IR_SELECT) == 1);
				if (!direct)
				{
					if (ir_type_is_float((IrType)value_type))
					{
						CHECK(strstr(output.data, "je __ddc_local") != NULL);
						CHECK(strstr(output.data, "cmovne") == NULL);
					}
					else
					{
						CHECK(strstr(output.data, "cmovne") != NULL);
						CHECK(strstr(output.data, "je __ddc_local") == NULL);
					}
				}
				sb_free(&output);
				pipeline_free(&pipeline);
			}
		}
	}
}

static void test_select_optimisation(void)
{
	int condition;
	for (condition = 0; condition < 3; condition += 1)
	{
		Pipeline pipeline;
		OptOptions options;
		OptStats stats;
		const char* message = NULL;
		IrFunc* function = select_fixture(&pipeline, IRT_I64, IRT_F64);
		int chosen = condition == 0 ? 2 : 1;
		function->insts[0].op = IR_CONST;
		function->insts[0].imm = condition == 2 ? 0x100000000LL : condition;
		opt_defaults(&options, 2);
		memset(&stats, 0, sizeof(stats));
		opt_function(function, &options, &stats);
		CHECK(ir_verify(function, &message));
		CHECK(count_op(function, IR_SELECT) == 0);
		CHECK(function->insts[4].arg0 == chosen);
		pipeline_free(&pipeline);
	}
}

static void test_direct_ir_rejections(void)
{
	int scenario;
	for (scenario = 0; scenario < 8; scenario += 1)
	{
		Pipeline pipeline;
		StrBuf output;
		IrFunc* function = select_fixture(&pipeline, IRT_I32, IRT_I64);
		IrInst* select = &function->insts[3];
		switch (scenario)
		{
		case 0: select->type = IRT_VOID; break;
		case 1: function->insts[0].type = IRT_F32; break;
		case 2: function->insts[1].type = IRT_I32; break;
		case 3: function->insts[2].type = IRT_F64; break;
		case 4: select->arg0 = IR_NONE; break;
		case 5: select->arg2 = IR_NONE; break;
		case 6:
			select->op = IR_BITCAST;
			select->arg1 = IR_NONE;
			select->arg2 = IR_NONE;
			break;
		case 7: select->op = IR_OP_COUNT; break;
		}
		sb_init(&output);
		CHECK(!x64_generate_object(&pipeline.module, &pipeline.fixture.unit, &pipeline.fixture.diagnostics, &output));
		CHECK(pipeline.fixture.diagnostics.error_count > 0);
		CHECK(output.count == 0);
		sb_free(&output);
		pipeline_free(&pipeline);
	}
}

static void test_memory_and_frames(void)
{
	Pipeline pipeline;
	StrBuf output;
	IrFunc* function;
	int id;
	int size;
	check_assembly("int f(int x) { volatile char a[4096]; a[0] = x; return a[0]; }", 0, "call __chkstk", NULL);
	check_assembly("int f(int x) { volatile char a[4080]; a[0] = x; return a[0]; }", 0, "sub rsp, 4080", "__chkstk");
	function = pipeline_run(&pipeline, "int f(int x) { int a[8] = {x}; return a[7]; }", 0);
	CHECK(count_op(function, IR_MEMSET) == 1);
	pipeline_free(&pipeline);
	for (size = 0; size <= 37; size += 37)
	{
		function = pipeline_run(&pipeline, "int f(char *p, int c) { p[0] = c; return c; }", 0);
		for (id = 0; id < function->inst_count; id++)
		{
			if (function->insts[id].op != IR_STORE) continue;
			function->insts[id].op = IR_MEMSET;
			function->insts[id].type = IRT_VOID;
			function->insts[id].imm = size;
		}
		sb_init(&output);
		CHECK(x64_generate_object(&pipeline.module, &pipeline.fixture.unit, &pipeline.fixture.diagnostics, &output));
		CHECK(output.count != 0);
		sb_free(&output);
		pipeline_free(&pipeline);
	}
	function = pipeline_run(&pipeline, "int f(void) { return 1; }", 0);
	ir_slot_new(function, INT_MAX, 16, "oversized");
	sb_init(&output);
	CHECK(!x64_generate_object(&pipeline.module, &pipeline.fixture.unit, &pipeline.fixture.diagnostics, &output));
	CHECK(pipeline.fixture.diagnostics.error_count > 0);
	CHECK(output.count == 0);
	sb_free(&output);
	pipeline_free(&pipeline);
}

static void test_float_boolean_conversion(void)
{
	Pipeline pipeline;
	IrFunc* function = pipeline_run(&pipeline, "_Bool f(double x) { return (_Bool)x; }", 0);
	CHECK(pipeline.fixture.diagnostics.error_count == 0);
	CHECK(count_op(function, IR_FNE) == 1);
	CHECK(count_op(function, IR_FPTOUI) == 0);
	pipeline_free(&pipeline);
}

static void test_diagnostic_accumulation(void)
{
	Fixture fixture;
	fixture_init(&fixture, "int a;\nint b;\nint c;\n");
	/* Reported out of order to prove the flush sorts rather than the caller. */
	diag_error(&fixture.diagnostics, "ddc.test.third", 14, "third");
	diag_error(&fixture.diagnostics, "ddc.test.first", 0, "first");
	diag_warning(&fixture.diagnostics, "ddc.test.second", "testing", 7, "second");
	CHECK(fixture.diagnostics.error_count == 2);
	CHECK(fixture.diagnostics.warning_count == 1);
	CHECK(fixture.diagnostics.count == 3);
	/* Nothing renders until the flush, so the list is still intact. */
	CHECK(fixture.diagnostics.first != NULL);
	if (fixture.diagnostics.first != NULL)
	{
		CHECK(strcmp(fixture.diagnostics.first->message, "third") == 0);
		CHECK(fixture.diagnostics.first->severity == DIAG_ERROR);
		CHECK(strcmp(fixture.diagnostics.first->code, "ddc.test.third") == 0);
	}
	fixture_free(&fixture);
}

static void test_diagnostic_ordering(void)
{
	Fixture fixture;
	Diagnostic* ordered[4];
	Diagnostic* walk;
	int index = 0;
	fixture_init(&fixture, "int a;\nint b;\nint c;\n");
	diag_error(&fixture.diagnostics, "ddc.test.c", 14, "c");
	diag_error(&fixture.diagnostics, "ddc.test.no-location", -1, "no location");
	diag_error(&fixture.diagnostics, "ddc.test.a", 0, "a");
	diag_error(&fixture.diagnostics, "ddc.test.b", 7, "b");
	CHECK(fixture.diagnostics.count == 4);
	for (walk = fixture.diagnostics.first; walk != NULL && index < 4; walk = walk->next)
	{
		ordered[index] = walk;
		index += 1;
	}
	/* Emission order is preserved in the list; sorting happens at render time. */
	CHECK(index == 4);
	if (index == 4)
	{
		CHECK(ordered[0]->sequence < ordered[1]->sequence);
		CHECK(ordered[1]->span.start < 0);
	}
	fixture_free(&fixture);
}

static void test_diagnostic_spans_and_labels(void)
{
	Fixture fixture;
	Diagnostic* diagnostic;
	fixture_init(&fixture, "int shift = 1 << 34;\n");
	diagnostic = diag_report(&fixture.diagnostics, DIAG_ERROR, "ddc.ub.shift-width", "ub", diag_span(12, 19),
	                         "shift count %d is not less than the width", 34);
	CHECK(diagnostic != NULL);
	if (diagnostic != NULL)
	{
		diag_label(&fixture.diagnostics, diagnostic, diag_span(17, 19), "always %d here", 34);
		diag_attach_note(&fixture.diagnostics, diagnostic, diag_span(-1, -1),
		                 "shifting by more than the operand width is undefined");
		CHECK(diagnostic->span.start == 12 && diagnostic->span.end == 19);
		CHECK(strcmp(diagnostic->code, "ddc.ub.shift-width") == 0);
		CHECK(diagnostic->group != NULL && strcmp(diagnostic->group, "ub") == 0);
		CHECK(diagnostic->labels != NULL);
		if (diagnostic->labels != NULL)
		{
			CHECK(strcmp(diagnostic->labels->message, "always 34 here") == 0);
			CHECK(diagnostic->labels->next == NULL);
		}
		CHECK(diagnostic->notes != NULL);
		if (diagnostic->notes != NULL) CHECK(diagnostic->notes->severity == DIAG_NOTE);
	}
	/* A label must not be counted as a separate diagnostic. */
	CHECK(fixture.diagnostics.count == 1);
	CHECK(fixture.diagnostics.error_count == 1);
	fixture_free(&fixture);
}

static char* make_temp_path(const char* prefix)
{
	static unsigned long counter = 0;
	unsigned long pid;
	StrBuf path;
#ifdef _WIN32
	char dir[MAX_PATH + 1];
	DWORD dir_length = GetTempPathA((DWORD)sizeof(dir), dir);
	pid = (unsigned long)GetCurrentProcessId();
	sb_init(&path);
	if (dir_length > 0 && dir_length < (DWORD)sizeof(dir))
	{
		sb_addn(&path, dir, (size_t)dir_length);
	}
	else
	{
		const char* env = getenv("TEMP");
		if (env == NULL || env[0] == '\0') env = getenv("TMP");
		if (env != NULL && env[0] != '\0') sb_add(&path, env);
		else sb_addch(&path, '.');
	}
	if (path.count > 0 && path.data[path.count - 1] != '\\' && path.data[path.count - 1] != '/')
	{
		sb_addch(&path, '\\');
	}
#else
	const char* dir = getenv("TMPDIR");
	pid = (unsigned long)getpid();
	sb_init(&path);
	if (dir != NULL && dir[0] != '\0') sb_add(&path, dir);
	else sb_add(&path, "/tmp");
	if (path.count > 0 && path.data[path.count - 1] != '/') sb_addch(&path, '/');
#endif
	counter += 1;
	sb_addf(&path, "%s_%lu_%lu.tmp", prefix, pid, counter);
	return path.data;
}

/* Renders the accumulated diagnostics through a temporary file so both output
   formats can be checked against the schema in docs/diagnostics.md. */
static char* render_diagnostics(Diagnostics* diagnostics, DiagFormat format)
{
	char* path = make_temp_path("ddc_unit_diag_render");
	FILE* stream;
	char* buffer = NULL;
	long size;
	size_t read_count;
	int created = 0;

	stream = fopen(path, "wb");
	if (stream == NULL) goto cleanup;
	created = 1;
	diag_set_format(diagnostics, format);
	diag_flush(diagnostics, stream);
	if (fclose(stream) != 0)
	{
		stream = NULL;
		goto cleanup;
	}
	stream = fopen(path, "rb");
	if (stream == NULL) goto cleanup;
	if (fseek(stream, 0, SEEK_END) != 0) goto cleanup;
	size = ftell(stream);
	if (size < 0) goto cleanup;
	if (fseek(stream, 0, SEEK_SET) != 0) goto cleanup;
	buffer = (char*)xmalloc((size_t)size + 1);
	read_count = size > 0 ? fread(buffer, 1, (size_t)size, stream) : 0;
	if (read_count != (size_t)size && ferror(stream))
	{
		free(buffer);
		buffer = NULL;
		goto cleanup;
	}
	/* NOLINTNEXTLINE(clang-analyzer-security.ArrayBound): fread reads at most size, and buffer holds size + 1 */
	buffer[read_count] = '\0';

cleanup:
	if (stream != NULL) fclose(stream);
	if (created) remove(path);
	free(path);
	return buffer;
}

static Diagnostic* find_diagnostic(Diagnostics* diagnostics, const char* code)
{
	Diagnostic* walk;
	for (walk = diagnostics->first; walk != NULL; walk = walk->next)
	{
		if (strcmp(walk->code, code) == 0) return walk;
	}
	return NULL;
}

static void test_diagnostic_fixes(void)
{
	Fixture fixture;
	Diagnostic* diagnostic;
	DiagFix* fix;
	fixture_init(&fixture, "int a = 1\n");
	diagnostic = diag_report(&fixture.diagnostics, DIAG_ERROR, "ddc.parse.expected-token", NULL, diag_point(8),
	                         "expected ';'");
	fix = diag_fix(&fixture.diagnostics, diagnostic, "insert the missing '%s'", ";");
	CHECK(fix != NULL);
	diag_fix_insert(&fixture.diagnostics, fix, 9, ";");
	/* An edit with no location could not be applied, so it is dropped. */
	diag_fix_insert(&fixture.diagnostics, fix, -1, ";");
	if (fix != NULL)
	{
		CHECK(strcmp(fix->description, "insert the missing ';'") == 0);
		CHECK(fix->edits != NULL && fix->edits->next == NULL);
		if (fix->edits != NULL)
		{
			CHECK(fix->edits->span.start == 9 && fix->edits->span.end == 9);
			CHECK(strcmp(fix->edits->replacement, ";") == 0);
		}
	}

	/* Several fixes on one diagnostic are alternatives, and a removal is an
	   edit with an empty replacement. */
	fix = diag_fix(&fixture.diagnostics, diagnostic, "remove the initialiser");
	diag_fix_remove(&fixture.diagnostics, fix, diag_span(6, 9));
	CHECK(diagnostic != NULL && diagnostic->fixes != NULL && diagnostic->fixes->next == fix);
	if (fix != NULL && fix->edits != NULL)
	{
		CHECK(fix->edits->span.start == 6 && fix->edits->span.end == 9);
		CHECK(fix->edits->replacement[0] == '\0');
	}

	/* A fix is not a diagnostic of its own. */
	CHECK(fixture.diagnostics.count == 1);

	/* A suppressed diagnostic yields no fix, and the edit calls stay safe. */
	diag_set_group(&fixture.diagnostics, "alpha", DIAG_GROUP_IGNORED);
	diagnostic = diag_report(&fixture.diagnostics, DIAG_WARNING, "ddc.test.w", "alpha", diag_point(0), "suppressed");
	CHECK(diagnostic == NULL);
	fix = diag_fix(&fixture.diagnostics, diagnostic, "never offered");
	CHECK(fix == NULL);
	diag_fix_insert(&fixture.diagnostics, fix, 0, ";");
	diag_fix_replace(&fixture.diagnostics, fix, diag_span(0, 1), "x");
	diag_fix_remove(&fixture.diagnostics, fix, diag_span(0, 1));
	CHECK(fixture.diagnostics.count == 1);
	fixture_free(&fixture);
}

static void test_diagnostic_fix_rendering(void)
{
	Fixture fixture;
	Diagnostic* diagnostic;
	char* rendered;
	fixture_init(&fixture, "int a = 1\n");

	diagnostic = diag_report(&fixture.diagnostics, DIAG_ERROR, "ddc.parse.expected-token", NULL, diag_point(8),
	                         "expected ';' but found 'end of file'");
	diag_fix_insert(&fixture.diagnostics, diag_fix(&fixture.diagnostics, diagnostic, "insert the missing ';'"), 9, ";");
	rendered = render_diagnostics(&fixture.diagnostics, DIAG_FORMAT_TEXT);
	CHECK(rendered != NULL);
	if (rendered != NULL)
	{
		CHECK(strstr(rendered, "help: insert the missing ';'") != NULL);
		CHECK(strstr(rendered, "test.c(1,10): insert \";\"") != NULL);
		free(rendered);
	}

	/* The flush emptied the list, so the JSON form is raised again. */
	diagnostic = diag_report(&fixture.diagnostics, DIAG_ERROR, "ddc.parse.expected-token", NULL, diag_point(8),
	                         "expected ';' but found 'end of file'");
	diag_fix_insert(&fixture.diagnostics, diag_fix(&fixture.diagnostics, diagnostic, "insert the missing ';'"), 9, ";");
	rendered = render_diagnostics(&fixture.diagnostics, DIAG_FORMAT_JSON);
	CHECK(rendered != NULL);
	if (rendered != NULL)
	{
		CHECK(strstr(rendered, "\"fixes\":[{\"description\":\"insert the missing ';'\"") != NULL);
		CHECK(strstr(rendered, "\"start\":{\"line\":1,\"column\":10,\"offset\":9}") != NULL);
		CHECK(strstr(rendered, "\"replacement\":\";\"") != NULL);
		free(rendered);
	}

	/* A diagnostic without a fix still publishes the field. */
	diag_error(&fixture.diagnostics, "ddc.test.plain", 0, "plain");
	rendered = render_diagnostics(&fixture.diagnostics, DIAG_FORMAT_JSON);
	CHECK(rendered != NULL);
	if (rendered != NULL)
	{
		CHECK(strstr(rendered, "\"fixes\":[]") != NULL);
		free(rendered);
	}
	fixture_free(&fixture);
}

static void test_parse_suggests_missing_semicolon(void)
{
	Fixture fixture;
	Diagnostic* diagnostic;
	fixture_init(&fixture, "int f(void) { int a = 1\n    return a; }\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	diagnostic = find_diagnostic(&fixture.diagnostics, "ddc.parse.expected-token");
	CHECK(diagnostic != NULL);
	if (diagnostic != NULL && diagnostic->fixes != NULL)
	{
		DiagEdit* edit = diagnostic->fixes->edits;
		CHECK(edit != NULL);
		if (edit != NULL)
		{
			/* The ';' belongs after the '1', not in front of the 'return'. */
			CHECK(edit->span.start == 23 && edit->span.end == 23);
			CHECK(strcmp(edit->replacement, ";") == 0);
		}
	}
	else
	{
		CHECK(0);
	}
	fixture_free(&fixture);
}

static void test_parse_suggests_the_other_member_operator(void)
{
	Fixture fixture;
	Diagnostic* diagnostic;
	fixture_init(&fixture, "struct P { int x; };\nint f(struct P *p, struct P q) { return p.x + q->x; }\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);

	diagnostic = find_diagnostic(&fixture.diagnostics, "ddc.type.member-on-non-record");
	CHECK(diagnostic != NULL && diagnostic->fixes != NULL);
	if (diagnostic != NULL && diagnostic->fixes != NULL && diagnostic->fixes->edits != NULL)
	{
		DiagEdit* edit = diagnostic->fixes->edits;
		CHECK(strcmp(edit->replacement, "->") == 0);
		CHECK(edit->span.end - edit->span.start == 1);
	}

	diagnostic = find_diagnostic(&fixture.diagnostics, "ddc.type.arrow-on-non-pointer");
	CHECK(diagnostic != NULL && diagnostic->fixes != NULL);
	if (diagnostic != NULL && diagnostic->fixes != NULL && diagnostic->fixes->edits != NULL)
	{
		DiagEdit* edit = diagnostic->fixes->edits;
		CHECK(strcmp(edit->replacement, ".") == 0);
		CHECK(edit->span.end - edit->span.start == 2);
	}
	fixture_free(&fixture);
}

static void test_parse_offers_no_fix_for_an_unknown_member(void)
{
	Fixture fixture;
	Diagnostic* diagnostic;
	/* Swapping the operator would not help: the member does not exist. */
	fixture_init(&fixture, "struct P { int x; };\nint f(struct P *p) { return p.y; }\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	diagnostic = find_diagnostic(&fixture.diagnostics, "ddc.type.member-on-non-record");
	CHECK(diagnostic != NULL);
	if (diagnostic != NULL) CHECK(diagnostic->fixes == NULL);
	fixture_free(&fixture);
}

static int parse_error_count(const char* source, const char* code)
{
	Fixture fixture;
	int count = 0;
	Diagnostic* walk;
	fixture_init(&fixture, source);
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	for (walk = fixture.diagnostics.first; walk != NULL; walk = walk->next)
	{
		if (walk->severity == DIAG_ERROR && (code == NULL || strcmp(walk->code, code) == 0))
		{
			count += 1;
		}
	}
	fixture_free(&fixture);
	return count;
}

/* One mistake gives one error: a failed member, name or operand stands in as an
   error value that later checks do not complain about again. Malformed
   declarations always terminate, and a stray token at file scope is one error. */
static void test_parse_recovers_without_cascades(void)
{
	Fixture fixture;
	Diagnostic* diagnostic;
	CHECK(parse_error_count("struct P { int x; };\nint f(struct P p) { p.z = 1; p.z.w = 2; }\n", NULL) == 2);
	CHECK(parse_error_count("struct P { int x; };\nint f(struct P p) { p.z = 1; return 0; }\n",
	                        "ddc.type.unknown-member") == 1);
	CHECK(parse_error_count("int f(void) { a = 1; b.c = 2; *d = 3; &e; g[0] = 4; h(); return 0; }\n", NULL) == 5);
	CHECK(parse_error_count("int x;\n}\n", NULL) == 1);
	CHECK(parse_error_count("int x;\n42\n", "ddc.parse.unexpected-top-level-token") == 1);
	CHECK(parse_error_count("struct 5 tag { int x; };\nint y;\n", NULL) > 0);
	CHECK(parse_error_count("struct alignas(16) tag;\n", NULL) == 1);
	CHECK(parse_error_count("struct S { 5; int x; };\n", NULL) > 0);
	CHECK(parse_error_count("enum E : # int { A };\n", NULL) > 0);
	CHECK(parse_error_count("enum E { A, 5, B };\nint x;\n", NULL) > 0);
	CHECK(parse_error_count("int f(void) { goto ; goto 5; return 0; }\n", NULL) > 0);

	CHECK(parse_error_count("struct S { int x; } s;\nint *p;\nvoid f(void) { p = s; }\n",
	                        "ddc.type.invalid-conversion") == 1);
	CHECK(parse_error_count("struct S;\nstruct S s;\n", "ddc.sema.incomplete-type") == 1);
	CHECK(parse_error_count("struct S;\nvoid f(void) { struct S s; }\n", "ddc.sema.incomplete-type") == 1);
	CHECK(parse_error_count("enum { A, A };\n", "ddc.sema.redeclaration") == 1);
	CHECK(parse_error_count("int a[1.5];\n", "ddc.sema.expected-constant") == 1);
	CHECK(parse_error_count("struct P { int x, y; };\nstruct P p = {1, 2, 3};\n", "ddc.sema.excess-initialisers") == 1);
	CHECK(parse_error_count("union U { int i; float f; } u = {1, 2};\n", "ddc.sema.excess-initialisers") == 1);
	CHECK(parse_error_count("int a[3] = {1 2, 3};\n", "ddc.parse.expected-token") == 1);

	/* After another error in the declaration the ';' is a guess, so it is
	   reported without a fix. */
	fixture_init(&fixture, "int f(void) { int a = missing\n    return a; }\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	diagnostic = find_diagnostic(&fixture.diagnostics, "ddc.parse.expected-token");
	CHECK(diagnostic != NULL);
	if (diagnostic != NULL) CHECK(diagnostic->fixes == NULL);
	fixture_free(&fixture);
}

/* An enumerator must fit its enumeration: the fixed underlying type, or 32 bits.
   Its value must be an integer constant, and evaluating it must not trap. */
static void test_parse_checks_enumerator_values(void)
{
	CHECK(parse_error_count("enum E : unsigned char { A = 256 };\n", "ddc.sema.enum-value-range") == 1);
	CHECK(parse_error_count("enum E : unsigned { A = -1 };\n", "ddc.sema.enum-value-range") == 1);
	CHECK(parse_error_count("enum E : signed char { A = 127, B };\n", "ddc.sema.enum-value-range") == 1);
	CHECK(parse_error_count("enum E { A = 0xFFFFFFFF, B };\n", "ddc.sema.enum-value-range") == 1);
	CHECK(parse_error_count("enum E { A = 0x100000000 };\n", "ddc.sema.enum-value-range") == 1);
	CHECK(parse_error_count("enum E { A = -2147483649LL };\n", "ddc.sema.enum-value-range") == 1);
	CHECK(parse_error_count("enum E : bool { A, B, C };\n", "ddc.sema.enum-value-range") == 1);
	CHECK(parse_error_count("enum E : unsigned long long { A = 0xFFFFFFFFFFFFFFFF, B };\n",
	                        "ddc.sema.enum-value-range") == 1);
	CHECK(parse_error_count("enum E : long long { A = 0xFFFFFFFFFFFFFFFF };\n", "ddc.sema.enum-value-range") == 1);
	CHECK(parse_error_count("enum E { A = 1.5, B = (int)2.5 };\n", "ddc.sema.expected-constant") == 1);
	CHECK(parse_error_count("enum E { A = (-9223372036854775807LL - 1) / -1LL, "
	                        "B = (-9223372036854775807LL - 1) % -1LL };\n",
	                        "ddc.ub.division-overflow") == 2);
	CHECK(parse_error_count("enum E : unsigned char { A, B = 255 };\n"
	                        "enum F : unsigned { C = 0xFFFFFFFF, ALL = ~0u, ONE = 1, NOT_ONE = ~ONE };\n"
	                        "enum G : unsigned long long { D = 0xFFFFFFFFFFFFFFFE, E2 };\n"
	                        "enum H : long long { F = -9223372036854775807LL - 1 };\n"
	                        "enum I { G2 = -2147483647 - 1, H2 = 0x7fffffff, FLAG = 0x80000000,\n"
	                        "  NEXT, HALF = ~0u >> 1 };\n"
	                        "enum J : bool { K, L };\n"
	                        "_Static_assert(HALF == 0x7fffffff, \"~0u >> 1 is computed in unsigned int\");\n"
	                        "_Static_assert((~0u >> 1) == 2147483647 && (unsigned char)~0 == 255 &&\n"
	                        "  (-1 < 0u) == 0, \"constants keep their own type\");\n",
	                        NULL) == 0);
}

/* Counts the errors with `code` (every error when NULL) in a snippet compiled to
   optimised IR at `level`. Diagnostics come from the front end, before the
   optimiser, so the count does not depend on the level. */
static int fault_count(const char* source, const char* code, int level)
{
	Pipeline pipeline;
	Diagnostic* walk;
	int count = 0;
	pipeline_run(&pipeline, source, level);
	for (walk = pipeline.fixture.diagnostics.first; walk != NULL; walk = walk->next)
	{
		if (walk->severity == DIAG_ERROR && (code == NULL || strcmp(walk->code, code) == 0)) count += 1;
	}
	pipeline_free(&pipeline);
	return count;
}

/* An operation C leaves undefined is reported where it is evaluated: in a
   constant context, or in run-time code that control can reach with both
   operands constant. It is not reported where C does not evaluate it, where a
   constant condition, a constant switch or an earlier return excludes it, or
   where it is not a constant. */
static void test_constant_faults_are_reported_where_evaluated(void)
{
	static const struct
	{
		const char* source;
		const char* code; /* NULL when no error is expected */
		int count;
	} cases[] = {
		{"int f(void) { return 1 << 32; }", "ddc.ub.shift-width", 1},
		{"int f(void) { int x = 1 << -1; return x; }", "ddc.ub.shift-width", 1},
		{"int f(void) { return 1 >> 40; }", "ddc.ub.shift-width", 1},
		{"int f(void) { return 1 << 31; }", "ddc.ub.shift-overflow", 1},
		{"int f(void) { return -1 << 1; }", "ddc.ub.shift-overflow", 1},
		{"long long f(void) { return 1LL << 63; }", "ddc.ub.shift-overflow", 1},
		{"unsigned f(void) { return 1u << 31; }", NULL, 0},
		{"int f(void) { return 1 / 0; }", "ddc.ub.division-by-zero", 1},
		{"int f(void) { return 1 % (1 - 1); }", "ddc.ub.division-by-zero", 1},
		{"int f(void) { return (-2147483647 - 1) / -1; }", "ddc.ub.division-overflow", 1},
		{"int f(void) { return (int)-2147483648 / -1; }", "ddc.ub.division-overflow", 1},
		{"int f(void) { return -32768 / -1; }", NULL, 0},
		{"int f(void) { return (int)-32768 / -1; }", NULL, 0},
		{"int f(int x) { return x && (1 / 0); }", "ddc.ub.division-by-zero", 1},
		{"int f(int x) { return x << 32; }", NULL, 0},
		{"int f(void) { return sizeof(1 << 32); }", NULL, 0},
		{"int f(void) { return 0 && (1 / 0); }", NULL, 0},
		{"int f(void) { return 1 ? 2 : (1 << 32); }", NULL, 0},
		{"int f(void) { if (0) return 1 << 32; return 0; }", NULL, 0},
		{"int f(void) { if (1) return 0; else return 1 << 32; }", NULL, 0},
		{"int f(void) { while (0) { return 1 << 32; } return 0; }", NULL, 0},
		{"int f(void) { return 0; return 1 << 32; }", NULL, 0},
		{"int f(void) { switch (1) { case 1: return 1 << 32; } return 0; }", NULL, 0},
		{"int f(void) { if (1) return 0; return 1 << 32; }", NULL, 0},
		{"int f(void) { if (0) { } else return 0; return 1 << 32; }", NULL, 0},
		{"int f(void) { while (1) { return 0; } return 1 << 32; }", NULL, 0},
		{"int f(void) { for (;1;) { return 0; } return 1 << 32; }", NULL, 0},
		{"int f(void) { do { } while (1); return 1 << 32; }", NULL, 0},
		{"int f(void) { if (0) { goto out; } return 0; out: return 1 << 32; }", NULL, 0},
		{"int f(void) { if (0) return 0; return 1 << 32; }", "ddc.ub.shift-width", 1},
		{"int f(int x) { while (1) { if (x) break; } return 1 << 32; }", "ddc.ub.shift-width", 1},
		{"int f(void) { do { } while (0); return 1 << 32; }", "ddc.ub.shift-width", 1},
		{"int f(void) { switch (1) { case 1: break; } return 1 << 32; }", "ddc.ub.shift-width", 1},
		{"int f(int x) { if (1 || x) return 1 << 32; return 0; }", "ddc.ub.shift-width", 1},
		{"int f(int x) { switch (x) { case 1: return 1 << 32; } return 0; }", "ddc.ub.shift-width", 1},
		{"int f(void) { int x = 1 << 32; int y = 1 << 32; return x + y; }", "ddc.ub.shift-width", 2},
		{"int a = 1 << 32;", "ddc.ub.shift-width", 1},
		{"int f(void) { constexpr int c = 1 << 32; return c; }", "ddc.ub.shift-width", 1},
		{"int f(void) { static int s = 1 << 32; return s; }", "ddc.ub.shift-width", 1},
		{"int a[1 << 32];", "ddc.ub.shift-width", 1},
		{"enum { E = 1 << 32 };", "ddc.ub.shift-width", 1},
		{"_Static_assert(1 << 32, \"x\");", "ddc.ub.shift-width", 1},
		{"int f(int x) { switch (x) { case 1 << 32: return 0; } return 1; }", "ddc.ub.shift-width", 1},
	};
	int index;
	for (index = 0; index < (int)(sizeof(cases) / sizeof(cases[0])); index += 1)
	{
		CHECK(fault_count(cases[index].source, cases[index].code, 0) == cases[index].count);
		CHECK(fault_count(cases[index].source, cases[index].code, 2) == cases[index].count);
	}
}

/* The e-graph folds only what the processor would compute the same way. A
   division that traps is left for the processor, and an out-of-range count is
   left for it too; an overflowing left shift folds to its two's complement bits,
   as the processor produces them. */
static void test_egraph_refuses_undefined_folds(void)
{
	static const struct
	{
		IrOp op;
		IrType type;
		long long a;
		long long b;
	} refused[] = {
		{IR_SDIV, IRT_I32, -2147483647LL - 1, -1},
		{IR_SREM, IRT_I32, -2147483647LL - 1, -1},
		{IR_SDIV, IRT_I16, -32768, -1},
		{IR_SDIV, IRT_I64, LLONG_MIN, -1},
		{IR_SDIV, IRT_I32, 1, 0},
		{IR_UREM, IRT_I32, 1, 0},
		{IR_SHL, IRT_I32, 1, 32},
		{IR_SHL, IRT_I32, 1, -1},
		{IR_SHR, IRT_I16, 1, 16},
		{IR_SAR, IRT_I32, 1, 32},
	};
	static const struct
	{
		IrOp op;
		IrType type;
		long long a;
		long long b;
		long long expected;
	} folded[] = {
		{IR_SHL, IRT_I32, -1, 1, -2},  {IR_SHL, IRT_I32, 1, 31, -2147483647LL - 1},
		{IR_SHR, IRT_I32, -1, 31, 1},  {IR_SAR, IRT_I32, -8, 1, -4},
		{IR_SDIV, IRT_I32, -7, 2, -3}, {IR_SREM, IRT_I32, -7, 2, -1},
	};
	size_t index;
	for (index = 0; index < sizeof(refused) / sizeof(refused[0]); index += 1)
	{
		EGraph graph;
		int children[2];
		int result;
		long long value = 0;
		egraph_init(&graph, 100);
		children[0] = egraph_add_constant(&graph, refused[index].type, refused[index].a);
		children[1] = egraph_add_constant(&graph, refused[index].type, refused[index].b);
		result = egraph_add(&graph, (unsigned short)refused[index].op, refused[index].type, children, 2, 0, NULL);
		egraph_rebuild(&graph);
		CHECK(!egraph_class_is_constant(&graph, result, &value));
		egraph_free(&graph);
	}
	for (index = 0; index < sizeof(folded) / sizeof(folded[0]); index += 1)
	{
		EGraph graph;
		int children[2];
		int result;
		long long value = 0;
		egraph_init(&graph, 100);
		children[0] = egraph_add_constant(&graph, folded[index].type, folded[index].a);
		children[1] = egraph_add_constant(&graph, folded[index].type, folded[index].b);
		result = egraph_add(&graph, (unsigned short)folded[index].op, folded[index].type, children, 2, 0, NULL);
		egraph_rebuild(&graph);
		CHECK(egraph_class_is_constant(&graph, result, &value));
		CHECK(value == folded[index].expected);
		egraph_free(&graph);
	}
}

/* A decimal literal with no 'u' suffix must fit long long (C23 6.4.4.1); an
   octal or hexadecimal one may take an unsigned type. Several characters in an
   ordinary character constant make one int, which keeps the last of them that
   fit: 'ab' is 0x6162, and 'RIFF' is 0x52494646 on Win64. */
static void test_literal_values_and_sizes(void)
{
	static const char* const oversize[] = {
		"long long x = 18446744073709551615;\n",
		"long long x = 9223372036854775808;\n",
		"unsigned long long x = 18446744073709551616;\n",
	};
	static const char* const accepted[] = {
		"unsigned long long x = 18446744073709551615u;\n",
		"unsigned long long x = 0xFFFFFFFFFFFFFFFF;\n",
		"unsigned long long x = 01777777777777777777777;\n",
		"long long x = 9223372036854775807;\n",
	};
	Fixture fixture;
	Obj* object;
	int index;
	for (index = 0; index < (int)(sizeof(oversize) / sizeof(oversize[0])); index += 1)
	{
		CHECK(parse_error_count(oversize[index], "ddc.lex.invalid-number") == 1);
	}
	for (index = 0; index < (int)(sizeof(accepted) / sizeof(accepted[0])); index += 1)
	{
		CHECK(parse_error_count(accepted[index], NULL) == 0);
	}
	fixture_init(&fixture, "int ab = 'ab';\nint riff = 'RIFF';\nint one = 'a';\nint wide = 'abcdef';\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	CHECK(fixture.diagnostics.error_count == 0);
	CHECK(fixture.diagnostics.warning_count == 1);
	object = find_object(&fixture.unit, "ab");
	CHECK(object != NULL && object->init_bytes[0] == 'b' && object->init_bytes[1] == 'a' &&
	      object->init_bytes[2] == 0 && object->init_bytes[3] == 0);
	object = find_object(&fixture.unit, "riff");
	CHECK(object != NULL && object->init_bytes[0] == 'F' && object->init_bytes[1] == 'F' &&
	      object->init_bytes[2] == 'I' && object->init_bytes[3] == 'R');
	object = find_object(&fixture.unit, "one");
	CHECK(object != NULL && object->init_bytes[0] == 'a' && object->init_bytes[1] == 0);
	/* Six characters keep the last four, and that is reported. */
	object = find_object(&fixture.unit, "wide");
	CHECK(object != NULL && object->init_bytes[0] == 'f' && object->init_bytes[1] == 'e' &&
	      object->init_bytes[2] == 'd' && object->init_bytes[3] == 'c');
	fixture_free(&fixture);
}

/* Two case labels of one switch may not share a value once converted to the
   promoted controlling type, and a switch has at most one default. */
static void test_parse_rejects_duplicate_case_labels(void)
{
	CHECK(parse_error_count("int f(int x) { switch (x) { case 1: case 1: return 0; } return 1; }\n",
	                        "ddc.sema.duplicate-case") == 1);
	CHECK(parse_error_count("int f(int x) { switch (x) { case 1: break; case 2 - 1: break; }\n"
	                        "return 1; }\n",
	                        "ddc.sema.duplicate-case") == 1);
	CHECK(parse_error_count("int f(int x) { switch (x) { case 'a': case 97: break; } return 1; }\n",
	                        "ddc.sema.duplicate-case") == 1);
	CHECK(parse_error_count("int f(unsigned x) { switch (x) { case -1: case 0xFFFFFFFF: break; }\n"
	                        "return 1; }\n",
	                        "ddc.sema.duplicate-case") == 1);
	CHECK(parse_error_count("int f(int x) { switch (x) { default: break; default: break; }\n"
	                        "return 1; }\n",
	                        "ddc.sema.duplicate-default") == 1);
	CHECK(parse_error_count("int f(int x) { switch (x) { case 1: switch (x) { case 1: break; }\n"
	                        "break; case 2: default: break; } return 1; }\n"
	                        "int g(char c) { switch (c) { case 1: case 257: return 0; } return 1; }\n",
	                        NULL) == 0);
}

/* Type specifiers must name a type together (C 6.7.2p2). A basic type straight
   after a struct, union or enum definition is the classic missing ';', which
   is reported once with its fix, and the next declaration then parses. */
static void test_parse_checks_type_specifiers(void)
{
	Fixture fixture;
	Diagnostic* diagnostic;
	CHECK(parse_error_count("int char a;\n", "ddc.parse.invalid-type-specifiers") == 1);
	CHECK(parse_error_count("unsigned float b;\n", "ddc.parse.invalid-type-specifiers") == 1);
	CHECK(parse_error_count("long long long c;\n", "ddc.parse.invalid-type-specifiers") == 1);
	CHECK(parse_error_count("void int d;\n", "ddc.parse.invalid-type-specifiers") == 1);
	CHECK(parse_error_count("typedef int T;\nT int e;\n", "ddc.parse.invalid-type-specifiers") == 1);
	CHECK(parse_error_count("long double a; unsigned long long int b; signed char c; short int d;\n"
	                        "long int long e; unsigned f; signed g; _Bool h; char i; double j;\n"
	                        "float k; int long l; long unsigned m; int short n;\n",
	                        NULL) == 0);
	CHECK(parse_error_count("struct O { struct I { int a; } int b; } o;\nint g(void) { return o.b; }\n", NULL) == 1);
	CHECK(parse_error_count("int f(void) { struct L { int a; } int b = 2; return b; }\n", NULL) == 1);
	/* C23 attributes after the struct, union or enum keyword, and an enumeration
	   declared by its fixed type alone, are valid. */
	CHECK(parse_error_count("struct [[deprecated]] T { int y; };\n"
	                        "union [[maybe_unused]] U { int z; };\n"
	                        "enum [[deprecated]] E { EA };\n"
	                        "int f(void) { struct T t = {1}; return t.y + EA; }\n",
	                        NULL) == 0);
	CHECK(parse_error_count("enum E4 : int;\nenum E4 early;\nenum E4 : int { X4 = 4 };\n"
	                        "enum E4 early;\n"
	                        "int g(void) { return X4 + (int)sizeof(enum E4) + (int)sizeof early; }\n",
	                        NULL) == 0);

	fixture_init(&fixture, "struct S { int x; }\nint main(void) { struct S s; s.x = 0; return s.x; }\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	CHECK(fixture.diagnostics.error_count == 1);
	diagnostic = find_diagnostic(&fixture.diagnostics, "ddc.parse.expected-token");
	CHECK(diagnostic != NULL);
	if (diagnostic != NULL)
	{
		CHECK(diagnostic->fixes != NULL && diagnostic->fixes->edits != NULL &&
		      diagnostic->fixes->edits->span.start == 19);
	}
	fixture_free(&fixture);
}

/* After a malformed declaration the parser skips the rest of it quietly, so each
   of these mistakes is one error, and the declaration after it still parses. */
static void test_parse_resynchronises_after_errors(void)
{
	Fixture fixture;
	Diagnostic* diagnostic;
	CHECK(parse_error_count("struct alignas(16) S { int x; };\nint y;\nint g(void) { return y; }\n", NULL) == 1);
	CHECK(parse_error_count("enum alignas(4) E { A };\nint y;\n", NULL) == 1);
	CHECK(parse_error_count("struct int Q { int x; };\n", NULL) == 1);
	CHECK(parse_error_count("enum E { A = , B };\nint g(void) { return B; }\n", NULL) == 1);
	CHECK(parse_error_count("enum H { A = 1 = 2 };\nint y;\n", NULL) == 1);
	CHECK(parse_error_count("int x = {1, 2};\n", "ddc.sema.excess-initialisers") == 1);
	CHECK(parse_error_count("int x = {1, 2};\n", NULL) == 1);
	CHECK(parse_error_count("int f(void) { int x = 1; x = x + ; return x; }\n", NULL) == 1);
	CHECK(parse_error_count("struct R { 5 };\n", NULL) == 1);
	CHECK(parse_error_count("int a = 1;\n} } ;\nint b = 2;\nint g(void) { return a + b; }\n", NULL) == 1);
	/* A misspelt type name is one error, and the variable it declares exists. */
	CHECK(parse_error_count("int f(void) { itn x = 1; return x; }\n", NULL) == 1);
	CHECK(parse_error_count("int f(void) { itn x = 1; return x; }\n", "ddc.parse.unknown-type-name") == 1);
	CHECK(parse_error_count("itn y = 2;\nint g(void) { return y; }\n", NULL) == 1);
	CHECK(parse_error_count("typedef int T;\nint f(void) { T x = 1; int y = x; return y; }\n", NULL) == 0);

	fixture_init(&fixture, "enum F { X Y };\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	CHECK(fixture.diagnostics.error_count == 1);
	diagnostic = find_diagnostic(&fixture.diagnostics, "ddc.parse.expected-token");
	CHECK(diagnostic != NULL);
	if (diagnostic != NULL)
	{
		CHECK(diagnostic->fixes != NULL && diagnostic->fixes->edits != NULL &&
		      diagnostic->fixes->edits->span.start == 10 && strcmp(diagnostic->fixes->edits->replacement, ",") == 0);
	}
	fixture_free(&fixture);
}

/* An enumerated type is compatible with its underlying type in _Generic: the
   fixed one, or int for any other enumeration in ddc. */
static void test_parse_generic_enum_compatibility(void)
{
	CHECK(parse_error_count("enum EU : unsigned { BIG = 0xFFFFFFFF };\n"
	                        "enum EC : unsigned char { SMALL = 1 };\n"
	                        "enum P { PA };\n"
	                        "enum EU e; enum P p;\n"
	                        "_Static_assert(_Generic(e, unsigned: 1, default: 2) == 1, \"fixed\");\n"
	                        "_Static_assert(_Generic(BIG, unsigned: 1, default: 2) == 1, \"constant\");\n"
	                        "_Static_assert(_Generic(SMALL, unsigned char: 1, char: 3, default: 2) == 1,"
	                        " \"char\");\n"
	                        "_Static_assert(_Generic(p, int: 1, default: 2) == 1, \"plain\");\n"
	                        "_Static_assert(_Generic(e, int: 1, unsigned long: 3, default: 2) == 2,"
	                        " \"other\");\n"
	                        "_Static_assert(_Generic(&e, unsigned *: 1, default: 2) == 1, \"pointer\");\n",
	                        NULL) == 0);
	CHECK(parse_error_count("enum P { PA }; enum P p;\nint x = _Generic(p, int: 1, enum P: 2);\n",
	                        "ddc.sema.generic-duplicate-type") == 1);
}

/* A member of incomplete type is an error, and in particular a record that
   contains itself, which once sent brace elision into endless recursion. */
static void test_parse_rejects_incomplete_members(void)
{
	CHECK(parse_error_count("struct R { struct R g; };\nstruct R x = {1};\n", NULL) == 1);
	CHECK(parse_error_count("struct R { struct R g; };\nstruct R x = {1};\n", "ddc.sema.incomplete-member") == 1);
	CHECK(parse_error_count("struct S;\nstruct T { struct S s; struct S many[2]; };\n", "ddc.sema.incomplete-member") ==
	      2);
	CHECK(parse_error_count("struct U { int f(void); void v; };\n", "ddc.sema.incomplete-member") == 2);
	CHECK(parse_error_count("struct F { int n; int data[]; };\n"
	                        "struct L { struct L *next; int m[2][3]; char c[4]; struct F *f; };\n"
	                        "enum E { EA }; struct M { enum E e; };\n",
	                        NULL) == 0);
}

static void test_diagnostic_error_limit(void)
{
	Fixture fixture;
	Diagnostic* walk;
	Diagnostic* last = NULL;
	int index;
	fixture_init(&fixture, "int a;\n");
	for (index = 0; index < fixture.diagnostics.max_errors + 5; index += 1)
	{
		diag_error(&fixture.diagnostics, "ddc.test.limit", 0, "error %d", index);
	}
	/* The limit is reported once and then further errors are dropped. */
	CHECK(fixture.diagnostics.error_count == fixture.diagnostics.max_errors + 1);
	CHECK(fixture.diagnostics.count == fixture.diagnostics.max_errors + 1);
	for (walk = fixture.diagnostics.first; walk != NULL; walk = walk->next) last = walk;
	CHECK(last != NULL);
	if (last != NULL)
	{
		CHECK(strcmp(last->message, "too many errors, stopping") == 0);
		CHECK(last->span.start < 0);
		CHECK(strcmp(last->code, "ddc.too-many-errors") == 0);
	}
	fixture_free(&fixture);
}

static void test_diagnostic_flush_clears(void)
{
	Fixture fixture;
	FILE* sink = fopen("NUL", "w");
	fixture_init(&fixture, "int a;\n");
	diag_error(&fixture.diagnostics, "ddc.test.escape", 0, "quoted \"text\" and a backslash \\");
	CHECK(fixture.diagnostics.count == 1);
	if (sink != NULL)
	{
		diag_set_format(&fixture.diagnostics, DIAG_FORMAT_JSON);
		diag_flush(&fixture.diagnostics, sink);
		fclose(sink);
		/* Flushing empties the list so a second flush is a no-op. */
		CHECK(fixture.diagnostics.count == 0);
		CHECK(fixture.diagnostics.first == NULL);
		/* Counts survive the flush; the driver reports them as the exit status. */
		CHECK(fixture.diagnostics.error_count == 1);
	}
	fixture_free(&fixture);
}

static void test_diagnostic_warning_groups(void)
{
	Fixture fixture;
	fixture_init(&fixture, "int a;\n");

	/* An unconfigured group keeps the severity it was raised with. */
	diag_warning(&fixture.diagnostics, "ddc.test.w", "alpha", 0, "plain");
	CHECK(fixture.diagnostics.warning_count == 1);
	CHECK(fixture.diagnostics.error_count == 0);

	/* -Wno-alpha drops the diagnostic entirely. */
	diag_set_group(&fixture.diagnostics, "alpha", DIAG_GROUP_IGNORED);
	diag_warning(&fixture.diagnostics, "ddc.test.w", "alpha", 0, "suppressed");
	CHECK(fixture.diagnostics.warning_count == 1);
	CHECK(fixture.diagnostics.count == 1);

	/* -Werror=alpha promotes it, and the promotion counts as an error. */
	diag_set_group(&fixture.diagnostics, "alpha", DIAG_GROUP_ERROR);
	diag_warning(&fixture.diagnostics, "ddc.test.w", "alpha", 0, "promoted");
	CHECK(fixture.diagnostics.error_count == 1);
	CHECK(fixture.diagnostics.warning_count == 1);
	CHECK(fixture.diagnostics.last != NULL);
	if (fixture.diagnostics.last != NULL)
	{
		CHECK(fixture.diagnostics.last->severity == DIAG_ERROR);
	}

	/* A group left at its default is unaffected by another group's setting. */
	diag_warning(&fixture.diagnostics, "ddc.test.w", "beta", 0, "other group");
	CHECK(fixture.diagnostics.warning_count == 2);
	fixture_free(&fixture);
}

static void test_diagnostic_warning_options(void)
{
	Fixture fixture;
	fixture_init(&fixture, "int a;\n");

	CHECK(diag_apply_warning_option(&fixture.diagnostics, "error") == 1);
	CHECK(fixture.diagnostics.warnings_are_errors == 1);
	CHECK(diag_apply_warning_option(&fixture.diagnostics, "all") == 1);
	CHECK(diag_apply_warning_option(&fixture.diagnostics, "no-alpha") == 1);
	CHECK(diag_apply_warning_option(&fixture.diagnostics, "error=beta") == 1);
	CHECK(diag_apply_warning_option(&fixture.diagnostics, "no-error=gamma") == 1);
	/* A bare -W, -Wno- or -Werror= is not a group name. */
	CHECK(diag_apply_warning_option(&fixture.diagnostics, "") == 0);
	CHECK(diag_apply_warning_option(&fixture.diagnostics, "no-") == 0);
	CHECK(diag_apply_warning_option(&fixture.diagnostics, "error=") == 0);

	/* -Werror promotes ungrouped warnings, but -Wno-error=gamma exempts gamma. */
	diag_warning(&fixture.diagnostics, "ddc.test.w", NULL, 0, "ungrouped");
	CHECK(fixture.diagnostics.error_count == 1);
	diag_warning(&fixture.diagnostics, "ddc.test.w", "gamma", 0, "exempt");
	CHECK(fixture.diagnostics.warning_count == 1);
	/* -Wno-alpha still wins over -Werror. */
	diag_warning(&fixture.diagnostics, "ddc.test.w", "alpha", 0, "ignored");
	CHECK(fixture.diagnostics.warning_count == 1);
	CHECK(fixture.diagnostics.error_count == 1);
	fixture_free(&fixture);
}

static void test_diagnostic_suppress_all(void)
{
	Fixture fixture;
	fixture_init(&fixture, "int a;\n");
	fixture.diagnostics.suppress_all_warnings = 1;
	diag_warning(&fixture.diagnostics, "ddc.test.w", "alpha", 0, "quiet");
	CHECK(fixture.diagnostics.warning_count == 0);
	CHECK(fixture.diagnostics.count == 0);
	/* -w does not silence a group that was explicitly promoted to an error. */
	diag_set_group(&fixture.diagnostics, "alpha", DIAG_GROUP_ERROR);
	diag_warning(&fixture.diagnostics, "ddc.test.w", "alpha", 0, "still fatal");
	CHECK(fixture.diagnostics.error_count == 1);
	/* Errors are never suppressed by -w. */
	diag_error(&fixture.diagnostics, "ddc.test.e", 0, "hard error");
	CHECK(fixture.diagnostics.error_count == 2);
	fixture_free(&fixture);
}

/* Parses `source` with the given -W options applied first, so a group that is
   off by default can be switched on before anything is reported. */
static void parse_with_warnings(Fixture* fixture, const char* source, const char** options, int option_count)
{
	int index;
	fixture_init(fixture, source);
	for (index = 0; index < option_count; index += 1)
	{
		CHECK(diag_apply_warning_option(&fixture->diagnostics, options[index]) == 1);
	}
	parse_translation_unit(&fixture->tokens, &fixture->diagnostics, &fixture->arena, &fixture->options, &fixture->unit);
}

static void test_unused_variable_is_off_until_asked_for(void)
{
	Fixture fixture;
	const char* source = "int f(int a) { int unused_one; return a; }\n";
	const char* all = "all";

	/* Silent by default: an unused local is legal C. */
	parse_with_warnings(&fixture, source, NULL, 0);
	CHECK(fixture.diagnostics.count == 0);
	fixture_free(&fixture);

	parse_with_warnings(&fixture, source, &all, 1);
	CHECK(fixture.diagnostics.warning_count == 1);
	CHECK(find_diagnostic(&fixture.diagnostics, "ddc.sema.unused-variable") != NULL);
	if (fixture.diagnostics.first != NULL)
	{
		CHECK(fixture.diagnostics.first->span.start == (int)(strstr(source, "unused_one") - source));
	}
	fixture_free(&fixture);
}

static void test_unused_parameter_belongs_to_extra(void)
{
	Fixture fixture;
	const char* source = "int f(int ignored) { return 1; }\n";
	const char* options[2];
	options[0] = "all";
	options[1] = "extra";

	/* -Wall does not imply -Wextra, so the parameter stays quiet. */
	parse_with_warnings(&fixture, source, options, 1);
	CHECK(fixture.diagnostics.count == 0);
	fixture_free(&fixture);

	parse_with_warnings(&fixture, source, options, 2);
	CHECK(find_diagnostic(&fixture.diagnostics, "ddc.sema.unused-parameter") != NULL);
	if (fixture.diagnostics.first != NULL)
	{
		/* Reported at the parameter, not at the function name. */
		CHECK(fixture.diagnostics.first->span.start == (int)(strstr(source, "ignored") - source));
	}
	fixture_free(&fixture);
}

static void test_maybe_unused_silences_the_unused_groups(void)
{
	Fixture fixture;
	const char* options[2];
	options[0] = "all";
	options[1] = "extra";
	parse_with_warnings(&fixture,
	                    "int f(int a, [[maybe_unused]] int spare) { [[maybe_unused]] int scratch; return a; }\n",
	                    options, 2);
	CHECK(fixture.diagnostics.count == 0);
	fixture_free(&fixture);
}

static void test_auto_local_is_reported_once(void)
{
	Fixture fixture;
	const char* all = "all";
	/* The declaration must leave one scope entry, not two. */
	parse_with_warnings(&fixture, "int f(void) { auto spare = 1; return 0; }\n", &all, 1);
	CHECK(fixture.diagnostics.warning_count == 1);
	CHECK(fixture.diagnostics.count == 1);
	fixture_free(&fixture);
}

static void test_shadow_is_opt_in(void)
{
	Fixture fixture;
	const char* source = "int value;\nint f(int a) { int value = a; return value; }\n";
	const char* options[2];
	options[0] = "all";
	options[1] = "extra";

	/* Neither -Wall nor -Wextra asks for shadowing: it is legal and often
	   deliberate. */
	parse_with_warnings(&fixture, source, options, 2);
	CHECK(find_diagnostic(&fixture.diagnostics, "ddc.sema.shadowed-declaration") == NULL);
	fixture_free(&fixture);

	options[0] = "shadow";
	parse_with_warnings(&fixture, source, options, 1);
	{
		Diagnostic* diagnostic = find_diagnostic(&fixture.diagnostics, "ddc.sema.shadowed-declaration");
		CHECK(diagnostic != NULL);
		if (diagnostic != NULL)
		{
			CHECK(diagnostic->severity == DIAG_WARNING);
			/* The note points at what is being hidden. */
			CHECK(diagnostic->notes != NULL);
			if (diagnostic->notes != NULL) CHECK(diagnostic->notes->span.start == 4);
		}
	}
	fixture_free(&fixture);
}

static void test_explicitly_enabled_group_still_obeys_werror(void)
{
	Fixture fixture;
	const char* source = "int f(int a) { int unused_one; return a; }\n";
	const char* options[3];
	options[0] = "unused";
	options[1] = "error";
	options[2] = "no-error=unused";

	/* -W<group> enables without pinning the severity, so -Werror promotes it. */
	parse_with_warnings(&fixture, source, options, 2);
	CHECK(fixture.diagnostics.error_count == 1);
	CHECK(fixture.diagnostics.warning_count == 0);
	fixture_free(&fixture);

	/* -Wno-error=<group> is what pins it back to a warning. */
	parse_with_warnings(&fixture, source, options, 3);
	CHECK(fixture.diagnostics.warning_count == 1);
	CHECK(fixture.diagnostics.error_count == 0);
	fixture_free(&fixture);
}

static void test_alignas_sets_the_declared_alignment(void)
{
	Fixture fixture;
	Obj* object;
	fixture_init(&fixture, "alignas(16) int over;\nalignas(double) int by_type;\nint plain;\n"
	                       "struct S { char c; alignas(8) int m; };\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	CHECK(fixture.diagnostics.error_count == 0);
	object = find_object(&fixture.unit, "over");
	CHECK(object != NULL);
	if (object != NULL)
	{
		/* Alignment belongs to the declaration: the shared type is untouched,
		   and alignas never changes a size. */
		CHECK(object->align == 16);
		CHECK(object->type->align == 4);
		CHECK(object->type->size == 4);
	}
	object = find_object(&fixture.unit, "by_type");
	CHECK(object != NULL && object->align == 8);
	/* A declaration without alignas asks for nothing. */
	object = find_object(&fixture.unit, "plain");
	CHECK(object != NULL && object->align == 0);
	CHECK(type_int()->align == 4);
	fixture_free(&fixture);
}

static void test_alignas_constraints_are_reported(void)
{
	Fixture fixture;
	const char* codes[5];
	int index;
	const char* sources[5];
	sources[0] = "alignas(3) int bad;\n";
	sources[1] = "alignas(1) int weak;\n";
	sources[2] = "alignas(32) int huge;\n";
	sources[3] = "typedef alignas(8) int aligned_int;\n";
	sources[4] = "alignas(8) void f(void);\n";
	codes[0] = "ddc.sema.invalid-alignment";
	codes[1] = "ddc.sema.alignment-too-weak";
	codes[2] = "ddc.limit.over-alignment";
	codes[3] = "ddc.sema.unexpected-alignas";
	codes[4] = "ddc.sema.unexpected-alignas";
	for (index = 0; index < 5; index += 1)
	{
		fixture_init(&fixture, sources[index]);
		parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
		CHECK(fixture.diagnostics.error_count > 0);
		CHECK(find_diagnostic(&fixture.diagnostics, codes[index]) != NULL);
		fixture_free(&fixture);
	}
}

static void test_alignas_survives_a_redeclaration(void)
{
	Fixture fixture;
	Obj* object;
	/* A later declaration completes the type but must not drop the alignment
	   an earlier one asked for, and an aligned record declaration must not be
	   read as a conflicting one. */
	fixture_init(&fixture, "alignas(16) char tab[8] = { 1 };\nextern char tab[8];\n"
	                       "alignas(16) int y;\nint y;\n"
	                       "struct S { int a; };\nstruct S rec;\nalignas(16) struct S rec;\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	CHECK(fixture.diagnostics.error_count == 0);
	object = find_object(&fixture.unit, "tab");
	CHECK(object != NULL && object->align == 16);
	object = find_object(&fixture.unit, "y");
	CHECK(object != NULL && object->align == 16);
	object = find_object(&fixture.unit, "rec");
	CHECK(object != NULL && object->align == 16);
	fixture_free(&fixture);
}

static void test_literal_prefixes_are_lexed(void)
{
	Fixture fixture;
	/* u8 str, u str, U str, L str, u8 char, u char, U char, L char, plain. */
	fixture_init(&fixture, "u8\"hi\" u\"hi\" U\"hi\" L\"hi\" u8'A' u'A' U'A' L'A' 'A' u8x u\n");
	CHECK(fixture.diagnostics.error_count == 0);
	CHECK(fixture.tokens.tokens[0].kind == T_STR_LIT);
	CHECK(fixture.tokens.tokens[0].prefix == LIT_PREFIX_U8);
	CHECK(fixture.tokens.tokens[0].string_length == 2);
	CHECK(fixture.tokens.tokens[1].prefix == LIT_PREFIX_U16);
	CHECK(fixture.tokens.tokens[1].string_length == 4);
	CHECK(fixture.tokens.tokens[2].prefix == LIT_PREFIX_U32);
	CHECK(fixture.tokens.tokens[2].string_length == 8);
	CHECK(fixture.tokens.tokens[3].prefix == LIT_PREFIX_WIDE);
	CHECK(fixture.tokens.tokens[3].string_length == 4);
	CHECK(fixture.tokens.tokens[4].kind == T_CHAR_LIT);
	CHECK(fixture.tokens.tokens[4].prefix == LIT_PREFIX_U8);
	CHECK(fixture.tokens.tokens[4].value == 65);
	CHECK(fixture.tokens.tokens[5].prefix == LIT_PREFIX_U16);
	CHECK(fixture.tokens.tokens[6].prefix == LIT_PREFIX_U32);
	CHECK(fixture.tokens.tokens[7].prefix == LIT_PREFIX_WIDE);
	CHECK(fixture.tokens.tokens[8].prefix == LIT_PREFIX_NONE);
	/* A prefix is only a prefix when a quote follows it. */
	CHECK(fixture.tokens.tokens[9].kind == T_IDENT);
	CHECK(strcmp(fixture.tokens.tokens[9].text, "u8x") == 0);
	CHECK(fixture.tokens.tokens[10].kind == T_IDENT);
	CHECK(strcmp(fixture.tokens.tokens[10].text, "u") == 0);
	fixture_free(&fixture);
}

static void test_universal_character_names(void)
{
	Fixture fixture;
	fixture_init(&fixture, "u8\"\\u00e9\" u\"\\U0001f600\" U'\\u00e9' \"\\u00e9\"\n");
	CHECK(fixture.diagnostics.error_count == 0);
	/* UTF-8 renders U+00E9 as two bytes, UTF-16 renders U+1F600 as a surrogate
	   pair, and a plain string is UTF-8 too. */
	CHECK(fixture.tokens.tokens[0].string_length == 2);
	CHECK((unsigned char)fixture.tokens.tokens[0].string_data[0] == 0xc3);
	CHECK((unsigned char)fixture.tokens.tokens[0].string_data[1] == 0xa9);
	CHECK(fixture.tokens.tokens[1].string_length == 4);
	CHECK((unsigned char)fixture.tokens.tokens[1].string_data[0] == 0x3d);
	CHECK((unsigned char)fixture.tokens.tokens[1].string_data[1] == 0xd8);
	CHECK(fixture.tokens.tokens[2].value == 0xe9);
	CHECK(fixture.tokens.tokens[3].string_length == 2);
	fixture_free(&fixture);
}

static void test_literal_prefix_errors(void)
{
	Fixture c11;
	Fixture fixture;

	/* u8 character constants arrived in C23; the string form is C11. */
	fixture_init_std(&c11, "int a = u8'A';\n", LANG_C11);
	CHECK(find_diagnostic(&c11.diagnostics, "ddc.lex.u8-char-requires-c23") != NULL);
	fixture_free(&c11);

	fixture_init(&fixture, "int a = u'\\U0001f600';\n");
	CHECK(find_diagnostic(&fixture.diagnostics, "ddc.lex.multi-unit-char") != NULL);
	fixture_free(&fixture);

	/* A numeric escape names a unit value rather than a character, so it is
	   bounded by the unit and not by Unicode. */
	fixture_init(&fixture, "int a = u8'\\xff'; int b = U'\\xffffffff';\n");
	CHECK(fixture.diagnostics.error_count == 0);
	CHECK(fixture.tokens.tokens[3].value == 255);
	fixture_free(&fixture);

	fixture_init(&fixture, "int a = U'\\ud800';\n");
	CHECK(find_diagnostic(&fixture.diagnostics, "ddc.lex.invalid-universal-character") != NULL);
	fixture_free(&fixture);

	fixture_init(&fixture, "const unsigned short *s = u\"a\" U\"b\";\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	CHECK(find_diagnostic(&fixture.diagnostics, "ddc.sema.mismatched-string-prefix") != NULL);
	fixture_free(&fixture);
}

static void test_floating_literal_range(void)
{
	Fixture fixture;
	fixture_init(&fixture, "double a = 1e308; double b = 1e400; float c = 1e39f; float d = 3e38f;\n");
	CHECK(find_diagnostic(&fixture.diagnostics, "ddc.lex.invalid-number") != NULL);
	CHECK(fixture.diagnostics.error_count == 2);
	fixture_free(&fixture);
}

static void test_c23_keywords_are_standard_gated(void)
{
	Fixture c23;
	Fixture c11;
	fixture_init_std(&c23, "bool b; true; false;", LANG_C23);
	CHECK(c23.tokens.tokens[0].kind == T_KW_BOOL);
	CHECK(c23.tokens.tokens[3].kind == T_KW_TRUE);
	CHECK(c23.tokens.tokens[5].kind == T_KW_FALSE);
	fixture_free(&c23);

	/* In C11 these spellings are ordinary identifiers, so existing sources
	   that use them as names keep working. */
	fixture_init_std(&c11, "bool b; true; false;", LANG_C11);
	CHECK(c11.tokens.tokens[0].kind == T_IDENT);
	CHECK(c11.tokens.tokens[3].kind == T_IDENT);
	CHECK(c11.tokens.tokens[5].kind == T_IDENT);
	fixture_free(&c11);
}

static void test_underscore_spellings_work_in_c11(void)
{
	Fixture fixture;
	fixture_init_std(&fixture, "_Bool b; _Static_assert(1, \"x\"); _Alignof(int);", LANG_C11);
	CHECK(fixture.tokens.tokens[0].kind == T_KW_BOOL);
	CHECK(fixture.tokens.tokens[3].kind == T_KW_STATIC_ASSERT);
	CHECK(fixture.tokens.tokens[10].kind == T_KW_ALIGNOF);
	fixture_free(&fixture);
}

static void test_standard_from_name(void)
{
	LangStandard standard = LANG_C11;
	CHECK(lex_standard_from_name("c23", &standard) == 1 && standard == LANG_C23);
	CHECK(lex_standard_from_name("c2x", &standard) == 1 && standard == LANG_C23);
	CHECK(lex_standard_from_name("c17", &standard) == 1 && standard == LANG_C17);
	CHECK(lex_standard_from_name("c18", &standard) == 1 && standard == LANG_C17);
	CHECK(lex_standard_from_name("c11", &standard) == 1 && standard == LANG_C11);
	CHECK(lex_standard_from_name("c99", &standard) == 0);
	CHECK(lex_standard_from_name("", &standard) == 0);
}

static void test_digit_separators(void)
{
	Fixture fixture;
	Fixture c11;
	fixture_init(&fixture, "1'000'000 0b1010'1010 0xFF'FF 1'234.5 0'7'7");
	CHECK(fixture.diagnostics.error_count == 0);
	CHECK(fixture.tokens.tokens[0].value == 1000000);
	CHECK(fixture.tokens.tokens[1].value == 170);
	CHECK(fixture.tokens.tokens[2].value == 65535);
	CHECK(fixture.tokens.tokens[3].kind == T_FLOAT_LIT);
	CHECK(fixture.tokens.tokens[3].real > 1234.4 && fixture.tokens.tokens[3].real < 1234.6);
	/* Separators are permitted in octal too; 077 is 63. */
	CHECK(fixture.tokens.tokens[4].value == 63);
	fixture_free(&fixture);

	/* A separator is a C23 feature: in C11 the quote starts a character
	   literal instead, so the number ends early. */
	fixture_init_std(&c11, "1'0'", LANG_C11);
	CHECK(c11.tokens.tokens[0].value == 1);
	fixture_free(&c11);
}

static void test_binary_literals(void)
{
	Fixture fixture;
	fixture_init(&fixture, "0b0 0b1 0B1111 0b100000000000000000000000000000000");
	CHECK(fixture.diagnostics.error_count == 0);
	CHECK(fixture.tokens.tokens[0].value == 0);
	CHECK(fixture.tokens.tokens[1].value == 1);
	CHECK(fixture.tokens.tokens[2].value == 15);
	CHECK(fixture.tokens.tokens[3].value == 4294967296ull);
	fixture_free(&fixture);
}

static void test_static_assert_reports_failure(void)
{
	Fixture pass;
	Fixture fail;
	fixture_init(&pass, "static_assert(sizeof(int) == 4, \"ok\");\n");
	parse_translation_unit(&pass.tokens, &pass.diagnostics, &pass.arena, &pass.options, &pass.unit);
	CHECK(pass.diagnostics.error_count == 0);
	fixture_free(&pass);

	fixture_init(&fail, "static_assert(sizeof(int) == 99, \"int is not 99 bytes\");\n");
	parse_translation_unit(&fail.tokens, &fail.diagnostics, &fail.arena, &fail.options, &fail.unit);
	CHECK(fail.diagnostics.error_count == 1);
	CHECK(fail.diagnostics.first != NULL);
	if (fail.diagnostics.first != NULL)
	{
		CHECK(strcmp(fail.diagnostics.first->code, "ddc.sema.static-assert-failed") == 0);
	}
	fixture_free(&fail);
}

static void test_true_false_are_bool(void)
{
	Fixture fixture;
	Obj* object;
	fixture_init(&fixture, "bool flag = true;\nbool other = false;\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	CHECK(fixture.diagnostics.error_count == 0);
	object = find_object(&fixture.unit, "flag");
	CHECK(object != NULL && object->type->kind == TY_BOOL);
	CHECK(object != NULL && object->init_bytes != NULL && object->init_bytes[0] == 1);
	object = find_object(&fixture.unit, "other");
	CHECK(object != NULL && object->init_bytes != NULL && object->init_bytes[0] == 0);
	fixture_free(&fixture);
}

static void test_empty_initializer_zeroes(void)
{
	Fixture fixture;
	Obj* object;
	fixture_init(&fixture, "int table[4] = {};\nstruct P { int a; int b; };\n"
	                       "struct P pair = {};\nint scalar = {};\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	CHECK(fixture.diagnostics.error_count == 0);
	object = find_object(&fixture.unit, "table");
	CHECK(object != NULL && object->init_size == 16);
	if (object != NULL)
	{
		int index;
		int nonzero = 0;
		for (index = 0; index < object->init_size; index += 1)
		{
			if (object->init_bytes[index] != 0) nonzero += 1;
		}
		CHECK(nonzero == 0);
	}
	object = find_object(&fixture.unit, "pair");
	CHECK(object != NULL && object->init_size == 8);
	object = find_object(&fixture.unit, "scalar");
	CHECK(object != NULL && object->init_size == 4);
	fixture_free(&fixture);
}

static void test_label_at_end_of_block(void)
{
	Fixture fixture;
	fixture_init(&fixture, "int f(void) { goto done; done: }\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	CHECK(fixture.diagnostics.error_count == 0);
	fixture_free(&fixture);
}

static void fixture_init_defer(Fixture* fixture, const char* source)
{
	size_t length = strlen(source);
	char* copy = (char*)xmalloc(length + 1);
	memcpy(copy, source, length + 1);
	arena_init(&fixture->arena);
	lang_options_defaults(&fixture->options);
	fixture->options.enable_defer = 1;
	source_file_init(&fixture->file, "test.c", copy, length);
	diag_init(&fixture->diagnostics, &fixture->file);
	memset(&fixture->unit, 0, sizeof(fixture->unit));
	lex_file(&fixture->file, &fixture->diagnostics, &fixture->arena, &fixture->options, &fixture->tokens);
}

static void check_defer_error(const char* source, const char* code)
{
	Fixture fixture;
	Diagnostic* diagnostic;
	int found = 0;
	fixture_init_defer(&fixture, source);
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	for (diagnostic = fixture.diagnostics.first; diagnostic != NULL; diagnostic = diagnostic->next)
	{
		if (strcmp(diagnostic->code, code) == 0) found = 1;
	}
	CHECK(fixture.diagnostics.error_count > 0);
	CHECK(found);
	fixture_free(&fixture);
}

static void test_defer_requires_the_extension(void)
{
	Fixture on;
	Fixture off;
	LangOptions options;
	lang_options_defaults(&options);
	options.enable_defer = 1;
	CHECK(lex_keyword_lookup("defer", 5, &options) == T_KW_DEFER);
	options.enable_defer = 0;
	/* Without -fdefer the spelling stays an identifier, so existing code that
	   uses 'defer' as a name keeps compiling. */
	CHECK(lex_keyword_lookup("defer", 5, &options) == T_IDENT);

	fixture_init_defer(&on, "int f(void) { defer f(); return 0; }");
	parse_translation_unit(&on.tokens, &on.diagnostics, &on.arena, &on.options, &on.unit);
	CHECK(on.diagnostics.error_count == 0);
	fixture_free(&on);

	fixture_init(&off, "int defer = 1;");
	parse_translation_unit(&off.tokens, &off.diagnostics, &off.arena, &off.options, &off.unit);
	CHECK(off.diagnostics.error_count == 0);
	CHECK(find_object(&off.unit, "defer") != NULL);
	fixture_free(&off);
}

static void test_defer_rejects_jumps_out(void)
{
	static const char* sources[] = {"int f(void) { defer { return 1; } return 0; }",
	                                "int f(void) { defer { goto out; } out: return 0; }",
	                                "int f(void) { while (1) { defer { break; } } return 0; }",
	                                "int f(void) { while (1) { defer { continue; } } return 0; }",
	                                "int f(void) { defer { here: return 1; } return 0; }",
	                                "int f(void) { defer { goto here; here: return 1; } return 0; }",
	                                "int f(void) { defer { while (1) { defer break; break; } } return 0; }",
	                                "int f(void) { defer { while (1) { defer continue; break; } } return 0; }",
	                                "int f(void) { defer { outer:; defer { goto outer; } } return 0; }",
	                                "int f(void) { defer { if (0) { return 1; } } return 0; }",
	                                "int f(void) { defer { switch (1) { case 1: return 1; } } return 0; }"};
	int index;
	for (index = 0; index < (int)(sizeof(sources) / sizeof(sources[0])); index += 1)
	{
		check_defer_error(sources[index], "ddc.sema.defer-jump");
	}
}

static void test_defer_rejects_jumps_into_body(void)
{
	static const char* sources[] = {"int f(void) { goto inside; defer { inside:; } return 0; }",
	                                "int f(void) { defer { inside:; } goto inside; return 0; }",
	                                "int f(void) { defer { goto inner; defer { inner:; } } return 0; }",
	                                "int f(void) { defer { goto other; } defer { other:; } return 0; }",
	                                "int f(void) { switch (1) { defer { case 1:; } } return 0; }",
	                                "int f(void) { switch (1) { defer { default:; } } return 0; }"};
	int index;
	for (index = 0; index < (int)(sizeof(sources) / sizeof(sources[0])); index += 1)
	{
		check_defer_error(sources[index], "ddc.sema.defer-jump");
	}
}

static void test_defer_rejects_bypassed_registration(void)
{
	static const char* sources[] = {"int f(void) { goto done; defer f(); done: return 0; }",
	                                "int f(void) { goto done; { defer f(); done:; } return 0; }",
	                                "int f(void) { { goto done; } defer f(); done: return 0; }",
	                                "int f(void) { { defer f(); goto done; } { defer f(); done:; } return 0; }",
	                                "int f(void) { goto done; { defer f(); { done:; } } return 0; }",
	                                "int f(void) { switch (1) { defer f(); case 1:; } return 0; }",
	                                "int f(void) { switch (1) { case 1: defer f(); break; default:; } return 0; }",
	                                "int f(void) { switch (1) { if (1) { defer f(); case 1:; } } return 0; }",
	                                "int f(void) { defer { goto done; defer f(); done:; } return 0; }",
	                                "int f(void) { return 0; goto done; defer f(); done:; }"};
	int index;
	for (index = 0; index < (int)(sizeof(sources) / sizeof(sources[0])); index += 1)
	{
		check_defer_error(sources[index], "ddc.sema.defer-bypass");
	}
}

static void test_defer_validates_label_targets(void)
{
	check_defer_error("int f(void) { defer { goto missing; } return 0; }", "ddc.sema.undefined-label");
	check_defer_error("int f(void) { goto missing; return 0; }", "ddc.sema.undefined-label");
	check_defer_error("int f(void) { defer { same:; } defer { same:; } return 0; }", "ddc.sema.duplicate-label");
	check_defer_error("int f(void) { same:; defer { same:; } return 0; }", "ddc.sema.duplicate-label");
}

static void test_defer_lowers_labels_and_gotos(void)
{
	static const char* sources[] =
		{"int f(int x) { defer { again: x++; if (x < 3) goto again; } if (x) return 1; return 2; }",
	     "int f(int x) { top: if (x) return x; defer f(1); x = 1; goto top; }",
	     "int f(void) { int x = 0; top: defer x++; if (++x < 3) goto top; return x; }",
	     "int f(void) { goto begin; { begin: defer f(); } return 0; }",
	     "int f(void) { goto done; { defer f(); } done: return 0; }",
	     "int f(void) { { defer f(); goto begin; } { begin: defer f(); } return 0; }",
	     "int f(void) { defer { { defer f(); goto end; } end:; } return 0; }",
	     "int f(void) { defer { defer { inner:; } outer:; } return 0; }",
	     "int f(void) { defer defer f(); return 0; }",
	     "int f(int x) { if (x) defer f(0); else defer f(1); return 0; }",
	     "int f(void) { switch (1) { case 1: defer f(); break; } return 0; }",
	     "int f(void) { defer { switch (1) { case 1: break; } } return 0; }"};
	int index;
	for (index = 0; index < (int)(sizeof(sources) / sizeof(sources[0])); index += 1)
	{
		Fixture fixture;
		IrModule module;
		IrFunc* function;
		fixture_init_defer(&fixture, sources[index]);
		CHECK(parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options,
		                             &fixture.unit));
		if (fixture.diagnostics.error_count == 0)
		{
			CHECK(lower_translation_unit(&fixture.unit, &fixture.diagnostics, &fixture.arena, &module));
			for (function = module.functions; function != NULL; function = function->next)
			{
				const char* message = NULL;
				CHECK(ir_verify(function, &message));
			}
			ir_module_free(&module);
		}
		fixture_free(&fixture);
	}
}

static void test_defer_allows_loops_inside_the_body(void)
{
	Fixture fixture;
	size_t length;
	char* copy;
	const char* source = "int f(void) { defer { int i; for (i = 0; i < 2; i += 1) "
						 "{ if (i) break; else continue; } } return 0; }";
	length = strlen(source);
	copy = (char*)xmalloc(length + 1);
	memcpy(copy, source, length + 1);
	arena_init(&fixture.arena);
	lang_options_defaults(&fixture.options);
	fixture.options.enable_defer = 1;
	source_file_init(&fixture.file, "test.c", copy, length);
	diag_init(&fixture.diagnostics, &fixture.file);
	memset(&fixture.unit, 0, sizeof(fixture.unit));
	lex_file(&fixture.file, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.tokens);
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	/* break and continue bound by a loop inside the defer body are fine. */
	CHECK(fixture.diagnostics.error_count == 0);
	fixture_free(&fixture);
}

static void test_noreturn_declarations(void)
{
	Fixture fixture;
	static const char* marked[] = {"early", "late",   "legacy", "old_attribute", "underscored_old", "named",
	                               "first", "second", "typed",  "block",         "definition"};
	static const char* ordinary[] = {"unmarked", "vendor", "argument", "same_type"};
	int index;
	fixture_init(&fixture, "[[noreturn]] void early(void); void early(void);\n"
	                       "void late(void); [[__noreturn__]] void late(void);\n"
	                       "_Noreturn void legacy(void); void legacy(void);\n"
	                       "[[_Noreturn]] void old_attribute(void);\n"
	                       "[[___Noreturn__]] void underscored_old(void);\n"
	                       "void named [[noreturn]] (void), unmarked(void);\n"
	                       "[[noreturn]] void first(void), second(void);\n"
	                       "[[vendor::noreturn]] void vendor(void);\n"
	                       "[[vendor::tag(noreturn)]] void argument(void);\n"
	                       "typedef void Function(void); [[noreturn]] Function typed;\n"
	                       "int caller(void) { { [[noreturn]] void block(void); } return 0; }\n"
	                       "void block(void);\n"
	                       "[[noreturn]] void definition(void) { while (1) {} }\n"
	                       "typeof(early) same_type;\n");
	CHECK(
		parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit));
	for (index = 0; index < (int)(sizeof(marked) / sizeof(marked[0])); index++)
	{
		Obj* function = find_object(&fixture.unit, marked[index]);
		CHECK(function != NULL);
		if (function != NULL) CHECK(function->is_noreturn);
	}
	for (index = 0; index < (int)(sizeof(ordinary) / sizeof(ordinary[0])); index++)
	{
		Obj* function = find_object(&fixture.unit, ordinary[index]);
		CHECK(function != NULL);
		if (function != NULL) CHECK(!function->is_noreturn);
	}
	fixture_free(&fixture);
}

static void test_noreturn_rejects_invalid_attributes(void)
{
	static const char* sources[] = {"[[noreturn]] int object;",
	                                "[[noreturn]] void (*pointer)(void);",
	                                "void (*pointer [[noreturn]])(void);",
	                                "[[noreturn]] typedef void Function(void);",
	                                "void function(void) [[noreturn]];",
	                                "void * [[noreturn]] pointer;",
	                                "int [[noreturn]] function(void);",
	                                "[[noreturn()]] void function(void);",
	                                "[[noreturn(1)]] void function(void);",
	                                "void function([[noreturn]] int parameter);",
	                                "void function([[noreturn]] void callback(void));",
	                                "struct S { [[noreturn]] int field; };",
	                                "struct S { [[noreturn]]; };",
	                                "int function(void) { return sizeof([[noreturn]] int); }",
	                                "[[noreturn]];",
	                                "_Noreturn int object;",
	                                "int function(void) { [[noreturn]]; return 0; }"};
	int index;
	for (index = 0; index < (int)(sizeof(sources) / sizeof(sources[0])); index++)
	{
		check_defer_error(sources[index], "ddc.sema.invalid-noreturn");
	}
}

static void test_intrinsic_immediates(void)
{
	static const char* arguments[] = {"count", "256", "-1", "0x4e"};
	int index;
	for (index = 0; index < (int)(sizeof(arguments) / sizeof(arguments[0])); index += 1)
	{
		Fixture fixture;
		IrModule module;
		Diagnostic* diagnostic;
		char source[256];
		int found = 0;
		snprintf(source, sizeof(source),
		         "__ddc_vector128 _mm_shuffle_epi32(__ddc_vector128 value, int order);"
		         "void run(__ddc_vector128* value, int count) { *value = _mm_shuffle_epi32(*value, %s); (void)count; }",
		         arguments[index]);
		fixture_init(&fixture, source);
		CHECK(parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options,
		                             &fixture.unit));
		lower_translation_unit(&fixture.unit, &fixture.diagnostics, &fixture.arena, &module);
		for (diagnostic = fixture.diagnostics.first; diagnostic != NULL; diagnostic = diagnostic->next)
		{
			if (strcmp(diagnostic->code, "ddc.sema.intrinsic-immediate") == 0) found = 1;
		}
		CHECK(found == (index != 3));
		ir_module_free(&module);
		fixture_free(&fixture);
	}
}

static int count_noreturn_calls(IrFunc* function)
{
	int count = 0;
	int index;
	for (index = 0; index < function->rpo.count; index++)
	{
		IrBlock* block = &function->blocks[function->rpo.data[index]];
		int cursor;
		for (cursor = 0; cursor < block->instructions.count; cursor++)
		{
			IrInst* call = &function->insts[block->instructions.data[cursor]];
			if (call->op != IR_CALL || !(call->flags & IR_FLAG_NORETURN)) continue;
			count++;
			CHECK(cursor + 1 < block->instructions.count);
			if (cursor + 1 < block->instructions.count)
			{
				CHECK(function->insts[block->instructions.data[cursor + 1]].op == IR_UNREACHABLE);
			}
			CHECK(cursor + 2 == block->instructions.count);
		}
	}
	return count;
}

static void test_noreturn_expression_control_flow(void)
{
	static const char* bodies[] = {"return die();",
	                               "return -die();",
	                               "return ~die();",
	                               "return !die();",
	                               "return (short)die();",
	                               "return 5 + die();",
	                               "return die() * 0;",
	                               "return die() == 0;",
	                               "return (die(), ordinary());",
	                               "observe(die()); return 1;",
	                               "int value = die(); return value;",
	                               "int values[2] = {die(), ordinary()}; return values[0];",
	                               "int value = 1; value += die(); return value;",
	                               "int value = 1; value = die(); return value;",
	                               "int values[2]; values[die()] = 5; return 1;",
	                               "if (die()) observe(1); return 1;",
	                               "while (die()) observe(1); return 1;",
	                               "switch (die()) { case 1: observe(1); break; default: observe(2); } return 1;",
	                               "return die() && ordinary();",
	                               "return die() || ordinary();",
	                               "return die() ? ordinary() : ordinary();"};
	int level;
	for (level = 0; level <= 2; level += 2)
	{
		int index;
		for (index = 0; index < (int)(sizeof(bodies) / sizeof(bodies[0])); index++)
		{
			Pipeline pipeline;
			StrBuf source;
			IrFunc* function;
			const char* message = NULL;
			sb_init(&source);
			sb_add(&source, "[[noreturn]] int die(void); int ordinary(void); void observe(int);"
			                "int f(void) { ");
			sb_add(&source, bodies[index]);
			sb_add(&source, " }");
			function = pipeline_run(&pipeline, source.data, level);
			CHECK(pipeline.fixture.diagnostics.error_count == 0);
			CHECK(function != NULL);
			if (function != NULL)
			{
				CHECK(ir_verify(function, &message));
				CHECK(count_noreturn_calls(function) == 1);
				CHECK(count_op(function, IR_CALL) == 1);
				CHECK(count_op(function, IR_RETURN) == 0);
			}
			pipeline_free(&pipeline);
			sb_free(&source);
		}
	}
}

static void test_noreturn_reachable_alternatives(void)
{
	static const char* bodies[] = {"return value ? die() : 23;",
	                               "return value ? 23 : die();",
	                               "return value && die();",
	                               "return value || die();",
	                               "if (value) die(); return 23;",
	                               "return (value ? die() : 3) + 20;",
	                               "observe(value ? die() : 23); return 23;",
	                               "if (value) goto done; die(); done: return 23;"};
	int level;
	for (level = 0; level <= 2; level += 2)
	{
		int index;
		for (index = 0; index < (int)(sizeof(bodies) / sizeof(bodies[0])); index++)
		{
			Pipeline pipeline;
			StrBuf source;
			IrFunc* function;
			const char* message = NULL;
			sb_init(&source);
			sb_add(&source, "[[noreturn]] int die(void); void observe(int); int f(int value) {");
			sb_add(&source, bodies[index]);
			sb_add(&source, "}");
			function = pipeline_run(&pipeline, source.data, level);
			CHECK(pipeline.fixture.diagnostics.error_count == 0);
			if (function != NULL)
			{
				CHECK(ir_verify(function, &message));
				CHECK(count_noreturn_calls(function) == 1);
				CHECK(count_op(function, IR_RETURN) == 1);
			}
			pipeline_free(&pipeline);
			sb_free(&source);
		}
	}
}

static void test_noreturn_redeclarations_and_pointers(void)
{
	Pipeline pipeline;
	IrFunc* function;
	int level;
	const char* source = "int die(void); int ordinary(void);"
						 "int direct(void) { return die(); }"
						 "[[noreturn]] int die(void); int die(void);"
						 "int address(void) { return (&die)(); }"
						 "int dereference(void) { return (*die)(); }"
						 "int block(void) { _Noreturn int stop(void); return stop(); }"
						 "int stop(void);"
						 "typedef int (*Pointer)(void);"
						 "int indirect(Pointer pointer) { return pointer(); }"
						 "int reassigned(void) { Pointer pointer = die; pointer = ordinary; return pointer(); }"
						 "int both(int value) { return value ? die() : die(); }"
						 "int unevaluated(void) { return sizeof(die()); }"
						 "[[noreturn]] Pointer make(void);"
						 "int callable(void) { return make()(); }";
	for (level = 0; level <= 2; level += 2)
	{
		function = pipeline_run(&pipeline, source, level);
		CHECK(pipeline.fixture.diagnostics.error_count == 0);
		for (; function != NULL; function = function->next)
		{
			const char* message = NULL;
			int indirect = strcmp(function->name, "indirect") == 0 || strcmp(function->name, "reassigned") == 0;
			int unevaluated = strcmp(function->name, "unevaluated") == 0;
			int calls = unevaluated ? 0 : (strcmp(function->name, "both") == 0 ? 2 : 1);
			CHECK(ir_verify(function, &message));
			CHECK(count_op(function, IR_CALL) == calls);
			CHECK(count_noreturn_calls(function) == (indirect ? 0 : calls));
			CHECK(count_op(function, IR_RETURN) == (indirect || unevaluated ? 1 : 0));
		}
		pipeline_free(&pipeline);
	}
}

static void test_noreturn_preserves_effects_and_skips_cleanup(void)
{
	static const char* sources[] = {"[[noreturn]] int die(void); void observe(int); int state;"
	                                "int f(void) { defer observe(1); state = 5; return die() * 0; }",
	                                "[[noreturn]] void die(void); void observe(int); int state;"
	                                "void f(void) { defer observe(1); state = 5; die(); observe(2); }"};
	int level;
	CHECK(!ir_is_pure(IR_CALL));
	for (level = 0; level <= 2; level += 2)
	{
		int index;
		for (index = 0; index < (int)(sizeof(sources) / sizeof(sources[0])); index++)
		{
			Fixture fixture;
			IrModule module;
			IrFunc* function;
			OptOptions options;
			OptStats stats;
			fixture_init_defer(&fixture, sources[index]);
			CHECK(parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options,
			                             &fixture.unit));
			CHECK(lower_translation_unit(&fixture.unit, &fixture.diagnostics, &fixture.arena, &module));
			opt_defaults(&options, level);
			memset(&stats, 0, sizeof(stats));
			opt_module(&module, &options, &stats);
			for (function = module.functions; function != NULL; function = function->next)
			{
				const char* message = NULL;
				CHECK(ir_verify(function, &message));
				CHECK(count_noreturn_calls(function) == 1);
				CHECK(count_op(function, IR_CALL) == 1);
				CHECK(count_op(function, IR_STORE) == 1);
				CHECK(count_op(function, IR_RETURN) == 0);
			}
			ir_module_free(&module);
			fixture_free(&fixture);
		}
	}
}

static void test_typeof_resolves_types(void)
{
	Fixture fixture;
	Obj* object;
	fixture_init(&fixture, "int values[4];\nconst int locked = 1;\n"
	                       "typeof(values) copy;\ntypeof(int) plain;\n"
	                       "typeof(locked) still_const;\ntypeof_unqual(locked) writable;\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	CHECK(fixture.diagnostics.error_count == 0);
	/* typeof preserves array type: it does not decay to a pointer. */
	object = find_object(&fixture.unit, "copy");
	CHECK(object != NULL && object->type->kind == TY_ARRAY);
	CHECK(object != NULL && object->type->size == 16);
	object = find_object(&fixture.unit, "plain");
	CHECK(object != NULL && object->type->kind == TY_INT);
	object = find_object(&fixture.unit, "still_const");
	CHECK(object != NULL && object->type->is_const == 1);
	/* typeof_unqual strips the qualifiers. */
	object = find_object(&fixture.unit, "writable");
	CHECK(object != NULL && object->type->is_const == 0);
	fixture_free(&fixture);
}

static void test_auto_infers_from_initialiser(void)
{
	Fixture fixture;
	Obj* function;
	Obj* local;
	fixture_init(&fixture, "int table[4];\n"
	                       "int f(void) { auto a = 1; auto b = 2.5; auto c = table; "
	                       "auto d = 3u; return a; }\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	CHECK(fixture.diagnostics.error_count == 0);
	function = find_object(&fixture.unit, "f");
	CHECK(function != NULL);
	if (function != NULL)
	{
		int seen = 0;
		for (local = function->locals; local != NULL; local = local->next)
		{
			if (local->name == NULL) continue;
			if (strcmp(local->name, "a") == 0)
			{
				CHECK(local->type->kind == TY_INT);
				seen += 1;
			}
			else if (strcmp(local->name, "b") == 0)
			{
				CHECK(local->type->kind == TY_DOUBLE);
				seen += 1;
			}
			else if (strcmp(local->name, "c") == 0)
			{
				/* auto decays an array, unlike typeof. */
				CHECK(local->type->kind == TY_PTR);
				seen += 1;
			}
			else if (strcmp(local->name, "d") == 0)
			{
				CHECK(local->type->kind == TY_UINT);
				seen += 1;
			}
		}
		CHECK(seen == 4);
	}
	fixture_free(&fixture);
}

static void test_auto_requires_an_initialiser(void)
{
	Fixture fixture;
	fixture_init(&fixture, "int f(void) { auto a; return 0; }\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	CHECK(fixture.diagnostics.error_count == 1);
	CHECK(fixture.diagnostics.first != NULL);
	if (fixture.diagnostics.first != NULL)
	{
		CHECK(strcmp(fixture.diagnostics.first->code, "ddc.sema.auto-needs-initialiser") == 0);
	}
	fixture_free(&fixture);
}

static void test_auto_is_a_storage_class_in_c11(void)
{
	Fixture fixture;
	Obj* function;
	Obj* local;
	/* Before C23 `auto x = 1;` declares an int, not an inferred type. */
	fixture_init_std(&fixture, "int f(void) { auto x = 1; return x; }\n", LANG_C11);
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	CHECK(fixture.diagnostics.error_count == 0);
	function = find_object(&fixture.unit, "f");
	CHECK(function != NULL);
	if (function != NULL)
	{
		for (local = function->locals; local != NULL; local = local->next)
		{
			if (local->name != NULL && strcmp(local->name, "x") == 0)
			{
				CHECK(local->type->kind == TY_INT);
			}
		}
	}
	fixture_free(&fixture);
}

static void test_nullptr_is_a_null_pointer_constant(void)
{
	Fixture fixture;
	Obj* object;
	fixture_init(&fixture, "int *p = nullptr;\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	CHECK(fixture.diagnostics.error_count == 0);
	object = find_object(&fixture.unit, "p");
	CHECK(object != NULL && object->type->kind == TY_PTR);
	if (object != NULL && object->init_bytes != NULL)
	{
		int index;
		int nonzero = 0;
		for (index = 0; index < object->init_size; index += 1)
		{
			if (object->init_bytes[index] != 0) nonzero += 1;
		}
		CHECK(nonzero == 0);
	}
	fixture_free(&fixture);
}

static void test_attributes_are_accepted_and_unknown_ones_warn(void)
{
	Fixture known;
	Fixture unknown;
	fixture_init(&known, "[[maybe_unused]] int a;\n[[deprecated]] int b;\n"
	                     "[[nodiscard]] int f(void);\n[[vendor::thing]] int c;\n");
	parse_translation_unit(&known.tokens, &known.diagnostics, &known.arena, &known.options, &known.unit);
	CHECK(known.diagnostics.error_count == 0);
	CHECK(known.diagnostics.warning_count == 0);
	CHECK(find_object(&known.unit, "a") != NULL);
	CHECK(find_object(&known.unit, "c") != NULL);
	fixture_free(&known);

	/* C23 requires an unrecognised attribute to be ignored, so this is a
	   warning in an opt-out group rather than an error. */
	fixture_init(&unknown, "[[frobnicate]] int a;\n");
	parse_translation_unit(&unknown.tokens, &unknown.diagnostics, &unknown.arena, &unknown.options, &unknown.unit);
	CHECK(unknown.diagnostics.error_count == 0);
	CHECK(unknown.diagnostics.warning_count == 1);
	CHECK(unknown.diagnostics.first != NULL);
	if (unknown.diagnostics.first != NULL)
	{
		CHECK(strcmp(unknown.diagnostics.first->code, "ddc.sema.unknown-attribute") == 0);
		CHECK(unknown.diagnostics.first->group != NULL && strcmp(unknown.diagnostics.first->group, "attributes") == 0);
	}
	fixture_free(&unknown);
}

static void test_designated_initialisers(void)
{
	Fixture fixture;
	Obj* object;
	fixture_init(&fixture, "struct P { int x; int y; int z; };\n"
	                       "int sparse[8] = {[2] = 22, [5] = 55, [0] = 1};\n"
	                       "int inferred[] = {[4] = 9};\n"
	                       "struct P named = {.y = 20, .x = 10};\n"
	                       "int overridden[2] = {[0] = 1, [0] = 7};\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	CHECK(fixture.diagnostics.error_count == 0);

	object = find_object(&fixture.unit, "sparse");
	CHECK(object != NULL && object->init_size == 32);
	if (object != NULL)
	{
		CHECK(object->init_bytes[0] == 1);
		CHECK(object->init_bytes[8] == 22);
		CHECK(object->init_bytes[20] == 55);
		CHECK(object->init_bytes[4] == 0);
	}
	/* A designator past the end extends an array of unspecified length. */
	object = find_object(&fixture.unit, "inferred");
	CHECK(object != NULL && object->type->length == 5);
	object = find_object(&fixture.unit, "named");
	CHECK(object != NULL && object->init_bytes[0] == 10 && object->init_bytes[4] == 20);
	/* A later designator for the same position wins. */
	object = find_object(&fixture.unit, "overridden");
	CHECK(object != NULL && object->init_bytes[0] == 7);
	fixture_free(&fixture);
}

static void test_designator_errors(void)
{
	static const char* sources[] = {"int a[3] = {[5] = 1};", "struct P { int x; };\nstruct P p = {.nope = 1};",
	                                "int b[3] = {.x = 1};", "struct P { int x; };\nstruct P q = {[0] = 1};",
	                                "int c[3] = {[-1] = 1};"};
	int index;
	for (index = 0; index < 5; index += 1)
	{
		Fixture fixture;
		fixture_init(&fixture, sources[index]);
		parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
		CHECK(fixture.diagnostics.error_count > 0);
		fixture_free(&fixture);
	}
}

/* An object larger than an int holds is reported, never laid out as an
   incomplete type with a one-byte image. */
static void test_object_size_limit(void)
{
	static const char* too_large[] = {
		"char a[2147483648];\n",
		"int b[0x40000000] = {1, 2};\n",
		"char c[2][0x40000000][2];\n",
		"struct S { char x[0x7fffffff]; char y; } s;\n",
		"struct T { char x[0x40000000]; char y[0x40000000]; };\n",
		"unsigned long long n = sizeof(char[3000000000]);\n",
		"char d[] = {[2147483647] = 1};\n",
		"int e[] = {[0x20000000] = 1};\n",
		"void f(void) { char g[0x80000000]; }\n",
	};
	int index;
	for (index = 0; index < (int)(sizeof(too_large) / sizeof(too_large[0])); index += 1)
	{
		int count = parse_error_count(too_large[index], "ddc.limit.object-size");
		CHECK(count == 1);
		if (count != 1) printf("  source: %s", too_large[index]);
	}
	CHECK(parse_error_count("int n[-1];\n", "ddc.sema.negative-array-size") == 1);
	CHECK(parse_error_count("void f(void) { int n[-2]; }\n", "ddc.sema.negative-array-size") == 1);
	CHECK(parse_error_count("typedef char Fits[2147483647];\nstruct F { char x[0x7ffffff0]; int y; };\n", NULL) == 0);
}

static void test_compound_literals(void)
{
	Fixture fixture;
	Obj* function;
	fixture_init(&fixture, "struct P { int x; int y; };\n"
	                       "int *global = (int[]){7, 8, 9};\n"
	                       "int f(void) { return (struct P){1, 2}.y; }\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	CHECK(fixture.diagnostics.error_count == 0);
	/* A file-scope compound literal becomes a static object with an image. */
	CHECK(find_object(&fixture.unit, "global") != NULL);
	function = find_object(&fixture.unit, "f");
	CHECK(function != NULL);
	if (function != NULL)
	{
		Obj* local;
		int literals = 0;
		for (local = function->locals; local != NULL; local = local->next)
		{
			if (local->is_compound_literal) literals += 1;
		}
		CHECK(literals == 1);
	}
	fixture_free(&fixture);
}

static void test_generic_selection(void)
{
	Fixture fixture;
	Obj* object;
	/* A character constant has type int, so a char association needs a char
	   lvalue to select it. */
	fixture_init(&fixture, "char letter;\n"
	                       "int a = _Generic(1, int: 10, double: 20, default: 30);\n"
	                       "int b = _Generic(1.0, int: 10, double: 20, default: 30);\n"
	                       "int c = _Generic(letter, int: 10, char: 40, default: 30);\n"
	                       "int d = _Generic('x', int: 10, char: 40, default: 30);\n"
	                       "int e = _Generic(1u, int: 10, default: 30);\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	CHECK(fixture.diagnostics.error_count == 0);
	object = find_object(&fixture.unit, "a");
	CHECK(object != NULL && object->init_bytes[0] == 10);
	object = find_object(&fixture.unit, "b");
	CHECK(object != NULL && object->init_bytes[0] == 20);
	object = find_object(&fixture.unit, "c");
	CHECK(object != NULL && object->init_bytes[0] == 40);
	object = find_object(&fixture.unit, "d");
	CHECK(object != NULL && object->init_bytes[0] == 10);
	object = find_object(&fixture.unit, "e");
	CHECK(object != NULL && object->init_bytes[0] == 30);
	fixture_free(&fixture);
}

static void test_generic_errors(void)
{
	static const char* sources[] = {"int f(void) { double d = 1.0; return _Generic(d, int: 1, char: 2); }",
	                                "int f(void) { int i = 0; return _Generic(i, int: 1, int: 2, default: 3); }",
	                                "int f(void) { int i = 0; return _Generic(i, default: 1, default: 2); }"};
	static const char* codes[] = {"ddc.sema.generic-no-match", "ddc.sema.generic-duplicate-type",
	                              "ddc.sema.generic-duplicate-default"};
	int index;
	for (index = 0; index < 3; index += 1)
	{
		Fixture fixture;
		fixture_init(&fixture, sources[index]);
		parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
		CHECK(fixture.diagnostics.error_count > 0);
		CHECK(fixture.diagnostics.first != NULL);
		if (fixture.diagnostics.first != NULL)
		{
			CHECK(strcmp(fixture.diagnostics.first->code, codes[index]) == 0);
		}
		fixture_free(&fixture);
	}
}

static void test_constexpr_objects(void)
{
	Fixture fixture;
	Obj* object;
	fixture_init(&fixture, "constexpr int limit = 8;\nconstexpr int doubled = limit * 2;\n"
	                       "int table[limit];\nint wide[doubled];\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	CHECK(fixture.diagnostics.error_count == 0);
	/* A constexpr object is usable as an array bound, so it must have been
	   substituted as a constant rather than emitted as an object. */
	object = find_object(&fixture.unit, "table");
	CHECK(object != NULL && object->type->length == 8);
	object = find_object(&fixture.unit, "wide");
	CHECK(object != NULL && object->type->length == 16);
	fixture_free(&fixture);
}

static void test_constexpr_requires_a_constant(void)
{
	Fixture missing;
	Fixture variable;
	fixture_init(&missing, "constexpr int a;\n");
	parse_translation_unit(&missing.tokens, &missing.diagnostics, &missing.arena, &missing.options, &missing.unit);
	CHECK(missing.diagnostics.error_count > 0);
	CHECK(missing.diagnostics.first != NULL);
	if (missing.diagnostics.first != NULL)
	{
		CHECK(strcmp(missing.diagnostics.first->code, "ddc.sema.constexpr-needs-initialiser") == 0);
	}
	fixture_free(&missing);

	fixture_init(&variable, "int runtime;\nconstexpr int a = runtime;\n");
	parse_translation_unit(&variable.tokens, &variable.diagnostics, &variable.arena, &variable.options, &variable.unit);
	CHECK(variable.diagnostics.error_count > 0);
	fixture_free(&variable);
}

static void test_enum_fixed_underlying_type(void)
{
	Fixture fixture;
	Type* found;
	fixture_init(&fixture, "enum Colour : unsigned char { RED, GREEN, BLUE };\n"
	                       "enum Wide : long long { HUGE = 5000000000 };\n"
	                       "enum Plain { A, B };\n"
	                       "enum Colour colour;\nenum Wide wide;\nenum Plain plain;\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	CHECK(fixture.diagnostics.error_count == 0);
	found = find_object(&fixture.unit, "colour") != NULL ? find_object(&fixture.unit, "colour")->type : NULL;
	CHECK(found != NULL && found->size == 1);
	CHECK(found != NULL && found->has_fixed_underlying == 1);
	CHECK(found != NULL && found->is_unsigned == 1);
	found = find_object(&fixture.unit, "wide") != NULL ? find_object(&fixture.unit, "wide")->type : NULL;
	CHECK(found != NULL && found->size == 8);
	/* An enumeration without a fixed underlying type keeps the default. */
	found = find_object(&fixture.unit, "plain") != NULL ? find_object(&fixture.unit, "plain")->type : NULL;
	CHECK(found != NULL && found->size == 4);
	CHECK(found != NULL && found->has_fixed_underlying == 0);
	fixture_free(&fixture);
}

static void test_enum_underlying_must_be_integer(void)
{
	Fixture fixture;
	fixture_init(&fixture, "enum Bad : double { X };\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	CHECK(fixture.diagnostics.error_count > 0);
	CHECK(fixture.diagnostics.first != NULL);
	if (fixture.diagnostics.first != NULL)
	{
		CHECK(strcmp(fixture.diagnostics.first->code, "ddc.sema.enum-underlying-type") == 0);
	}
	fixture_free(&fixture);
}

static void test_unreachable_terminates_a_block(void)
{
	Pipeline pipeline;
	IrFunc* function = pipeline_run(&pipeline, "int f(int x) { if (x) return 1; unreachable(); }", 0);
	CHECK(pipeline.fixture.diagnostics.error_count == 0);
	CHECK(count_op(function, IR_UNREACHABLE) == 1);
	pipeline_free(&pipeline);
}

/* Runs the lexer and preprocessor over `source`, then returns the token
   spelling at `index` in the expanded stream. */
static void pp_fixture(Fixture* fixture, const char* source)
{
	TokenStream expanded;
	IncludePaths includes;
	fixture_init(fixture, source);
	memset(&expanded, 0, sizeof(expanded));
	includes.paths = NULL;
	includes.count = 0;
	pp_run(&fixture->tokens, &fixture->file, &fixture->diagnostics, &fixture->arena, &fixture->options, &includes,
	       &expanded);
	free(fixture->tokens.tokens);
	fixture->tokens = expanded;
}

static void test_preprocessor_object_macros(void)
{
	Fixture fixture;
	pp_fixture(&fixture, "#define LIMIT 10\n#define NAME LIMIT\nint a = NAME;\n");
	CHECK(fixture.diagnostics.error_count == 0);
	/* int a = 10 ; EOF */
	CHECK(fixture.tokens.count == 6);
	CHECK(fixture.tokens.tokens[3].kind == T_INT_LIT);
	CHECK(fixture.tokens.tokens[3].value == 10);
	fixture_free(&fixture);
}

static void test_preprocessor_keyword_named_macro(void)
{
	Fixture fixture;
	/* Keywords exist only after preprocessing: bool here is int. */
	pp_fixture(&fixture, "#define bool int\n#define true 1\nbool a = true;\n");
	CHECK(fixture.diagnostics.error_count == 0);
	CHECK(fixture.tokens.count == 6);
	CHECK(fixture.tokens.tokens[0].kind == T_KW_INT);
	CHECK(fixture.tokens.tokens[3].kind == T_INT_LIT && fixture.tokens.tokens[3].value == 1);
	fixture_free(&fixture);
}

static void test_preprocessor_target_macros(void)
{
	Fixture fixture;
	pp_fixture(&fixture, "#if defined(_WIN32) && defined(_WIN64) && defined(__x86_64__) && !defined(__DOS__)\n"
	                     "int windows;\n#endif\n");
	CHECK(fixture.diagnostics.error_count == 0);
	CHECK(fixture.tokens.count == 4);
	fixture_free(&fixture);
}

static void test_preprocessor_function_macros(void)
{
	Fixture fixture;
	Obj* object;
	pp_fixture(&fixture, "#define SQUARE(x) ((x) * (x))\nint a = SQUARE(3);\n");
	CHECK(fixture.diagnostics.error_count == 0);
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	CHECK(fixture.diagnostics.error_count == 0);
	object = find_object(&fixture.unit, "a");
	CHECK(object != NULL && object->init_bytes != NULL && object->init_bytes[0] == 9);
	fixture_free(&fixture);
}

static void test_member_qualifiers(void)
{
	static const char* invalid[] = {
		"int f(void) { const int n = 0; n = 1; return n; }",
		"struct S { int a[1]; }; int f(const struct S* p) { return ++p->a[0]; }",
		"struct S { struct { const int i; }; }; void f(struct S* p, struct S* q) { *p = *q; }",
		"typedef int Row[1]; int f(void) { const Row r = {0}; r[0] = 1; return r[0]; }",
	};
	Pipeline pipeline;
	IrFunc* function = pipeline_run(&pipeline,
	                                "struct S { struct { int i; }; int a[1]; };"
	                                "int f(volatile struct S* p) { p->i = 1; return p->i - p->i + p->a[0]; }",
	                                2);
	int loads = 0;
	int stores = 0;
	int index;
	if (function != NULL)
	{
		for (index = 0; index < function->block_count; index += 1)
		{
			const IntVec* insts = &function->blocks[index].instructions;
			int cursor;
			for (cursor = 0; cursor < insts->count; cursor += 1)
			{
				const IrInst* inst = &function->insts[insts->data[cursor]];
				if (!(inst->flags & IR_FLAG_VOLATILE)) continue;
				if (inst->op == IR_LOAD) loads += 1;
				if (inst->op == IR_STORE) stores += 1;
			}
		}
	}
	CHECK(loads == 3 && stores == 1);
	pipeline_free(&pipeline);
	for (index = 0; index < (int)(sizeof(invalid) / sizeof(invalid[0])); index += 1)
	{
		Fixture fixture;
		fixture_init(&fixture, invalid[index]);
		CHECK(!parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options,
		                              &fixture.unit));
		CHECK(find_diagnostic(&fixture.diagnostics, "ddc.type.not-assignable") != NULL);
		fixture_free(&fixture);
	}
}

/* Walks `count` notes of `diagnostic` and checks each message in turn. */
static void check_notes(Diagnostic* diagnostic, const char** messages, int count)
{
	Diagnostic* note = diagnostic != NULL ? diagnostic->notes : NULL;
	int index;
	for (index = 0; index < count; index += 1)
	{
		CHECK(note != NULL);
		if (note == NULL) return;
		CHECK(strcmp(note->message, messages[index]) == 0);
		note = note->next;
	}
	CHECK(note == NULL);
}

static void test_macro_backtrace_records_the_chain(void)
{
	Fixture fixture;
	Diagnostic* diagnostic;
	const char* expected[2];
	expected[0] = "in expansion of macro 'BAD_SHIFT'";
	expected[1] = "'BAD_SHIFT' is defined here";
	pp_fixture(&fixture, "#define BAD_SHIFT(x) ((x) << \"no\")\nint f(int a) { return BAD_SHIFT(a); }\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	diagnostic = find_diagnostic(&fixture.diagnostics, "ddc.type.invalid-shift-operand");
	CHECK(diagnostic != NULL);
	check_notes(diagnostic, expected, 2);
	if (diagnostic != NULL && diagnostic->notes != NULL)
	{
		/* The fault is reported where the macro was used, and the backtrace
		   carries the definition. */
		CHECK(diagnostic->notes->span.start == diagnostic->span.start);
		CHECK(diagnostic->notes->next->span.start == 8);
	}
	fixture_free(&fixture);
}

static void test_macro_backtrace_reports_nested_expansions(void)
{
	Fixture fixture;
	Diagnostic* diagnostic;
	const char* expected[4];
	expected[0] = "in expansion of macro 'INNER'";
	expected[1] = "'INNER' is defined here";
	expected[2] = "in expansion of macro 'OUTER'";
	expected[3] = "'OUTER' is defined here";
	pp_fixture(&fixture, "#define INNER(x) ((x) << \"no\")\n#define OUTER(x) INNER(x)\n"
	                     "int f(int a) { return OUTER(a); }\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	diagnostic = find_diagnostic(&fixture.diagnostics, "ddc.type.invalid-shift-operand");
	CHECK(diagnostic != NULL);
	/* The chain reads from the innermost macro outwards. */
	check_notes(diagnostic, expected, 4);
	fixture_free(&fixture);
}

static void test_macro_backtrace_keeps_only_what_is_certain(void)
{
	Fixture fixture;
	Diagnostic* diagnostic;
	const char* expected[2];
	expected[0] = "in expansion of macro 'PAIR'";
	expected[1] = "'PAIR' is defined here";
	/* Two expansions of BAD share the offset, and PAIR contributes tokens of
	   its own there too, so only the step every token agrees on is reported. */
	pp_fixture(&fixture, "#define BAD(x) ((x) << \"no\")\n#define PAIR(x) (BAD(x) + BAD(x))\n"
	                     "int f(int a) { return PAIR(a); }\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	diagnostic = find_diagnostic(&fixture.diagnostics, "ddc.type.invalid-shift-operand");
	CHECK(diagnostic != NULL);
	check_notes(diagnostic, expected, 2);
	fixture_free(&fixture);
}

static void test_macro_argument_keeps_its_own_position(void)
{
	Fixture fixture;
	Diagnostic* diagnostic;
	const char* source = "#define USE(x) ((x) + 1)\nint f(void) { return USE(missing); }\n";
	/* An argument is text the user wrote at the call, so a fault in it is
	   reported there and carries no backtrace. */
	pp_fixture(&fixture, source);
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	diagnostic = find_diagnostic(&fixture.diagnostics, "ddc.sema.undeclared-identifier");
	CHECK(diagnostic != NULL);
	if (diagnostic != NULL)
	{
		CHECK(diagnostic->span.start == (int)(strstr(source, "missing") - source));
		CHECK(diagnostic->notes == NULL);
	}
	fixture_free(&fixture);
}

static void test_macro_defined_at_the_end_of_an_include(void)
{
	Fixture fixture;
	const char* path = "unit_tail_define.h";
	FILE* header = fopen(path, "wb");
	CHECK(header != NULL);
	if (header == NULL) return;
	/* The #define is the last thing in the file, so the EOF token follows it
	   directly and must not become part of the macro body. */
	fputs("#define TAIL 7", header);
	fclose(header);
	pp_fixture(&fixture, "#include \"unit_tail_define.h\"\nint a = TAIL;\n");
	remove(path);
	CHECK(fixture.diagnostics.error_count == 0);
	/* int a = 7 ; EOF — using the macro must not end the translation unit. */
	CHECK(fixture.tokens.count == 6);
	if (fixture.tokens.count == 6)
	{
		CHECK(fixture.tokens.tokens[3].kind == T_INT_LIT);
		CHECK(fixture.tokens.tokens[3].value == 7);
		CHECK(fixture.tokens.tokens[4].kind == T_SEMI);
	}
	fixture_free(&fixture);
}

static void test_expansion_table_merges_divergent_chains(void)
{
	Fixture fixture;
	DiagExpansion outer;
	DiagExpansion first;
	DiagExpansion second;
	fixture_init(&fixture, "int a;\n");
	outer.outer = NULL;
	outer.macro = "OUTER";
	outer.use = 10;
	outer.definition = 0;
	first.outer = &outer;
	first.macro = "FIRST";
	first.use = 10;
	first.definition = 2;
	second = first;
	second.macro = "SECOND";

	diag_register_expansion(&fixture.diagnostics, 10, &first);
	CHECK(diag_expansion_at(&fixture.diagnostics, 10) == &first);
	/* A second, different chain at the same offset falls back to the step they
	   agree on rather than guessing between them. */
	diag_register_expansion(&fixture.diagnostics, 10, &second);
	CHECK(diag_expansion_at(&fixture.diagnostics, 10) == &outer);
	/* An offset with nothing registered has no backtrace. */
	CHECK(diag_expansion_at(&fixture.diagnostics, 11) == NULL);
	CHECK(diag_expansion_at(&fixture.diagnostics, -1) == NULL);

	/* Registrations that describe the same step keep their detail, whichever
	   row they landed in. */
	diag_register_expansion(&fixture.diagnostics, 20, &first);
	diag_register_expansion(&fixture.diagnostics, 21, &outer);
	diag_register_expansion(&fixture.diagnostics, 20, &first);
	CHECK(diag_expansion_at(&fixture.diagnostics, 20) == &first);
	fixture_free(&fixture);
}

static void test_no_fix_is_offered_inside_a_macro_expansion(void)
{
	Fixture fixture;
	Diagnostic* diagnostic;
	/* The ';' is missing after a macro expansion, so the only position ddc
	   could edit lies inside the '#define'. It offers nothing rather than
	   rewriting the macro. */
	pp_fixture(&fixture, "#define VALUE 1\nint f(void) { int a = VALUE\n    return a; }\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	diagnostic = find_diagnostic(&fixture.diagnostics, "ddc.parse.expected-token");
	CHECK(diagnostic != NULL);
	if (diagnostic != NULL) CHECK(diagnostic->fixes == NULL);
	fixture_free(&fixture);
}

static void test_no_fix_is_offered_inside_a_macro_invocation(void)
{
	Fixture fixture;
	Diagnostic* diagnostic;
	/* The last token of the expansion is the argument, which keeps its own
	   position — inside the call. An insertion there would produce 'USE(a;)'. */
	pp_fixture(&fixture, "#define USE(x) (void)x\nvoid g(int);\n"
	                     "void f(int a) { USE(a)\n    g(a); }\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	diagnostic = find_diagnostic(&fixture.diagnostics, "ddc.parse.expected-token");
	CHECK(diagnostic != NULL);
	if (diagnostic != NULL) CHECK(diagnostic->fixes == NULL);
	fixture_free(&fixture);
}

static void test_no_fix_is_offered_after_a_pasted_token(void)
{
	Fixture fixture;
	Diagnostic* diagnostic;
	/* A pasted token's length describes the concatenation rather than a range
	   of source, so nothing may be positioned relative to it. */
	pp_fixture(&fixture, "#define CAT(a,b) a##b\nint CAT(foo,bar)\n");
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	diagnostic = find_diagnostic(&fixture.diagnostics, "ddc.parse.expected-token");
	CHECK(diagnostic != NULL);
	if (diagnostic != NULL) CHECK(diagnostic->fixes == NULL);
	fixture_free(&fixture);
}

static void test_preprocessor_name_without_parens_is_not_expanded(void)
{
	Fixture fixture;
	/* A function-like macro name not followed by '(' stays an identifier. */
	pp_fixture(&fixture, "#define F(x) 1\nint F;\n");
	CHECK(fixture.diagnostics.error_count == 0);
	CHECK(fixture.tokens.tokens[1].kind == T_IDENT);
	CHECK(strcmp(fixture.tokens.tokens[1].text, "F") == 0);
	fixture_free(&fixture);
}

static void test_preprocessor_stringify_and_paste(void)
{
	Fixture fixture;
	pp_fixture(&fixture, "#define STR(x) #x\n#define XSTR(x) STR(x)\n#define V 7\n"
	                     "#define CAT(a, b) a##b\n"
	                     "char *direct = STR(V);\nchar *indirect = XSTR(V);\nint CAT(my, var);\n");
	CHECK(fixture.diagnostics.error_count == 0);
	{
		int index;
		int found_direct = 0;
		int found_indirect = 0;
		int found_pasted = 0;
		for (index = 0; index < fixture.tokens.count; index += 1)
		{
			Token* token = &fixture.tokens.tokens[index];
			if (token->kind == T_STR_LIT && token->string_data != NULL)
			{
				/* # does not expand its operand; an extra level does. */
				if (strcmp(token->string_data, "V") == 0) found_direct = 1;
				if (strcmp(token->string_data, "7") == 0) found_indirect = 1;
			}
			if (token->kind == T_IDENT && token->text != NULL && strcmp(token->text, "myvar") == 0)
			{
				found_pasted = 1;
			}
		}
		CHECK(found_direct == 1);
		CHECK(found_indirect == 1);
		CHECK(found_pasted == 1);
	}
	fixture_free(&fixture);
}

static void test_preprocessor_conditionals(void)
{
	Fixture fixture;
	Obj* object;
	pp_fixture(&fixture, "#define V 3\n"
	                     "#if V == 1\nint a = 10;\n#elif V == 2\nint a = 20;\n"
	                     "#elif V == 3\nint a = 30;\n#else\nint a = 40;\n#endif\n"
	                     "#ifdef V\nint b = 1;\n#else\nint b = 2;\n#endif\n"
	                     "#ifndef NOPE\nint c = 1;\n#else\nint c = 2;\n#endif\n"
	                     "#if defined(V) && !defined(NOPE)\nint d = 1;\n#else\nint d = 2;\n#endif\n");
	CHECK(fixture.diagnostics.error_count == 0);
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	CHECK(fixture.diagnostics.error_count == 0);
	object = find_object(&fixture.unit, "a");
	CHECK(object != NULL && object->init_bytes[0] == 30);
	object = find_object(&fixture.unit, "b");
	CHECK(object != NULL && object->init_bytes[0] == 1);
	object = find_object(&fixture.unit, "c");
	CHECK(object != NULL && object->init_bytes[0] == 1);
	object = find_object(&fixture.unit, "d");
	CHECK(object != NULL && object->init_bytes[0] == 1);
	fixture_free(&fixture);
}

static void test_preprocessor_nested_conditionals(void)
{
	Fixture fixture;
	Obj* object;
	pp_fixture(&fixture, "#define V 3\n#if V > 1\n#  if V > 2\nint a = 2;\n"
	                     "#  else\nint a = 1;\n#  endif\n#else\nint a = 0;\n#endif\n");
	CHECK(fixture.diagnostics.error_count == 0);
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	object = find_object(&fixture.unit, "a");
	CHECK(object != NULL && object->init_bytes[0] == 2);
	fixture_free(&fixture);
}

static void test_preprocessor_conditional_depth(dd_test* t)
{
	StrBuf source;
	int active;
	sb_init(&source);
	for (active = 0; active < 2; active += 1)
	{
		int excess;
		for (excess = 0; excess < 2; excess += 1)
		{
			Fixture fixture;
			int depth;
			sb_clear(&source);
			sb_add(&source, active ? "#if 1\n" : "#if 0\n");
			for (depth = 1; depth < 256 + excess; depth += 1) sb_add(&source, "#if 1\n");
			for (depth = 0; depth < 256 + excess; depth += 1) sb_add(&source, "#endif\n");
			sb_add(&source, "int answer = 42;\n");
			pp_fixture(&fixture, source.data);
			if (excess == 0)
			{
				DD_EXPECT(t, fixture.diagnostics.error_count == 0);
				DD_EXPECT(t, parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena,
				                                    &fixture.options, &fixture.unit));
				DD_EXPECT(t, find_object(&fixture.unit, "answer") != NULL);
			}
			else
			{
				const Diagnostic* diagnostic = fixture.diagnostics.first;
				DD_EXPECT(t, fixture.diagnostics.fatal && fixture.diagnostics.error_count == 1);
				DD_EXPECT(t, diagnostic != NULL && strcmp(diagnostic->code, "ddc.pp.conditional-depth") == 0 &&
				                 diagnostic->span.start == 256 * 6);
			}
			fixture_free(&fixture);
		}
	}
	sb_free(&source);
}

static void test_preprocessor_undef_and_redefine(void)
{
	Fixture fixture;
	pp_fixture(&fixture, "#define V 1\n#undef V\n#ifdef V\nint bad;\n#endif\n"
	                     "#define V 2\nint a = V;\n");
	CHECK(fixture.diagnostics.error_count == 0);
	{
		int index;
		int saw_bad = 0;
		for (index = 0; index < fixture.tokens.count; index += 1)
		{
			if (fixture.tokens.tokens[index].text != NULL && strcmp(fixture.tokens.tokens[index].text, "bad") == 0)
			{
				saw_bad = 1;
			}
		}
		CHECK(saw_bad == 0);
	}
	fixture_free(&fixture);
}

static void test_preprocessor_recursion_terminates(void)
{
	Fixture fixture;
	/* Blue paint: the inner name must not be expanded again. */
	pp_fixture(&fixture, "#define X X + 1\n#define A B\n#define B A\nint a = X;\nint b = A;\n");
	CHECK(fixture.diagnostics.error_count == 0);
	CHECK(fixture.tokens.count > 0);
	fixture_free(&fixture);
}

static void test_preprocessor_variadic_macros(void)
{
	Fixture fixture;
	pp_fixture(&fixture, "#define CALL(f, ...) f(__VA_ARGS__)\n"
	                     "#define OPT(f, ...) f(0 __VA_OPT__(,) __VA_ARGS__)\n"
	                     "int a = CALL(g, 1, 2);\nint b = OPT(h);\nint c = OPT(h, 9);\n");
	CHECK(fixture.diagnostics.error_count == 0);
	{
		int index;
		int commas_after_zero = 0;
		for (index = 0; index + 1 < fixture.tokens.count; index += 1)
		{
			if (fixture.tokens.tokens[index].kind == T_INT_LIT && fixture.tokens.tokens[index].value == 0 &&
			    fixture.tokens.tokens[index + 1].kind == T_COMMA)
			{
				commas_after_zero += 1;
			}
		}
		/* __VA_OPT__ contributes the comma only for the call that has a
		   variadic argument. */
		CHECK(commas_after_zero == 1);
	}
	fixture_free(&fixture);
}

static void test_preprocessor_predefined_macros(void)
{
	Fixture fixture;
	Obj* object;
	pp_fixture(&fixture, "int a = __STDC__;\nint b = __STDC_VERSION__ >= 202311L;\n"
	                     "int c = __LINE__;\n");
	CHECK(fixture.diagnostics.error_count == 0);
	parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
	object = find_object(&fixture.unit, "a");
	CHECK(object != NULL && object->init_bytes[0] == 1);
	object = find_object(&fixture.unit, "b");
	CHECK(object != NULL && object->init_bytes[0] == 1);
	object = find_object(&fixture.unit, "c");
	CHECK(object != NULL && object->init_bytes[0] == 3);
	fixture_free(&fixture);
}

static void test_preprocessor_errors(void)
{
	static const char* sources[] = {"#include \"definitely-not-there.h\"\n", "#error something went wrong\n",
	                                "#endif\n", "#frobnicate\n", "#if 1\n"};
	static const char* codes[] = {"ddc.pp.include-not-found", "ddc.pp.error-directive", "ddc.pp.unbalanced-conditional",
	                              "ddc.pp.unknown-directive", "ddc.pp.unbalanced-conditional"};
	int index;
	for (index = 0; index < 5; index += 1)
	{
		Fixture fixture;
		pp_fixture(&fixture, sources[index]);
		CHECK(fixture.diagnostics.error_count > 0);
		CHECK(fixture.diagnostics.first != NULL);
		if (fixture.diagnostics.first != NULL)
		{
			CHECK(strcmp(fixture.diagnostics.first->code, codes[index]) == 0);
		}
		fixture_free(&fixture);
	}
}

static void test_sse2_opt_in(void)
{
	const char* source = "int sum(int *p, int n) { int s = 0; int i; for (i = 0; i < n; i++) s += p[i]; return s; }\n"
						 "int dot(int *a, int *b, int n) { int s = 0; int i; for (i = 0; i < n; i++) s += a[i] * b[i]; "
						 "return s; }\n"
						 "int vmax(int *p, int n) { int m = p[0]; int i; for (i = 0; i < n; i++) if (p[i] > m) m = "
						 "p[i]; return m; }\n"
						 "void saxpy(float *y, float *x, float a, int n) { int i; for (i = 0; i < n; i++) y[i] += a * "
						 "x[i]; }\n";
	int enable;
	for (enable = 0; enable <= 1; enable += 1)
	{
		Fixture fixture;
		IrModule module;
		OptOptions opt;
		OptStats stats;
		StrBuf output;
		fixture_init(&fixture, source);
		parse_translation_unit(&fixture.tokens, &fixture.diagnostics, &fixture.arena, &fixture.options, &fixture.unit);
		CHECK(fixture.diagnostics.error_count == 0);
		ir_module_init(&module, &fixture.arena);
		CHECK(lower_translation_unit(&fixture.unit, &fixture.diagnostics, &fixture.arena, &module));
		opt_defaults(&opt, 2);
		CHECK(opt.vectorize_sse2 == 0);
		opt.vectorize_sse2 = enable;
		memset(&stats, 0, sizeof(stats));
		opt_module(&module, &opt, &stats);
		sb_init(&output);
		CHECK(x64_generate(&module, &fixture.unit, &fixture.diagnostics, &output));
		CHECK(fixture.diagnostics.error_count == 0);
		if (!enable)
		{
			CHECK(strstr(output.data, "paddd") == NULL);
			CHECK(strstr(output.data, "movdqu") == NULL);
		}
		else
		{
			CHECK(strstr(output.data, "paddd") != NULL);
			CHECK(strstr(output.data, "movdqu") != NULL);
			CHECK(strstr(output.data, "pmuludq") != NULL);
			CHECK(strstr(output.data, "pcmpgtd") != NULL);
			CHECK(strstr(output.data, "addps") != NULL);
			CHECK(strstr(output.data, "mulps") != NULL);
			/* Pure SSE2 only: never emit SSE4.1 instructions. */
			CHECK(strstr(output.data, "pmulld") == NULL);
			CHECK(strstr(output.data, "pmaxsd") == NULL);
			CHECK(strstr(output.data, "pminsd") == NULL);
		}
		sb_clear(&output);
		CHECK(x64_generate_object(&module, &fixture.unit, &fixture.diagnostics, &output));
		CHECK(fixture.diagnostics.error_count == 0);
		CHECK(output.count > 0);
		sb_free(&output);
		ir_module_free(&module);
		fixture_free(&fixture);
	}
}

static void run_core_tests(dd_test* t)
{
	core_test = t;
	test_size_limits();
	test_long_functions();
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
	test_egraph_wrapping_arithmetic();
	test_egraph_refuses_undefined_folds();
	test_egraph_budget();
	test_strength_reduction();
	test_optimiser_budget();
	test_algebraic_identities();
	test_constant_propagation();
	test_signed_division_by_minus_one();
	test_loop_invariant_hoisting();
	test_optimiser_reduces_cost();
	test_address_selection();
	test_global_relocation_emission();
	test_address_displacements();
	test_address_spills();
	test_register_coalescing();
	test_direct_coff_scope();
	test_sse2_opt_in();
	test_select_types();
	test_select_optimisation();
	test_direct_ir_rejections();
	test_memory_and_frames();
	test_float_boolean_conversion();
	test_diagnostic_accumulation();
	test_diagnostic_ordering();
	test_diagnostic_spans_and_labels();
	test_diagnostic_fixes();
	test_diagnostic_fix_rendering();
	test_parse_suggests_missing_semicolon();
	test_parse_suggests_the_other_member_operator();
	test_parse_offers_no_fix_for_an_unknown_member();
	test_parse_recovers_without_cascades();
	test_parse_checks_enumerator_values();
	test_literal_values_and_sizes();
	test_constant_faults_are_reported_where_evaluated();
	test_parse_rejects_duplicate_case_labels();
	test_parse_checks_type_specifiers();
	test_parse_resynchronises_after_errors();
	test_parse_generic_enum_compatibility();
	test_parse_rejects_incomplete_members();
	test_macro_backtrace_records_the_chain();
	test_macro_backtrace_reports_nested_expansions();
	test_macro_backtrace_keeps_only_what_is_certain();
	test_macro_argument_keeps_its_own_position();
	test_macro_defined_at_the_end_of_an_include();
	test_expansion_table_merges_divergent_chains();
	test_no_fix_is_offered_inside_a_macro_expansion();
	test_no_fix_is_offered_inside_a_macro_invocation();
	test_no_fix_is_offered_after_a_pasted_token();
	test_diagnostic_error_limit();
	test_diagnostic_flush_clears();
	test_diagnostic_warning_groups();
	test_diagnostic_warning_options();
	test_diagnostic_suppress_all();
	test_unused_variable_is_off_until_asked_for();
	test_unused_parameter_belongs_to_extra();
	test_maybe_unused_silences_the_unused_groups();
	test_auto_local_is_reported_once();
	test_shadow_is_opt_in();
	test_explicitly_enabled_group_still_obeys_werror();
	test_alignas_sets_the_declared_alignment();
	test_alignas_constraints_are_reported();
	test_alignas_survives_a_redeclaration();
	test_literal_prefixes_are_lexed();
	test_universal_character_names();
	test_literal_prefix_errors();
	test_floating_literal_range();
	test_c23_keywords_are_standard_gated();
	test_underscore_spellings_work_in_c11();
	test_standard_from_name();
	test_digit_separators();
	test_binary_literals();
	test_static_assert_reports_failure();
	test_true_false_are_bool();
	test_empty_initializer_zeroes();
	test_label_at_end_of_block();
	test_defer_requires_the_extension();
	test_defer_rejects_jumps_out();
	test_defer_rejects_jumps_into_body();
	test_defer_rejects_bypassed_registration();
	test_defer_validates_label_targets();
	test_defer_lowers_labels_and_gotos();
	test_defer_allows_loops_inside_the_body();
	test_noreturn_declarations();
	test_noreturn_rejects_invalid_attributes();
	test_intrinsic_immediates();
	test_noreturn_expression_control_flow();
	test_noreturn_reachable_alternatives();
	test_noreturn_redeclarations_and_pointers();
	test_noreturn_preserves_effects_and_skips_cleanup();
	test_typeof_resolves_types();
	test_auto_infers_from_initialiser();
	test_auto_requires_an_initialiser();
	test_auto_is_a_storage_class_in_c11();
	test_nullptr_is_a_null_pointer_constant();
	test_attributes_are_accepted_and_unknown_ones_warn();
	test_designated_initialisers();
	test_designator_errors();
	test_object_size_limit();
	test_compound_literals();
	test_member_qualifiers();
	test_generic_selection();
	test_generic_errors();
	test_constexpr_objects();
	test_constexpr_requires_a_constant();
	test_enum_fixed_underlying_type();
	test_enum_underlying_must_be_integer();
	test_unreachable_terminates_a_block();
	test_preprocessor_object_macros();
	test_preprocessor_keyword_named_macro();
	test_preprocessor_target_macros();
	test_preprocessor_function_macros();
	test_preprocessor_name_without_parens_is_not_expanded();
	test_preprocessor_stringify_and_paste();
	test_preprocessor_conditionals();
	test_preprocessor_nested_conditionals();
	test_preprocessor_undef_and_redefine();
	test_preprocessor_recursion_terminates();
	test_preprocessor_variadic_macros();
	test_preprocessor_predefined_macros();
	test_preprocessor_errors();
	core_test = NULL;
}

static void test_coff(dd_test* t)
{
	DD_EXPECT_EQ_I64(t, 0, run_coff_tests());
}

static void test_x64_encode(dd_test* t)
{
	DD_EXPECT_EQ_I64(t, 0, run_x64_encode_tests());
}

static void test_pp_directives(dd_test* t)
{
	DD_EXPECT_EQ_I64(t, 0, run_pp_directive_tests());
}

static void test_conformance(dd_test* t)
{
	DD_EXPECT_EQ_I64(t, 0, run_conformance_tests());
}

static void test_dos(dd_test* t)
{
	DD_EXPECT_EQ_I64(t, 0, run_dos_tests());
}

static const dd_test_case cases[] = {
	{"expression_depth", test_expression_depth},
	{"else_if_depth", test_else_if_depth},
	{"label_depth", test_label_depth},
	{"elided_initializer_depth", test_elided_initializer_depth},
	{"switch_after_flat_statements", test_switch_after_flat_statements},
	{"conditional_depth", test_preprocessor_conditional_depth},
	{"natural_loop_depth", test_natural_loop_depth},
	{"core", run_core_tests},
	{"coff", test_coff},
	{"x64_encode", test_x64_encode},
	{"pp_directives", test_pp_directives},
	{"conformance", test_conformance},
	{"dos", test_dos},
};

const dd_test_suite ddc_unit_suite = {"ddc", cases, sizeof(cases) / sizeof(cases[0])};
