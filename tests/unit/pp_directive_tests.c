#include "pp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#endif

static int pp_checks_run;
static int pp_checks_failed;

static void pp_check(int condition, const char* expression, int line)
{
	pp_checks_run += 1;
	if (!condition)
	{
		pp_checks_failed += 1;
		printf("FAIL PP directives %s (%s:%d)\n", expression, __FILE__, line);
	}
}

#define PP_CHECK(expression) pp_check((expression) ? 1 : 0, #expression, __LINE__)

typedef struct
{
	Arena arena;
	SourceFile file;
	Diagnostics diagnostics;
	LangOptions options;
	TokenStream raw;
	TokenStream result;
} PPFixture;

static char* fixture_path(const char* name)
{
	const char* source = __FILE__;
	size_t directory = strlen(source);
	StrBuf path;
	while (directory > 0 && source[directory - 1] != '\\' && source[directory - 1] != '/')
	{
		directory -= 1;
	}
	sb_init(&path);
	sb_addn(&path, source, directory);
#ifdef _WIN32
	sb_add(&path, "pp_fixtures\\");
#else
	sb_add(&path, "pp_fixtures/");
#endif
	sb_add(&path, name);
	return path.data;
}

static int fixture_run(PPFixture* fixture, const IncludePaths* includes)
{
	free(fixture->result.tokens);
	memset(&fixture->result, 0, sizeof(fixture->result));
	return pp_run(&fixture->raw, &fixture->file, &fixture->diagnostics, &fixture->arena, &fixture->options, includes,
	              &fixture->result);
}

static void fixture_init_with_paths(PPFixture* fixture, const char* source, const char* name,
                                    const IncludePaths* includes)
{
	char* path = fixture_path(name);
	size_t length = strlen(source);
	char* text = (char*)xmalloc(length + 1);
	memcpy(text, source, length + 1);
	memset(fixture, 0, sizeof(*fixture));
	arena_init(&fixture->arena);
	lang_options_defaults(&fixture->options);
	fixture->options.standard = LANG_C23;
	source_file_init(&fixture->file, path, text, length);
	free(path);
	diag_init(&fixture->diagnostics, &fixture->file);
	lex_preprocessing_file(&fixture->file, &fixture->diagnostics, &fixture->arena, &fixture->options, &fixture->raw);
	fixture_run(fixture, includes);
}

static void fixture_init(PPFixture* fixture, const char* source, const char* name)
{
	fixture_init_with_paths(fixture, source, name, NULL);
}

static void fixture_free(PPFixture* fixture)
{
	free(fixture->raw.tokens);
	free(fixture->result.tokens);
	diag_free(&fixture->diagnostics);
	source_file_free(&fixture->file);
	arena_free(&fixture->arena);
}

static Token* find_token(PPFixture* fixture, const char* name, int occurrence)
{
	int index;
	for (index = 0; index < fixture->result.count; index += 1)
	{
		Token* token = &fixture->result.tokens[index];
		if (token->kind == T_IDENT && token->text != NULL && strcmp(token->text, name) == 0)
		{
			if (occurrence == 0) return token;
			occurrence -= 1;
		}
	}
	return NULL;
}

static int token_count(PPFixture* fixture, const char* name)
{
	int count = 0;
	while (find_token(fixture, name, count) != NULL) count += 1;
	return count;
}

static void check_location(PPFixture* fixture, const char* marker, int occurrence, unsigned long long line,
                           const char* filename)
{
	Token* token = find_token(fixture, marker, occurrence);
	PP_CHECK(token != NULL);
	if (token == NULL) return;
	PP_CHECK(token + 2 < fixture->result.tokens + fixture->result.count);
	if (token + 2 >= fixture->result.tokens + fixture->result.count) return;
	PP_CHECK(token[1].kind == T_INT_LIT && token[1].value == line);
	PP_CHECK(token[2].kind == T_STR_LIT);
	if (token[2].kind == T_STR_LIT)
	{
		PP_CHECK(strcmp(token[2].string_data, filename) == 0);
	}
}

static void test_line_remaps(void)
{
	PPFixture fixture;
	Token* marker;
	long long line;
	int physical_line;
	int column;
	const char* name;
	fixture_init(&fixture,
	             "initial __LINE__ __FILE__\n"
	             "#define NUMBER 0123\n"
	             "#define FILENAME \"logical.c\"\n"
	             "#define ID(x) x\n"
	             "#define HERE __LINE__\n"
	             "#define WHERE __FILE__\n"
	             "#line ID(NUMBER) FILENAME\n"
	             "mapped HERE WHERE\n"
	             "\n"
	             "blank __LINE__ __FILE__\n"
	             "#line 7\n"
	             "inherited __LINE__ __FILE__\n"
	             "#line __LINE__ __FILE__\n"
	             "builtin_operand __LINE__ __FILE__\n"
	             "#line 2147483647 \"largest.c\"\n"
	             "maximum __LINE__ __FILE__\n"
	             "past_maximum __LINE__ __FILE__\n"
	             "#line 1 \"dir\\\\name\\\".c\"\n"
	             "escaped __LINE__ __FILE__\n"
	             "#line 9 \"\"\n"
	             "empty __LINE__ __FILE__\n",
	             "memory.c");
	PP_CHECK(fixture.diagnostics.error_count == 0);
	check_location(&fixture, "initial", 0, 1, fixture.file.name);
	check_location(&fixture, "mapped", 0, 123, "logical.c");
	check_location(&fixture, "blank", 0, 125, "logical.c");
	check_location(&fixture, "inherited", 0, 7, "logical.c");
	check_location(&fixture, "builtin_operand", 0, 8, "logical.c");
	check_location(&fixture, "maximum", 0, 2147483647ull, "largest.c");
	check_location(&fixture, "past_maximum", 0, 2147483648ull, "largest.c");
	check_location(&fixture, "escaped", 0, 1, "dir\\name\".c");
	check_location(&fixture, "empty", 0, 9, "");
	marker = find_token(&fixture, "mapped", 0);
	PP_CHECK(marker != NULL);
	if (marker != NULL)
	{
		source_file_position(&fixture.file, marker->offset, &physical_line, &column);
		name = source_file_presumed_position(&fixture.file, marker->offset, &line, &column);
		PP_CHECK(physical_line == 8);
		PP_CHECK(line == 123 && column == 1 && strcmp(name, "logical.c") == 0);
		PP_CHECK(strncmp(fixture.file.text + marker->offset, "mapped", 6) == 0);
	}
	PP_CHECK(fixture.file.line_map_count == 6);
	PP_CHECK(fixture_run(&fixture, NULL));
	PP_CHECK(fixture.file.line_map_count == 6);
	check_location(&fixture, "mapped", 0, 123, "logical.c");
	fixture_free(&fixture);
}

static void test_line_conditionals_and_paste(void)
{
	PPFixture fixture;
	fixture_init(&fixture,
	             "#if 0\n"
	             "#line 0 invalid\n"
	             "#line 600 \"wrong.c\"\n"
	             "#endif\n"
	             "#define CAT(a,b) a ## b\n"
	             "#line CAT(2,4) \"pasted.c\"\n"
	             "paste __LINE__ __FILE__\n"
	             "#line 000001\n"
	             "decimal __LINE__ __FILE__\n"
	             "#line 44",
	             "conditional.c");
	PP_CHECK(fixture.diagnostics.error_count == 0);
	check_location(&fixture, "paste", 0, 24, "pasted.c");
	check_location(&fixture, "decimal", 0, 1, "pasted.c");
	PP_CHECK(fixture.file.line_map_count == 3);
	fixture_free(&fixture);
}

static void test_malformed_lines(void)
{
	static const char* operands[] = {"",
	                                 "0",
	                                 "-1",
	                                 "+1",
	                                 "2147483648",
	                                 "18446744073709551617",
	                                 "999999999999999999999999999999999999",
	                                 "0x10",
	                                 "0b10",
	                                 "1u",
	                                 "1L",
	                                 "1.0",
	                                 "1e2",
	                                 "'a'",
	                                 "1'000",
	                                 "1 + 2",
	                                 "NAME",
	                                 "EMPTY",
	                                 "12 NAME",
	                                 "12 L\"wide.c\"",
	                                 "12 u8\"utf8.c\"",
	                                 "12 \"a\" \"b\"",
	                                 "12 \"file.c\" trailing",
	                                 "12 \"a\\0b\"",
	                                 "\"file.c\"",
	                                 "12 @"};
	int index;
	for (index = 0; index < (int)(sizeof(operands) / sizeof(operands[0])); index += 1)
	{
		PPFixture fixture;
		StrBuf source;
		Diagnostic* diagnostic;
		int found = 0;
		sb_init(&source);
		sb_add(&source, "#define EMPTY\n#line ");
		sb_add(&source, operands[index]);
		sb_add(&source, "\nfollowing __LINE__ __FILE__\n");
		fixture_init(&fixture, source.data, "bad-line.c");
		PP_CHECK(fixture.diagnostics.error_count > 0);
		for (diagnostic = fixture.diagnostics.first; diagnostic != NULL; diagnostic = diagnostic->next)
		{
			if (strcmp(diagnostic->code, "ddc.pp.malformed-line") == 0) found = 1;
		}
		PP_CHECK(found);
		PP_CHECK(fixture.file.line_map_count == 0);
		check_location(&fixture, "following", 0, 3, fixture.file.name);
		fixture_free(&fixture);
		sb_free(&source);
	}
}

static void test_line_includes(void)
{
	PPFixture fixture;
	char* outer = fixture_path("line_outer.h");
	char* child = fixture_path("nested/line_child.h");
	fixture_init(&fixture,
	             "#line 200 \"nonexistent/directory/source.c\"\n"
	             "root_before __LINE__ __FILE__\n"
	             "#include \"line_outer.h\"\n"
	             "root_after __LINE__ __FILE__\n"
	             "#include \"line_outer.h\"\n",
	             "line-main.c");
	PP_CHECK(fixture.diagnostics.error_count == 0);
	check_location(&fixture, "root_before", 0, 200, "nonexistent/directory/source.c");
	check_location(&fixture, "root_after", 0, 202, "nonexistent/directory/source.c");
	check_location(&fixture, "outer_physical", 0, 1, outer);
	check_location(&fixture, "outer_physical", 1, 1, outer);
	check_location(&fixture, "outer_before", 0, 30, "nonexistent/outer.c");
	check_location(&fixture, "outer_after", 0, 32, "nonexistent/outer.c");
	check_location(&fixture, "child_physical", 0, 1, child);
	check_location(&fixture, "child_remapped", 0, 80, "child-logical.c");
	PP_CHECK(fixture.diagnostics.file_count == 6);
	PP_CHECK(fixture.diagnostics.files[1]->base != fixture.diagnostics.files[3]->base);
	free(outer);
	free(child);
	fixture_free(&fixture);
}

static void test_pragma_once(void)
{
	PPFixture fixture;
	const char* source = "#if 0\n"
						 "#include \"once_main.h\"\n"
						 "#endif\n"
						 "#include \"once_main.h\"\n"
						 "#include \"./once_main.h\"\n"
						 "#include \"nested/../once_main.h\"\n"
#ifdef _WIN32
						 "#include \"ONCE_MAIN.H\"\n"
						 "#include \"nested\\\\..\\\\once_main.h\"\n"
#endif
						 "#include \"once_inactive.h\"\n"
						 "#include \"once_inactive.h\"\n"
						 "#include \"no_once.h\"\n"
						 "#include \"no_once.h\"\n";
	fixture_init(&fixture, source, "once-driver.c");
	PP_CHECK(fixture.diagnostics.error_count == 0);
	PP_CHECK(token_count(&fixture, "once_marker") == 1);
	PP_CHECK(token_count(&fixture, "inactive_marker") == 2);
	PP_CHECK(token_count(&fixture, "ordinary_marker") == 2);
	PP_CHECK(fixture.diagnostics.file_count == 7);
	PP_CHECK(fixture_run(&fixture, NULL));
	PP_CHECK(token_count(&fixture, "once_marker") == 1);
	PP_CHECK(token_count(&fixture, "inactive_marker") == 2);
	fixture_free(&fixture);
}

static void test_primary_once_and_search_paths(void)
{
	PPFixture fixture;
	char* path = fixture_path("once_primary.h");
	char* text;
	size_t length;
	IncludePaths includes;
	const char* paths[1];
	char* directory = fixture_path("");
	text = read_entire_file(path, &length);
	fixture_init(&fixture, text, "once_primary.h");
	PP_CHECK(fixture.diagnostics.error_count == 0);
	PP_CHECK(token_count(&fixture, "primary_marker") == 1);
	PP_CHECK(fixture.diagnostics.file_count == 2);
	fixture_free(&fixture);
	free(text);
	free(path);

	paths[0] = directory;
	includes.paths = paths;
	includes.count = 1;
	fixture_init_with_paths(&fixture, "#include <once_main.h>\n#include \"./once_main.h\"\n", "search-main.c",
	                        &includes);
	PP_CHECK(fixture.diagnostics.error_count == 0);
	PP_CHECK(fixture_run(&fixture, &includes));
	PP_CHECK(token_count(&fixture, "once_marker") == 1);
	fixture_free(&fixture);
	free(directory);
}

static void test_line_continuations_and_decimal(void)
{
	PPFixture fixture;
	fixture_init(&fixture,
	             "#line 008 \"decimal.c\"\n"
	             "leading_zero __LINE__ __FILE__\n"
	             "#line \\\n"
	             "25 \"continued.c\"\n"
	             "continued __LINE__ __FILE__\n"
	             "#line \\\r\n"
	             "50 \"crlf.c\"\r\n"
	             "crlf __LINE__ __FILE__\r\n"
	             "#line 60 /* a multiline\n"
	             "comment */\n"
	             "commented __LINE__ __FILE__\n"
	             "#define ZERO_LINE 008\n"
	             "#line ZERO_LINE \"macro-zero.c\"\n"
	             "macro_zero __LINE__ __FILE__\n"
	             "#define CAT(a,b) a ## b\n"
	             "#line CAT(00,8)\n"
	             "pasted_zero __LINE__ __FILE__\n"
	             "#li\\\nne 3\\\r\n00 \"split.c\"\n"
	             "split __LINE__ __FILE__\n"
	             "#line 9 /\\\n* comment *\\\r\n/\n"
	             "split_comment __LINE__ __FILE__\n",
	             "continued-physical.c");
	PP_CHECK(fixture.diagnostics.error_count == 0);
	check_location(&fixture, "leading_zero", 0, 8, "decimal.c");
	check_location(&fixture, "continued", 0, 25, "continued.c");
	check_location(&fixture, "crlf", 0, 50, "crlf.c");
	check_location(&fixture, "commented", 0, 60, "crlf.c");
	check_location(&fixture, "macro_zero", 0, 8, "macro-zero.c");
	check_location(&fixture, "pasted_zero", 0, 8, "macro-zero.c");
	check_location(&fixture, "split", 0, 300, "split.c");
	check_location(&fixture, "split_comment", 0, 9, "split.c");
	fixture_free(&fixture);
}

static void test_splice_trivia_and_offsets(void)
{
	PPFixture fixture;
	Token* token;
	int index;
	int found_function_paren = 0;
	int found_punctuator = 0;
	fixture_init(&fixture,
	             "/* prefix */ #define F\\\n(x) x\n"
	             "#define JOINED na\\\r\nme\n"
	             "#define STR(x) #x\n"
	             "// hidden directive \\\r\n"
	             "#error must remain a comment\n"
	             "/* multiline\ncomment */ #line 100 \"trivia.c\"\n"
	             "result F(8)\n"
	             "JOINED\n"
	             "spelling STR(0\\\n08)\n"
	             "number 1\\\r\n23\n"
	             "+\\\n=\n",
	             "splices.c");
	PP_CHECK(fixture.diagnostics.error_count == 0);
	token = find_token(&fixture, "result", 0);
	PP_CHECK(token != NULL && token[1].kind == T_INT_LIT && token[1].value == 8);
	PP_CHECK(find_token(&fixture, "name", 0) != NULL);
	token = find_token(&fixture, "spelling", 0);
	PP_CHECK(token != NULL && token[1].kind == T_STR_LIT);
	if (token != NULL && token[1].kind == T_STR_LIT)
	{
		PP_CHECK(strcmp(token[1].string_data, "008") == 0);
	}
	token = find_token(&fixture, "number", 0);
	PP_CHECK(token != NULL);
	if (token != NULL)
	{
		PP_CHECK(token[1].kind == T_INT_LIT && token[1].value == 123);
		PP_CHECK(token[1].length == 6);
		PP_CHECK(strncmp(fixture.file.text + token[1].offset, "1\\\r\n23", 6) == 0);
	}
	for (index = 0; index < fixture.raw.count; index += 1)
	{
		Token* raw = &fixture.raw.tokens[index];
		if (raw->kind == T_LPAREN && index > 0 && fixture.raw.tokens[index - 1].text != NULL &&
		    strcmp(fixture.raw.tokens[index - 1].text, "F") == 0)
		{
			PP_CHECK(!raw->has_space && !raw->at_line_start);
			found_function_paren = 1;
		}
		if (raw->kind == T_PLUS_ASSIGN)
		{
			PP_CHECK(raw->length == 4);
			PP_CHECK(strncmp(fixture.file.text + raw->offset, "+\\\n=", 4) == 0);
			found_punctuator = 1;
		}
	}
	PP_CHECK(found_function_paren && found_punctuator);
	fixture_free(&fixture);
}

static void lex_only(PPFixture* fixture, const char* source)
{
	size_t length = strlen(source);
	char* text = (char*)xmalloc(length + 1);
	memcpy(text, source, length + 1);
	memset(fixture, 0, sizeof(*fixture));
	arena_init(&fixture->arena);
	lang_options_defaults(&fixture->options);
	fixture->options.standard = LANG_C23;
	source_file_init(&fixture->file, "numbers.c", text, length);
	diag_init(&fixture->diagnostics, &fixture->file);
	lex_file(&fixture->file, &fixture->diagnostics, &fixture->arena, &fixture->options, &fixture->raw);
}

static void test_numeric_token_boundaries(void)
{
	static const char* invalid[] = {"008",
	                                "09",
	                                "0b102",
	                                "0x",
	                                "0b",
	                                "1e",
	                                "1e+",
	                                "0x1p",
	                                "0x1p+",
	                                "12suffix",
	                                "1uu",
	                                "1lll",
	                                "1lL",
	                                "0xE+1",
	                                "1.2.3",
	                                "18446744073709551616",
	                                "0x10000000000000000",
	                                "0x'1",
	                                "1''2",
	                                "1'",
	                                "1'e2"};
	int index;
	for (index = 0; index < (int)(sizeof(invalid) / sizeof(invalid[0])); index += 1)
	{
		PPFixture fixture;
		lex_only(&fixture, invalid[index]);
		PP_CHECK(fixture.diagnostics.error_count == 1);
		PP_CHECK(fixture.raw.count == 2);
		PP_CHECK(fixture.raw.tokens[0].number_error != 0);
		PP_CHECK(strcmp(fixture.raw.tokens[0].text, invalid[index]) == 0);
		PP_CHECK(fixture.raw.tokens[0].length == (int)strlen(invalid[index]));
		fixture_free(&fixture);
	}
	{
		PPFixture fixture;
		lex_only(&fixture, "077 1'000 0b1010'10 0xFF'FF 42ull .5 1. 1e+2 0x1.fp+2");
		PP_CHECK(fixture.diagnostics.error_count == 0);
		PP_CHECK(fixture.raw.count == 10);
		if (fixture.raw.count == 10)
		{
			PP_CHECK(fixture.raw.tokens[0].value == 63);
			PP_CHECK(fixture.raw.tokens[1].value == 1000);
			PP_CHECK(fixture.raw.tokens[2].value == 42);
			PP_CHECK(fixture.raw.tokens[3].value == 65535);
			PP_CHECK(fixture.raw.tokens[4].value == 42);
			PP_CHECK(fixture.raw.tokens[4].is_unsigned && fixture.raw.tokens[4].width == LIT_LLONG);
			PP_CHECK(fixture.raw.tokens[5].real == 0.5);
			PP_CHECK(fixture.raw.tokens[6].real == 1.0);
			PP_CHECK(fixture.raw.tokens[7].real == 100.0);
			PP_CHECK(fixture.raw.tokens[8].real == 7.75);
		}
		fixture_free(&fixture);
	}
}

static void test_deferred_numeric_validation(void)
{
	PPFixture fixture;
	Token* token;
	fixture_init(&fixture,
	             "#define UNUSED 0xE+1\n"
	             "#define STR(x) #x\n"
	             "#if 0\n"
	             "008 12suffix\n"
	             "#endif\n"
	             "stringified STR(008)\n",
	             "deferred.c");
	PP_CHECK(fixture.diagnostics.error_count == 0);
	token = find_token(&fixture, "stringified", 0);
	PP_CHECK(token != NULL && token[1].kind == T_STR_LIT);
	if (token != NULL && token[1].kind == T_STR_LIT)
	{
		PP_CHECK(strcmp(token[1].string_data, "008") == 0);
	}
	fixture_free(&fixture);
	fixture_init(&fixture, "#define BAD 008\nBAD\n", "bad-expanded.c");
	PP_CHECK(fixture.diagnostics.error_count == 1);
	if (fixture.diagnostics.first != NULL)
	{
		PP_CHECK(strcmp(fixture.diagnostics.first->code, "ddc.lex.invalid-digit") == 0);
		PP_CHECK(fixture.diagnostics.first->notes != NULL);
	}
	fixture_free(&fixture);
	fixture_init(&fixture, "#define BAD 008\n#if BAD\n#endif\n", "bad-condition.c");
	PP_CHECK(fixture.diagnostics.error_count == 1);
	fixture_free(&fixture);
	fixture_init(&fixture, "008\n", "bad-ordinary.c");
	PP_CHECK(fixture.diagnostics.error_count == 1);
	fixture_free(&fixture);
}

#ifdef _WIN32
static void test_once_hardlink(void)
{
	PPFixture fixture;
	char* original = fixture_path("once_main.h");
	char* alias = fixture_path("once_hardlink.generated.h");
	int created = CreateHardLinkA(alias, original, NULL) != 0;
	PP_CHECK(created);
	if (created)
	{
		fixture_init(&fixture,
		             "#include \"once_main.h\"\n"
		             "#include \"once_hardlink.generated.h\"\n",
		             "hardlink-main.c");
		PP_CHECK(fixture.diagnostics.error_count == 0);
		PP_CHECK(token_count(&fixture, "once_marker") == 1);
		fixture_free(&fixture);
		PP_CHECK(DeleteFileA(alias) != 0);
	}
	free(original);
	free(alias);
}
#endif

static void test_malformed_pragma_once(void)
{
	PPFixture fixture;
	fixture_init(&fixture, "#pragma once extra\nmarker\n", "memory.c");
	PP_CHECK(fixture.diagnostics.error_count == 1);
	PP_CHECK(fixture.diagnostics.first != NULL);
	if (fixture.diagnostics.first != NULL)
	{
		PP_CHECK(strcmp(fixture.diagnostics.first->code, "ddc.pp.malformed-pragma-once") == 0);
	}
	PP_CHECK(token_count(&fixture, "marker") == 1);
	fixture_free(&fixture);
	fixture_init(&fixture, "#pragma unknown ignored\nmarker\n", "memory.c");
	PP_CHECK(fixture.diagnostics.error_count == 0);
	fixture_free(&fixture);
	fixture_init(&fixture, "#pragma once\n", "nonexistent-once-source.c");
	PP_CHECK(fixture.diagnostics.error_count == 1);
	if (fixture.diagnostics.first != NULL)
	{
		PP_CHECK(strcmp(fixture.diagnostics.first->code, "ddc.pp.file-identity") == 0);
	}
	fixture_free(&fixture);
}

static void test_once_late_recursion(void)
{
	PPFixture fixture;
	Diagnostic* diagnostic;
	int found = 0;
	fixture_init(&fixture, "#include \"once_late.h\"\n", "late-driver.c");
	PP_CHECK(fixture.diagnostics.error_count == 1);
	for (diagnostic = fixture.diagnostics.first; diagnostic != NULL; diagnostic = diagnostic->next)
	{
		if (strcmp(diagnostic->code, "ddc.pp.include-depth") == 0) found = 1;
	}
	PP_CHECK(found);
	fixture_free(&fixture);
}

static char* capture_diagnostics(Diagnostics* diagnostics, DiagFormat format)
{
	const char* path = "pp-directive-diagnostics.generated.out";
	FILE* stream = fopen(path, "wbx");
	char* text;
	size_t length;
	PP_CHECK(stream != NULL);
	if (stream == NULL) return NULL;
	diag_set_format(diagnostics, format);
	diag_flush(diagnostics, stream);
	PP_CHECK(fclose(stream) == 0);
	text = read_entire_file(path, &length);
	PP_CHECK(remove(path) == 0);
	return text;
}

static void add_diagnostic(PPFixture* fixture)
{
	Token* marker = find_token(fixture, "broken", 0);
	Token* earlier = find_token(fixture, "earlier", 0);
	Diagnostic* diagnostic;
	DiagFix* fix;
	PP_CHECK(marker != NULL && earlier != NULL);
	if (marker == NULL || earlier == NULL) return;
	diagnostic = diag_report(&fixture->diagnostics, DIAG_ERROR, "ddc.pp.error-directive", NULL,
	                         diag_span(marker->offset, marker->offset + marker->length), "mapped test diagnostic");
	diag_label(&fixture->diagnostics, diagnostic, diag_point(earlier->offset), "first mapping");
	diag_attach_note(&fixture->diagnostics, diagnostic, diag_point(earlier->offset), "mapped note");
	fix = diag_fix(&fixture->diagnostics, diagnostic, "replace physical token");
	diag_fix_replace(&fixture->diagnostics, fix, diag_span(marker->offset, marker->offset + marker->length),
	                 "repaired");
}

static void test_line_diagnostics(void)
{
	PPFixture fixture;
	char* rendered;
	char* physical;
	StrBuf expected;
	Token* marker;
	fixture_init(&fixture,
	             "#line 40 \"first-logical.c\"\n"
	             "earlier\n"
	             "#line 900 \"second-logical.c\"\n"
	             "  broken\n",
	             "physical.c");
	PP_CHECK(fixture.diagnostics.error_count == 0);
	physical = fixture.file.name;
	add_diagnostic(&fixture);
	rendered = capture_diagnostics(&fixture.diagnostics, DIAG_FORMAT_TEXT);
	if (rendered != NULL)
	{
		PP_CHECK(strstr(rendered, "second-logical.c(900,3): error: mapped test diagnostic") != NULL);
		PP_CHECK(strstr(rendered, "first-logical.c(40,1): first mapping") != NULL);
		PP_CHECK(strstr(rendered, "first-logical.c(40,1): note: mapped note") != NULL);
		PP_CHECK(strstr(rendered, "    broken\n    ^~~~~~") != NULL);
		sb_init(&expected);
		sb_add(&expected, physical);
		sb_add(&expected, "(4,3): replace with \"repaired\"");
		PP_CHECK(strstr(rendered, expected.data) != NULL);
		sb_free(&expected);
		free(rendered);
	}
	add_diagnostic(&fixture);
	rendered = capture_diagnostics(&fixture.diagnostics, DIAG_FORMAT_JSON);
	if (rendered != NULL)
	{
		PP_CHECK(strstr(rendered, "\"file\":\"second-logical.c\"") != NULL);
		PP_CHECK(strstr(rendered, "\"physicalFile\":") != NULL);
		marker = find_token(&fixture, "broken", 0);
		if (marker != NULL)
		{
			sb_init(&expected);
			sb_addf(&expected, "\"start\":{\"line\":900,\"column\":3,\"offset\":%d}", marker->offset);
			PP_CHECK(strstr(rendered, expected.data) != NULL);
			sb_clear(&expected);
			sb_addf(&expected, "\"start\":{\"line\":4,\"column\":3,\"offset\":%d}", marker->offset);
			PP_CHECK(strstr(rendered, expected.data) != NULL);
			sb_free(&expected);
		}
		PP_CHECK(strstr(rendered, "\"replacement\":\"repaired\"") != NULL);
		free(rendered);
	}
	fixture_free(&fixture);
}

static void test_line_lexical_diagnostics(void)
{
	PPFixture fixture;
	char* rendered;
	fixture_init(&fixture, "#line 55 \"lexical.c\"\n@\n", "lexical-physical.c");
	PP_CHECK(fixture.diagnostics.error_count == 1);
	rendered = capture_diagnostics(&fixture.diagnostics, DIAG_FORMAT_TEXT);
	if (rendered != NULL)
	{
		PP_CHECK(strstr(rendered, "lexical.c(55,1): error: unexpected character '@'") != NULL);
		free(rendered);
	}
	fixture_free(&fixture);
}

/* An unterminated or empty literal is reported only if its token survives
   preprocessing, so prose in a skipped group may hold an apostrophe. */
static void test_deferred_literal_validation(void)
{
	static const char* expected[][3] = {
		{"x = 'a\n", "(1,5): error: unterminated character literal", "ddc.lex.unterminated-char"},
		{"x = '\n", "(1,5): error: unterminated character literal", "ddc.lex.unterminated-char"},
		{"x = ''\n", "(1,5): error: empty character literal", "ddc.lex.empty-char"},
		{"s = u8\"text\n", "(1,7): error: unterminated string literal", "ddc.lex.unterminated-string"},
		{"#define Q 'q\nQ\n", "(2,1): error: unterminated character literal", "ddc.lex.unterminated-char"},
	};
	PPFixture fixture;
	char* rendered;
	int index;
	fixture_init(&fixture,
	             "#if 0\n"
	             "don't stop: \"half a string\n"
	             "#endif\n"
	             "#define UNUSED 'q\n"
	             "marker\n",
	             "skipped-literal.c");
	PP_CHECK(fixture.diagnostics.error_count == 0);
	PP_CHECK(token_count(&fixture, "marker") == 1);
	fixture_free(&fixture);
	for (index = 0; index < (int)(sizeof(expected) / sizeof(expected[0])); index += 1)
	{
		fixture_init(&fixture, expected[index][0], "literal.c");
		PP_CHECK(fixture.diagnostics.error_count == 1);
		PP_CHECK(fixture.diagnostics.first != NULL && strcmp(fixture.diagnostics.first->code, expected[index][2]) == 0);
		rendered = capture_diagnostics(&fixture.diagnostics, DIAG_FORMAT_TEXT);
		if (rendered != NULL)
		{
			PP_CHECK(strstr(rendered, expected[index][1]) != NULL);
			free(rendered);
		}
		fixture_free(&fixture);
	}
	fixture_init(&fixture, "#line 7 \"name\nmarker\n", "line-literal.c");
	PP_CHECK(fixture.diagnostics.error_count == 2);
	rendered = capture_diagnostics(&fixture.diagnostics, DIAG_FORMAT_TEXT);
	if (rendered != NULL)
	{
		PP_CHECK(strstr(rendered, "unterminated string literal") != NULL);
		PP_CHECK(strstr(rendered, "#line requires") != NULL);
		free(rendered);
	}
	fixture_free(&fixture);
}

/* #if arithmetic is done in intmax_t and uintmax_t (C 6.10.1): an unsigned
   operand makes the comparison, division or shift unsigned. Operations C leaves
   undefined are diagnosed by test_condition_undefined_operations. */
static void test_condition_arithmetic(void)
{
	static const char* true_conditions[] = {
		"-1 > 0u",
		"(0u - 1) > 0",
		"0x8000000000000000 > 0",
		"18446744073709551615u / 2 == 9223372036854775807",
		"0xFFFFFFFFFFFFFFFF == -1",
		"-1 >> 1 == -1",
		"0xFFFFFFFFFFFFFFFF >> 63 == 1",
		"(1 ? -1 : 0u) > 0",
		"0xFFFFFFFF > -1",
		"-1 < 0 && -3 / 2 == -1 && -3 % 2 == -1 && 7u % 4 == 3",
		"9223372036854775807 + 1 < 0",
		"'\\377' < 0 && u'\\xffff' > 0",
	};
	PPFixture fixture;
	int index;
	for (index = 0; index < (int)(sizeof(true_conditions) / sizeof(true_conditions[0])); index += 1)
	{
		StrBuf source;
		sb_init(&source);
		sb_add(&source, "#if ");
		sb_add(&source, true_conditions[index]);
		sb_add(&source, "\nyes\n#else\nno\n#endif\n");
		fixture_init(&fixture, source.data, "condition.c");
		PP_CHECK(fixture.diagnostics.error_count == 0);
		PP_CHECK(token_count(&fixture, "yes") == 1);
		if (token_count(&fixture, "yes") != 1) printf("  condition: %s\n", true_conditions[index]);
		fixture_free(&fixture);
		sb_free(&source);
	}
}

static int diagnostic_count(PPFixture* fixture, const char* code)
{
	int count = 0;
	Diagnostic* walk;
	for (walk = fixture->diagnostics.first; walk != NULL; walk = walk->next)
	{
		if (walk->severity == DIAG_ERROR && strcmp(walk->code, code) == 0) count += 1;
	}
	return count;
}

/* A controlling expression is one constant expression: anything after it, or a
   punctuator standing as an operand, is an error rather than silently 0. */
static void test_condition_trailing_tokens(void)
{
	static const char* malformed[] = {"0 1", "1 0", "(1) 2", "1 )", "*", "1 + ]"};
	PPFixture fixture;
	int index;
	for (index = 0; index < (int)(sizeof(malformed) / sizeof(malformed[0])); index += 1)
	{
		StrBuf source;
		sb_init(&source);
		sb_add(&source, "#if ");
		sb_add(&source, malformed[index]);
		sb_add(&source, "\nyes\n#else\nno\n#endif\n");
		fixture_init(&fixture, source.data, "trailing.c");
		PP_CHECK(diagnostic_count(&fixture, "ddc.pp.malformed-condition") >= 1);
		PP_CHECK(token_count(&fixture, "yes") == 0);
		if (token_count(&fixture, "yes") != 0) printf("  selected: %s\n", malformed[index]);
		if (diagnostic_count(&fixture, "ddc.pp.malformed-condition") == 0)
			printf("  condition: %s\n", malformed[index]);
		fixture_free(&fixture);
		sb_free(&source);
	}
	fixture_init(&fixture, "#define ONE 1\n#if ONE && defined(ONE) && !defined TWO\nyes\n#endif\n", "trailing.c");
	PP_CHECK(fixture.diagnostics.error_count == 0);
	PP_CHECK(token_count(&fixture, "yes") == 1);
	fixture_free(&fixture);
}

/* A shift or division that C leaves undefined is reported in #if, at intmax_t's
   width, and so is a decimal literal too large for any signed type. An operand
   that C does not evaluate, after a short-circuit or in an unselected arm, is not
   reported. */
static void test_condition_undefined_operations(void)
{
	static const struct
	{
		const char* condition;
		const char* code;
	} faults[] = {
		{"1 / 0", "ddc.ub.division-by-zero"},
		{"1 % 0", "ddc.ub.division-by-zero"},
		{"1u / 0u", "ddc.ub.division-by-zero"},
		{"1 << 64", "ddc.ub.shift-width"},
		{"1 << -1", "ddc.ub.shift-width"},
		{"1 >> 64", "ddc.ub.shift-width"},
		{"1 << 63", "ddc.ub.shift-overflow"},
		{"-1 << 1", "ddc.ub.shift-overflow"},
		{"(-9223372036854775807 - 1) / -1", "ddc.ub.division-overflow"},
		{"(-9223372036854775807 - 1) % -1", "ddc.ub.division-overflow"},
		{"18446744073709551615", "ddc.lex.invalid-number"},
		{"9223372036854775808", "ddc.lex.invalid-number"},
	};
	static const char* unevaluated[] = {
		"0 && (1 / 0)",      "1 || (1 << 64)", "1 ? 2 : (1 / 0)",
		"0 ? (1 << 64) : 2", "1u << 63 != 0",  "0xFFFFFFFFFFFFFFFF / 2 == 9223372036854775807",
	};
	PPFixture fixture;
	int index;
	for (index = 0; index < (int)(sizeof(faults) / sizeof(faults[0])); index += 1)
	{
		StrBuf source;
		sb_init(&source);
		sb_add(&source, "#if ");
		sb_add(&source, faults[index].condition);
		sb_add(&source, "\nyes\n#endif\n");
		fixture_init(&fixture, source.data, "undefined.c");
		PP_CHECK(fixture.diagnostics.error_count == 1);
		PP_CHECK(diagnostic_count(&fixture, faults[index].code) == 1);
		if (diagnostic_count(&fixture, faults[index].code) != 1) printf("  condition: %s\n", faults[index].condition);
		PP_CHECK(token_count(&fixture, "yes") == 0);
		fixture_free(&fixture);
		sb_free(&source);
	}
	for (index = 0; index < (int)(sizeof(unevaluated) / sizeof(unevaluated[0])); index += 1)
	{
		StrBuf source;
		sb_init(&source);
		sb_add(&source, "#if ");
		sb_add(&source, unevaluated[index]);
		sb_add(&source, "\nyes\n#endif\n");
		fixture_init(&fixture, source.data, "unevaluated.c");
		PP_CHECK(fixture.diagnostics.error_count == 0);
		if (fixture.diagnostics.error_count != 0) printf("  condition: %s\n", unevaluated[index]);
		fixture_free(&fixture);
		sb_free(&source);
	}
	/* A conditional in a skipped group is not evaluated at all. */
	fixture_init(&fixture, "#if 0\n#if 1 / 0\nno\n#endif\n#endif\nyes\n", "skipped.c");
	PP_CHECK(fixture.diagnostics.error_count == 0);
	PP_CHECK(token_count(&fixture, "yes") == 1);
	fixture_free(&fixture);
}

/* An ordinary character constant holds its characters as one integer, the last
   ones that fit, so 'ab' is 0x6162 and 'RIFF' is 0x52494646 in #if, where an
   integer is intmax_t wide. More characters than that keep the last eight, and
   warn. */
static void test_condition_character_constants(void)
{
	static const char* values[] = {
		"'ab' == 24930", "'RIFF' == 0x52494646", "'\\xff\\xff' == 65535", "'a' == 97", "'\\377' == -1",
	};
	PPFixture fixture;
	int index;
	for (index = 0; index < (int)(sizeof(values) / sizeof(values[0])); index += 1)
	{
		StrBuf source;
		sb_init(&source);
		sb_add(&source, "#if ");
		sb_add(&source, values[index]);
		sb_add(&source, "\nyes\n#else\nno\n#endif\n");
		fixture_init(&fixture, source.data, "characters.c");
		PP_CHECK(fixture.diagnostics.count == 0);
		PP_CHECK(token_count(&fixture, "yes") == 1);
		if (token_count(&fixture, "yes") != 1) printf("  condition: %s\n", values[index]);
		fixture_free(&fixture);
		sb_free(&source);
	}
	fixture_init(&fixture, "#if 'abcdefghi' == 0x6263646566676869\nyes\n#endif\n", "characters.c");
	PP_CHECK(fixture.diagnostics.count == 1);
	PP_CHECK(fixture.diagnostics.first != NULL &&
	         strcmp(fixture.diagnostics.first->code, "ddc.lex.multichar-truncated") == 0);
	PP_CHECK(token_count(&fixture, "yes") == 1);
	fixture_free(&fixture);
}

/* A function-like macro takes exactly as many arguments as it names, and a
   variadic one at least as many as precede its '...'. */
static void test_macro_argument_count(void)
{
	static const struct
	{
		const char* source;
		int errors;
	} cases[] = {
		{"#define F(a, b) a b\nF()\n", 1},
		{"#define F(a, b) a b\nF(1)\n", 1},
		{"#define F(a, b) a b\nF(1, 2, 3)\n", 1},
		{"#define F(a, b) a b\nF(1, 2) F(, ) F((1, 2), 3)\n", 0},
		{"#define G() x\nG() G( )\n", 0},
		{"#define G() x\nG(1)\n", 1},
		{"#define H(a) [a]\nH() H(1)\n", 0},
		{"#define H(a) [a]\nH(1, 2)\n", 1},
		{"#define V(a, ...) a\nV() V(1) V(1, 2, 3)\n", 0},
		{"#define W(a, b, ...) a\nW(1)\n", 1},
		{"#define W(a, b, ...) a\nW(1, 2) W(1, 2, 3, 4)\n", 0},
		{"#define U(...) __VA_ARGS__\nU() U(1, 2)\n", 0},
	};
	int index;
	for (index = 0; index < (int)(sizeof(cases) / sizeof(cases[0])); index += 1)
	{
		PPFixture fixture;
		fixture_init(&fixture, cases[index].source, "arity.c");
		PP_CHECK(diagnostic_count(&fixture, "ddc.pp.macro-arguments") == cases[index].errors);
		PP_CHECK(fixture.diagnostics.error_count == cases[index].errors);
		if (fixture.diagnostics.error_count != cases[index].errors) printf("  source: %s", cases[index].source);
		fixture_free(&fixture);
	}
}

/* #error and #warning repeat the text as written: tokens that touch, such as the
   apostrophe in "don't" or an operator, are not pulled apart by spaces. */
static void test_error_directive_text(void)
{
	PPFixture fixture;
	char* rendered;
	fixture_init(&fixture, "#warning it's a+b, f(x)\n#error don't  panic\n", "error-text.c");
	PP_CHECK(fixture.diagnostics.error_count == 1);
	rendered = capture_diagnostics(&fixture.diagnostics, DIAG_FORMAT_TEXT);
	if (rendered != NULL)
	{
		PP_CHECK(strstr(rendered, "warning: it's a+b, f(x)") != NULL);
		PP_CHECK(strstr(rendered, "error: don't  panic") != NULL);
		free(rendered);
	}
	fixture_free(&fixture);
}

/* A directive that is not C is an error, not a guess at what was meant. */
static void test_malformed_directives(void)
{
	static const struct
	{
		const char* source;
		const char* code;
	} cases[] = {
		{"#define F(a b) a\n", "ddc.pp.malformed-define"},
		{"#define F(a, a) a\n", "ddc.pp.malformed-define"},
		{"#define F(a,) a\n", "ddc.pp.malformed-define"},
		{"#define F(1) 1\n", "ddc.pp.malformed-define"},
		{"#if 0\n#else\n#else\n#endif\n", "ddc.pp.unbalanced-conditional"},
		{"#if 0\n#else\n#elif 1\n#endif\n", "ddc.pp.unbalanced-conditional"},
		{"#if 1\n#else\n#else\n#endif\n", "ddc.pp.unbalanced-conditional"},
		{"#if defined(F\n#endif\n", "ddc.pp.malformed-condition"},
		{"#define F 1\n#include F\n", "ddc.pp.malformed-include"},
	};
	int index;
	for (index = 0; index < (int)(sizeof(cases) / sizeof(cases[0])); index += 1)
	{
		PPFixture fixture;
		fixture_init(&fixture, cases[index].source, "directive.c");
		PP_CHECK(diagnostic_count(&fixture, cases[index].code) == 1);
		if (diagnostic_count(&fixture, cases[index].code) != 1) printf("  source: %s", cases[index].source);
		fixture_free(&fixture);
	}
}

int run_pp_directive_tests(void)
{
	pp_checks_run = 0;
	pp_checks_failed = 0;
	test_line_remaps();
	test_line_conditionals_and_paste();
	test_line_continuations_and_decimal();
	test_splice_trivia_and_offsets();
	test_numeric_token_boundaries();
	test_deferred_numeric_validation();
	test_malformed_lines();
	test_line_includes();
	test_pragma_once();
	test_primary_once_and_search_paths();
#ifdef _WIN32
	test_once_hardlink();
#endif
	test_malformed_pragma_once();
	test_once_late_recursion();
	test_line_diagnostics();
	test_line_lexical_diagnostics();
	test_deferred_literal_validation();
	test_condition_arithmetic();
	test_condition_trailing_tokens();
	test_condition_undefined_operations();
	test_condition_character_constants();
	test_macro_argument_count();
	test_error_directive_text();
	test_malformed_directives();
	printf("PP directives: %d checks, %d failures\n", pp_checks_run, pp_checks_failed);
	return pp_checks_failed;
}
