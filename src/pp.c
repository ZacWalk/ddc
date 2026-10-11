/* C preprocessor. See pp.h for the design.

   Expansion uses a pushback stack: a macro's replacement list is pushed back in
   reverse and re-scanned, which is what lets one macro expand into another.
   Recursion is stopped by marking a token that names the macro currently being
   expanded, so `#define X X + 1` terminates. */
#include "pp.h"

#include "constant.h"
#include "crt.h"
#include "target.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PP_MAX_INCLUDE_DEPTH 32
#define MACRO_BUCKETS 1024

typedef struct Macro Macro;

struct Macro
{
	Macro* next;
	const char* name;
	Token* body;
	int body_count;
	const char** params;
	int param_count;
	int name_offset; /* where the macro was defined, for the backtrace */
	int body_start;  /* offsets spanned by the replacement list, or -1 when */
	int body_end;    /* the macro is empty; used to tell body from argument */
	unsigned char is_function_like;
	unsigned char is_variadic;
	unsigned char is_builtin; /* __LINE__ and __FILE__, computed at each use */
};

typedef struct
{
	Token* data;
	int count;
	int capacity;
} TokenBuf;

typedef struct
{
	Token* tokens;
	int count;
	int pos;
} TokenCursor;

typedef struct OnceFile OnceFile;

struct OnceFile
{
	OnceFile* next;
	unsigned long long device;
	unsigned long long number;
};

/* A #pragma pack(push) waiting for its pop. */
typedef struct PackSave PackSave;

struct PackSave
{
	PackSave* next;
	int pack;
};

typedef struct
{
	Diagnostics* diagnostics;
	Arena* arena;
	LangOptions options;
	IncludePaths includes;
	const PPFiles* files; /* NULL: the host file system */
	Macro** macros;       /* MACRO_BUCKETS chains, by name */
	SourceFile* primary;
	OnceFile* once_files;
	PackSave* pack_saves;
	int pack; /* #pragma pack in effect, or 0 */
	LinkLibrary* libraries;
	LinkLibrary* last_library;

	TokenCursor input;
	TokenBuf pushback; /* a stack: the top is the next token */
	int include_depth;
	int expansion_depth; /* macro arguments being expanded, one inside another */
} Preprocessor;

struct PPHideSet
{
	const PPHideSet* next;
	const char* name;
};

static int hidden(const PPHideSet* set, const char* name)
{
	for (; set != NULL; set = set->next)
	{
		if (strcmp(set->name, name) == 0) return 1;
	}
	return 0;
}

static const PPHideSet* hide_add(Preprocessor* pp, const PPHideSet* set, const char* name)
{
	PPHideSet* entry;
	if (hidden(set, name)) return set;
	entry = (PPHideSet*)arena_alloc(pp->arena, sizeof(PPHideSet));
	entry->name = name;
	entry->next = set;
	return entry;
}

/* ------------------------------------------------------------- token buffer */

static void buf_init(TokenBuf* buf)
{
	buf->data = NULL;
	buf->count = 0;
	buf->capacity = 0;
}

static void buf_push(TokenBuf* buf, Token token)
{
	if (buf->count + 1 > buf->capacity)
	{
		buf->capacity = buf->capacity != 0 ? buf->capacity * 2 : 32;
		buf->data = (Token*)xrealloc(buf->data, (size_t)buf->capacity * sizeof(Token));
	}
	buf->data[buf->count] = token;
	buf->count += 1;
}

static void buf_free(TokenBuf* buf)
{
	xfree(buf->data);
	buf_init(buf);
}

/* ------------------------------------------------------------ token helpers */

static Token eof_token(void)
{
	Token token;
	memset(&token, 0, sizeof(token));
	token.kind = T_EOF;
	token.offset = -1;
	token.at_line_start = 1;
	return token;
}

static Token peek_token(Preprocessor* pp)
{
	if (pp->pushback.count > 0) return pp->pushback.data[pp->pushback.count - 1];
	if (pp->input.pos < pp->input.count) return pp->input.tokens[pp->input.pos];
	return eof_token();
}

static Token next_token(Preprocessor* pp)
{
	if (pp->pushback.count > 0)
	{
		pp->pushback.count -= 1;
		return pp->pushback.data[pp->pushback.count];
	}
	if (pp->input.pos < pp->input.count)
	{
		Token token = pp->input.tokens[pp->input.pos];
		pp->input.pos += 1;
		return token;
	}
	return eof_token();
}

static int at_end(Preprocessor* pp)
{
	return pp->pushback.count == 0 && pp->input.pos >= pp->input.count;
}

/* Directive lines are read straight from the input, never through pushback. */
static Token* raw_peek(Preprocessor* pp, int ahead)
{
	static Token eof;
	int index = pp->input.pos + ahead;
	if (index >= pp->input.count)
	{
		eof = eof_token();
		return &eof;
	}
	return &pp->input.tokens[index];
}

/* A directive line ends at the newline and also at the end of the file: the EOF
   token lex_file appends does not start a line, so a directive on the last line
   would otherwise absorb it — and a macro whose body ended up holding EOF
   terminates the translation unit at its first use. */
static int raw_at_line_end(Preprocessor* pp)
{
	if (pp->input.pos >= pp->input.count) return 1;
	return pp->input.tokens[pp->input.pos].at_line_start || pp->input.tokens[pp->input.pos].kind == T_EOF;
}

static void raw_skip_line(Preprocessor* pp)
{
	while (!raw_at_line_end(pp)) pp->input.pos += 1;
}

static int spelled(const Token* token, const char* name)
{
	return token->text != NULL && strcmp(token->text, name) == 0;
}

/* Keywords exist only after preprocessing, so until then one is a name. */
static int is_name(const Token* token)
{
	return token->text != NULL && (token->kind == T_IDENT || (token->kind >= T_KW_AUTO && token->kind <= T_KW_DEFER));
}

static Token make_number(long long value, int offset)
{
	Token token;
	memset(&token, 0, sizeof(token));
	token.kind = T_INT_LIT;
	token.value = (unsigned long long)value;
	token.offset = offset;
	token.synthetic = 1;
	return token;
}

static Token make_string(Preprocessor* pp, const char* text, int offset)
{
	Token token;
	size_t length = strlen(text);
	memset(&token, 0, sizeof(token));
	token.kind = T_STR_LIT;
	token.offset = offset;
	token.synthetic = 1;
	token.string_data = arena_strndup(pp->arena, text, length);
	token.string_length = (int)length;
	token.text = token.string_data;
	return token;
}

/* ------------------------------------------------------------------- macros */

static unsigned int macro_bucket(const char* name)
{
	unsigned int hash = 2166136261u;
	for (; *name != '\0'; name += 1) hash = (hash ^ (unsigned char)*name) * 16777619u;
	return hash % MACRO_BUCKETS;
}

static Macro* find_macro(Preprocessor* pp, const char* name)
{
	Macro* macro;
	if (name == NULL) return NULL;
	for (macro = pp->macros[macro_bucket(name)]; macro != NULL; macro = macro->next)
	{
		if (strcmp(macro->name, name) == 0) return macro;
	}
	return NULL;
}

static void undefine(Preprocessor* pp, const char* name)
{
	Macro** link = &pp->macros[macro_bucket(name)];
	while (*link != NULL)
	{
		if (strcmp((*link)->name, name) == 0)
		{
			*link = (*link)->next;
			return;
		}
		link = &(*link)->next;
	}
}

static Macro* new_macro(Preprocessor* pp, const char* name)
{
	Macro* macro = (Macro*)arena_alloc(pp->arena, sizeof(Macro));
	Macro** link;
	undefine(pp, name);
	macro->name = name;
	macro->name_offset = -1;
	macro->body_start = -1;
	macro->body_end = -1;
	link = &pp->macros[macro_bucket(name)];
	macro->next = *link;
	*link = macro;
	return macro;
}

static void define_number(Preprocessor* pp, const char* name, long long value)
{
	Macro* macro = new_macro(pp, name);
	Token* body = (Token*)arena_alloc(pp->arena, sizeof(Token));
	body[0] = make_number(value, -1);
	macro->body = body;
	macro->body_count = 1;
}

static void define_builtin(Preprocessor* pp, const char* name)
{
	Macro* macro = new_macro(pp, name);
	macro->is_builtin = 1;
}

/* ------------------------------------------------------------ stringify/paste */

static const char* prefix_spelling(int prefix)
{
	switch (prefix)
	{
	case LIT_PREFIX_U8: return "u8";
	case LIT_PREFIX_U16: return "u";
	case LIT_PREFIX_U32: return "U";
	case LIT_PREFIX_WIDE: return "L";
	default: return "";
	}
}

/* Re-spells one code unit of a literal. A token carries its decoded form, so
   anything that is not printable ASCII goes back as an escape — and a wide unit
   may be zero, which must never reach the buffer as a bare NUL. */
static void spell_unit(StrBuf* buffer, unsigned long long unit, int width)
{
	if (unit == '"' || unit == '\\' || unit == '\'')
	{
		sb_addch(buffer, '\\');
		sb_addch(buffer, (char)unit);
		return;
	}
	if (unit >= 0x20 && unit < 0x7f)
	{
		sb_addch(buffer, (char)unit);
		return;
	}
	if (width == 1)
	{
		sb_addf(buffer, "\\%03llo", unit & 0xffull);
		return;
	}
	sb_addf(buffer, width == 2 ? "\\u%04llX" : "\\U%08llX", unit);
}

static void spell_token(Preprocessor* pp, StrBuf* buffer, const Token* token)
{
	(void)pp;
	if (token->kind == T_STR_LIT || token->kind == T_CHAR_LIT)
	{
		/* # reproduces what the author wrote, and the lexer kept that spelling:
		   the decoded units have lost the quotes, the escapes and the encoding
		   prefix. A token the preprocessor built has no spelling to reproduce,
		   so it is rendered from its units instead. */
		if (!token->synthetic && token->text != NULL)
		{
			sb_add(buffer, token->text);
			return;
		}
	}
	if (token->kind == T_STR_LIT)
	{
		int width = lex_prefix_width(token->prefix);
		int index;
		sb_add(buffer, prefix_spelling(token->prefix));
		sb_addch(buffer, '"');
		for (index = 0; index + width <= token->string_length; index += width)
		{
			unsigned long long unit = 0;
			int byte;
			for (byte = 0; byte < width; byte += 1)
			{
				unit |= (unsigned long long)(unsigned char)token->string_data[index + byte] << (8 * byte);
			}
			spell_unit(buffer, unit, width);
		}
		sb_addch(buffer, '"');
		return;
	}
	if (token->kind == T_CHAR_LIT)
	{
		sb_add(buffer, prefix_spelling(token->prefix));
		sb_addch(buffer, '\'');
		spell_unit(buffer, token->value, lex_prefix_width(token->prefix));
		sb_addch(buffer, '\'');
		return;
	}
	if (token->kind == T_INT_LIT)
	{
		if (token->text != NULL)
		{
			sb_add(buffer, token->text);
			return;
		}
		sb_addf(buffer, "%llu", token->value);
		return;
	}
	if (token->kind == T_FLOAT_LIT && token->text != NULL)
	{
		sb_add(buffer, token->text);
		return;
	}
	if (token->text != NULL)
	{
		sb_add(buffer, token->text);
		return;
	}
	sb_add(buffer, token_kind_name(token->kind));
}

static Token stringify(Preprocessor* pp, Token* tokens, int count, int offset)
{
	StrBuf buffer;
	Token result;
	int index;
	sb_init(&buffer);
	for (index = 0; index < count; index += 1)
	{
		if (index > 0 && tokens[index].has_space) sb_addch(&buffer, ' ');
		spell_token(pp, &buffer, &tokens[index]);
	}
	result = make_string(pp, buffer.data != NULL ? buffer.data : "", offset);
	/* The spelling was assembled from several tokens, so it occupies no range
	   of source that a fix could edit. */
	result.in_macro_use = 1;
	sb_free(&buffer);
	return result;
}

/* Concatenates two tokens by re-lexing their combined spelling. */
static int paste(Preprocessor* pp, const Token* left, const Token* right, Token* out)
{
	StrBuf buffer;
	SourceFile scratch;
	TokenStream tokens;
	Diagnostics quiet;
	char* text;
	size_t length;
	int ok = 0;

	sb_init(&buffer);
	spell_token(pp, &buffer, left);
	spell_token(pp, &buffer, right);
	length = buffer.data != NULL ? strlen(buffer.data) : 0;
	text = (char*)xmalloc(length + 1);
	memcpy(text, buffer.data != NULL ? buffer.data : "", length + 1);
	sb_free(&buffer);

	memset(&scratch, 0, sizeof(scratch));
	memset(&tokens, 0, sizeof(tokens));
	source_file_init(&scratch, "<paste>", text, length);
	diag_init(&quiet, &scratch);
	/* lex_file appends an EOF token, so a single pasted token gives count 2. */
	if (lex_preprocessing_file(&scratch, &quiet, pp->arena, &pp->options, &tokens) && tokens.count == 2 &&
	    tokens.tokens[0].kind != T_EOF && tokens.tokens[0].literal_error == 0 && tokens.tokens[0].fault == NULL)
	{
		*out = tokens.tokens[0];
		out->offset = left->offset;
		out->has_space = left->has_space;
		out->at_line_start = 0;
		/* The spelling was concatenated, so the length no longer describes any
		   range of source: nothing may be edited around it. */
		out->in_macro_use = 1;
		out->synthetic = 1;
		ok = 1;
	}
	xfree(tokens.tokens);
	diag_free(&quiet);
	source_file_free(&scratch);
	return ok;
}

/* ---------------------------------------------------------------- expansion */

static void expand_all(Preprocessor* pp, TokenBuf* out);

/* Fully expands an isolated token sequence, used for macro arguments and for
   the controlling expression of #if. An argument holding a macro call expands
   that call's arguments in turn, so the depth is the source's: past
   DDC_MAX_NESTING it is reported and the sequence expands to nothing. */
static void expand_sequence(Preprocessor* pp, Token* tokens, int count, TokenBuf* out)
{
	Preprocessor nested;
	if (pp->expansion_depth >= DDC_MAX_NESTING)
	{
		if (count > 0)
		{
			diag_fatal(pp->diagnostics, "ddc.limit.nesting-depth", tokens[0].offset,
			           "macro arguments nest more than %d levels deep, which is ddc's limit", DDC_MAX_NESTING);
		}
		return;
	}
	nested = *pp;
	nested.input.tokens = tokens;
	nested.input.count = count;
	nested.input.pos = 0;
	nested.expansion_depth += 1;
	buf_init(&nested.pushback);
	expand_all(&nested, out);
	buf_free(&nested.pushback);
}

/* The index of the parameter a token names, or -1. An object-like macro is
   substituted without arguments, and none of its tokens names one. */
static int parameter_index(Macro* macro, const TokenBuf* arguments, const Token* token)
{
	int index;
	if (arguments == NULL || !is_name(token)) return -1;
	for (index = 0; index < macro->param_count; index += 1)
	{
		if (strcmp(macro->params[index], token->text) == 0) return index;
	}
	return -1;
}

/* Marks a token as sitting inside a macro invocation. Such a token keeps its
   own position — it is text the user wrote — but the text either side of it is
   the macro call, so no source edit may be proposed around it. */
static Token mark_macro_use(Token token)
{
	token.in_macro_use = 1;
	return token;
}

/* Reads the arguments of a function-like invocation, from its '(' through the
   matching ')', and checks their number against the macro's parameters. A
   variadic macro may omit its variadic argument entirely (C23 6.10.5.1). */
static void collect_arguments(Preprocessor* pp, Macro* macro, TokenBuf* arguments, int offset)
{
	int depth = 0;
	int slot = 0;
	int supplied = 1;
	int named = macro->is_variadic ? macro->param_count - 1 : macro->param_count;
	int last = macro->param_count > 0 ? macro->param_count - 1 : 0;

	next_token(pp); /* '(' */
	if (peek_token(pp).kind == T_RPAREN)
	{
		next_token(pp);
		/* `F()` passes one empty argument, or none to a macro with no named parameters. */
		supplied = named == 0 ? 0 : 1;
	}
	else
	{
		for (;;)
		{
			Token token = peek_token(pp);
			if (token.kind == T_EOF)
			{
				diag_error(pp->diagnostics, "ddc.pp.unterminated-arguments", offset,
				           "unterminated argument list for macro '%s'", macro->name);
				return;
			}
			if (token.kind == T_LPAREN) depth += 1;
			if (token.kind == T_RPAREN)
			{
				if (depth == 0)
				{
					next_token(pp);
					break;
				}
				depth -= 1;
			}
			if (token.kind == T_COMMA && depth == 0)
			{
				/* Commas within the variadic tail are part of that argument. */
				int in_variadic_tail = macro->is_variadic && slot >= last;
				if (!in_variadic_tail)
				{
					next_token(pp);
					supplied += 1;
					if (slot + 1 < macro->param_count) slot += 1;
					continue;
				}
			}
			/* An argument past the last parameter has nowhere to go. */
			if (supplied <= macro->param_count) buf_push(&arguments[slot], mark_macro_use(next_token(pp)));
			else next_token(pp);
		}
	}
	if (macro->is_variadic ? supplied < named : supplied != named)
	{
		diag_error(pp->diagnostics, "ddc.pp.macro-arguments", offset,
		           "macro '%s' requires %s%d argument%s, but %d %s given", macro->name,
		           macro->is_variadic ? "at least " : "", named, named == 1 ? "" : "s", supplied,
		           supplied == 1 ? "was" : "were");
	}
}

/* A macro body being substituted. Reading one operand at a time lets # and ##
   apply to a parameter, to an ordinary token and to __VA_OPT__ alike. */
typedef struct
{
	Preprocessor* pp;
	Macro* macro;
	TokenBuf* arguments; /* NULL for an object-like macro */
	int offset;          /* the invocation */
	int variadic_state;  /* 0 not yet known, 1 empty, 2 not empty */
} Substitution;

static void substitute(Substitution* state, const Token* body, int count, TokenBuf* out);

/* Whether the variable argument leaves any token once expanded, which is what
   decides __VA_OPT__ (C23 6.10.5.1). */
static int variadic_present(Substitution* state)
{
	if (state->variadic_state == 0)
	{
		TokenBuf* tail = &state->arguments[state->macro->param_count - 1];
		TokenBuf expanded;
		buf_init(&expanded);
		if (tail->count > 0) expand_sequence(state->pp, tail->data, tail->count, &expanded);
		state->variadic_state = expanded.count > 0 ? 2 : 1;
		buf_free(&expanded);
	}
	return state->variadic_state == 2;
}

/* The length of `__VA_OPT__ ( ... )` at a body token, or 0 for anything else. */
static int va_opt_length(const Substitution* state, const Token* body, int count)
{
	int depth = 0;
	int cursor;
	if (state->arguments == NULL || !state->macro->is_variadic) return 0;
	if (count < 2 || !spelled(&body[0], "__VA_OPT__") || body[1].kind != T_LPAREN) return 0;
	for (cursor = 1; cursor < count; cursor += 1)
	{
		if (body[cursor].kind == T_LPAREN) depth += 1;
		if (body[cursor].kind == T_RPAREN) depth -= 1;
		if (depth == 0) return cursor + 1;
	}
	return count;
}

/* The body tokens one operand of # or ## spans, or an ordinary token. */
static int operand_length(const Substitution* state, const Token* body, int count)
{
	int first = body[0].kind == T_HASH && state->macro->is_function_like && count > 1 ? 1 : 0;
	int optional = va_opt_length(state, body + first, count - first);
	if (optional > 0) return first + optional;
	return parameter_index(state->macro, state->arguments, &body[first]) >= 0 ? first + 1 : 1;
}

/* Appends what one operand contributes. Beside ## an argument is taken as
   written; elsewhere it is expanded first. */
static void substitute_operand(Substitution* state, const Token* body, int count, int pasted, TokenBuf* out)
{
	Preprocessor* pp = state->pp;
	int is_string = body[0].kind == T_HASH && state->macro->is_function_like && count > 1;
	int first = is_string ? 1 : 0;
	int optional = va_opt_length(state, body + first, count - first);
	int param = parameter_index(state->macro, state->arguments, &body[first]);
	int start = out->count;
	TokenBuf expanded;
	int index;

	if (optional == 0 && param < 0)
	{
		buf_push(out, body[0]);
		return;
	}
	buf_init(&expanded);
	if (optional > 0)
	{
		if (variadic_present(state)) substitute(state, body + first + 2, optional - 3, &expanded);
	}
	else if (is_string || pasted)
	{
		/* NOLINTNEXTLINE(clang-analyzer-core.NullDereference): a parameter is found only with arguments */
		for (index = 0; index < state->arguments[param].count; index += 1)
		{
			buf_push(&expanded, state->arguments[param].data[index]);
		}
	}
	else
	{
		/* NOLINTNEXTLINE(clang-analyzer-core.NullDereference): a parameter is found only with arguments */
		expand_sequence(pp, state->arguments[param].data, state->arguments[param].count, &expanded);
	}
	if (is_string)
	{
		buf_push(out, stringify(pp, expanded.data, expanded.count, state->offset));
	}
	else
	{
		for (index = 0; index < expanded.count; index += 1) buf_push(out, expanded.data[index]);
	}
	buf_free(&expanded);
	if (out->count > start) out->data[start].has_space = body[0].has_space;
}

static void substitute(Substitution* state, const Token* body, int count, TokenBuf* out)
{
	int index = 0;
	while (index < count)
	{
		int start = out->count;
		int length = operand_length(state, body + index, count - index);
		int pasted = index + length < count && body[index + length].kind == T_HASH_HASH;
		substitute_operand(state, body + index, count - index, pasted, out);
		index += length;
		/* left ## right, possibly chained. */
		while (index + 1 < count && body[index].kind == T_HASH_HASH)
		{
			TokenBuf right;
			Token joined;
			int from = 0;
			int cursor;
			buf_init(&right);
			index += 1;
			substitute_operand(state, body + index, count - index, 1, &right);
			index += operand_length(state, body + index, count - index);
			if (right.count > 0 && out->count > start &&
			    paste(state->pp, &out->data[out->count - 1], &right.data[0], &joined))
			{
				out->data[out->count - 1] = joined;
				from = 1;
			}
			for (cursor = from; cursor < right.count; cursor += 1) buf_push(out, right.data[cursor]);
			buf_free(&right);
		}
		if (index < count && body[index].kind == T_HASH_HASH) index += 1;
	}
}

/* Records one step of the backtrace. Publication is left to pp_run, which walks
   the finished stream: only tokens that survived expansion should speak for the
   offset they ended up at. */
static const DiagExpansion* record_expansion(Preprocessor* pp, Macro* macro, Token invocation)
{
	DiagExpansion* expansion = (DiagExpansion*)arena_alloc(pp->arena, sizeof(DiagExpansion));
	expansion->outer = invocation.expansion;
	expansion->macro = macro->name;
	expansion->use = invocation.offset;
	expansion->definition = macro->name_offset;
	return expansion;
}

/* True when the token came from the macro's replacement list rather than from
   an argument. An argument is text the user wrote at the call, so it keeps its
   own position; a replacement-list token is reported at the invocation, which is
   the position that explains the error. */
static int from_replacement_list(const Macro* macro, int offset)
{
	if (offset < 0) return 1;
	if (macro->body_start < 0) return 0;
	return offset >= macro->body_start && offset < macro->body_end;
}

/* Expands __LINE__ and __FILE__, which depend on where they appear. */
static int expand_builtin(Preprocessor* pp, Macro* macro, Token token, TokenBuf* out)
{
	SourceFile* file = diag_resolve(pp->diagnostics, token.offset);
	const DiagExpansion* expansion = record_expansion(pp, macro, token);
	long long line = 0;
	int column = 0;
	const char* name = "<unknown>";
	if (file != NULL)
	{
		name = source_file_presumed_position(file, token.offset - file->base, &line, &column);
	}
	if (strcmp(macro->name, "__LINE__") == 0)
	{
		Token expanded;
		expanded = make_number(line, token.offset);
		expanded.expansion = expansion;
		buf_push(out, expanded);
		return 1;
	}
	if (strcmp(macro->name, "__FILE__") == 0)
	{
		Token expanded = make_string(pp, name, token.offset);
		expanded.expansion = expansion;
		buf_push(out, expanded);
		return 1;
	}
	return 0;
}

/* Attempts to expand `token`. Returns 1 when it was a macro invocation. */
static int try_expand(Preprocessor* pp, Token token, TokenBuf* out)
{
	Macro* macro;
	TokenBuf expansion;
	TokenBuf* arguments = NULL;
	Substitution substitution;
	const DiagExpansion* backtrace;
	int index;

	/* Keywords exist only after preprocessing, so a macro may be named like
	   one: #define bool int. */
	if (!is_name(&token) || hidden(token.hide, token.text)) return 0;
	macro = find_macro(pp, token.text);
	if (macro == NULL) return 0;

	if (macro->is_builtin) return expand_builtin(pp, macro, token, out);

	if (macro->is_function_like)
	{
		/* Without a following '(' the name is an ordinary identifier. */
		if (peek_token(pp).kind != T_LPAREN) return 0;
		arguments = (TokenBuf*)xcalloc((size_t)(macro->param_count > 0 ? macro->param_count : 1), sizeof(TokenBuf));
		for (index = 0; index < macro->param_count; index += 1) buf_init(&arguments[index]);
		collect_arguments(pp, macro, arguments, token.offset);
	}

	/* Registered before the arguments are substituted so that an inner
	   expansion can name this one as its outer step. */
	backtrace = record_expansion(pp, macro, token);

	buf_init(&expansion);
	substitution.pp = pp;
	substitution.macro = macro;
	substitution.arguments = arguments;
	substitution.offset = token.offset;
	substitution.variadic_state = 0;
	substitute(&substitution, macro->body, macro->body_count, &expansion);

	/* Every token from this expansion inherits the invocation's hide set plus
	   the macro just expanded, so neither direct nor mutual recursion can
	   expand the same name again. */
	for (index = 0; index < expansion.count; index += 1)
	{
		const PPHideSet* set = expansion.data[index].hide;
		const PPHideSet* walk;
		for (walk = token.hide; walk != NULL; walk = walk->next)
		{
			set = hide_add(pp, set, walk->name);
		}
		expansion.data[index].hide = hide_add(pp, set, macro->name);
		if (from_replacement_list(macro, expansion.data[index].offset))
		{
			expansion.data[index].offset = token.offset;
			expansion.data[index].expansion = backtrace;
		}
	}
	if (expansion.count > 0)
	{
		expansion.data[0].has_space = token.has_space;
		expansion.data[0].at_line_start = token.at_line_start;
	}

	/* Push back in reverse so the expansion is re-scanned in order. */
	for (index = expansion.count - 1; index >= 0; index -= 1)
	{
		buf_push(&pp->pushback, expansion.data[index]);
	}
	buf_free(&expansion);

	if (arguments != NULL)
	{
		for (index = 0; index < macro->param_count; index += 1) buf_free(&arguments[index]);
		xfree(arguments);
	}
	return 1;
}

static void expand_all(Preprocessor* pp, TokenBuf* out)
{
	while (!at_end(pp))
	{
		Token token = next_token(pp);
		if (token.kind == T_EOF) break;
		if (try_expand(pp, token, out)) continue;
		buf_push(out, token);
	}
}

/* --------------------------------------------------- #if constant expressions */

/* The controlling expression of #if, over a fully expanded token sequence. */
typedef struct
{
	Token* tokens;
	int count;
	int pos;
	Diagnostics* diagnostics;
	int offset;
	int depth; /* parentheses, unary operators and ?: arms open */
	/* Operands open that C does not evaluate: the right operand of && or || that
	   the left one decides, and an unselected arm of ?:. Their undefined
	   operations are not reported. */
	int unevaluated;
} CondParser;

/* Every evaluation step reports through `is_unsigned` whether its value has an
   unsigned type. In #if, signed and unsigned integer types act as intmax_t and
   uintmax_t (C 6.10.1), so that flag decides comparisons, division and right
   shifts. Addition, subtraction and multiplication wrap, as they always have.
   A shift or division that C leaves undefined is reported and evaluates to 0,
   so the controlling expression still cannot trap the compiler; see
   docs/c23-conformance.md#constant-operations. */
static long long cond_ternary(CondParser* cp, int* is_unsigned);

static Token* cond_peek(CondParser* cp)
{
	static Token eof;
	if (cp->pos >= cp->count)
	{
		eof = eof_token();
		return &eof;
	}
	return &cp->tokens[cp->pos];
}

static int cond_accept(CondParser* cp, TokenKind kind)
{
	if (cond_peek(cp)->kind == kind)
	{
		cp->pos += 1;
		return 1;
	}
	return 0;
}

/* Opens one level of nesting at the token just read. Past DDC_MAX_NESTING it
   reports and consumes the rest of the line, so every open level unwinds at
   its end. */
static void cond_enter(CondParser* cp)
{
	cp->depth += 1;
	if (cp->depth > DDC_MAX_NESTING)
	{
		diag_fatal(cp->diagnostics, "ddc.limit.nesting-depth", cp->tokens[cp->pos - 1].offset,
		           "this nests more than %d levels deep, which is ddc's limit", DDC_MAX_NESTING);
		cp->pos = cp->count;
	}
}

static void cond_leave(CondParser* cp)
{
	cp->depth -= 1;
}

/* Reports an operation C leaves undefined, unless C does not evaluate it here. */
static void cond_fault(CondParser* cp, ConstFault fault, int is_remainder, int offset)
{
	if (cp->unevaluated == 0) const_report(cp->diagnostics, fault, is_remainder, 64, offset);
}

static long long cond_primary(CondParser* cp, int* is_unsigned)
{
	Token* token = cond_peek(cp);
	*is_unsigned = 0;
	if (token->kind == T_INT_LIT)
	{
		cp->pos += 1;
		/* int acts as intmax_t here, so only a 'u' suffix or a value beyond
		   intmax_t makes a constant unsigned. */
		*is_unsigned = token->is_unsigned || token->value > 0x7fffffffffffffffull;
		return (long long)token->value;
	}
	if (token->kind == T_CHAR_LIT)
	{
		cp->pos += 1;
		/* Every prefixed character constant has an unsigned type on Windows. */
		*is_unsigned = token->prefix != LIT_PREFIX_NONE;
		/* A character constant in #if has intmax_t's width (C 6.10.1). */
		if (token->prefix == LIT_PREFIX_NONE && token->char_units > 1)
		{
			const_report_character(cp->diagnostics, token->char_units, 64, token->offset);
		}
		return (long long)token->value;
	}
	if (cond_accept(cp, T_LPAREN))
	{
		long long value;
		cond_enter(cp);
		value = cond_ternary(cp, is_unsigned);
		if (!cond_accept(cp, T_RPAREN))
		{
			diag_error(cp->diagnostics, "ddc.pp.malformed-condition", cp->offset,
			           "expected ')' in preprocessor condition");
		}
		cond_leave(cp);
		return value;
	}
	/* C says any identifier surviving expansion is replaced by 0, and true and
	   false keep their values. */
	if (token->kind == T_KW_TRUE)
	{
		cp->pos += 1;
		return 1;
	}
	if (token->kind == T_KW_FALSE)
	{
		cp->pos += 1;
		return 0;
	}
	if (token->kind == T_EOF)
	{
		diag_error(cp->diagnostics, "ddc.pp.malformed-condition", cp->offset,
		           "missing operand in preprocessor condition");
		return 0;
	}
	cp->pos += 1;
	if (!is_name(token))
	{
		diag_error(cp->diagnostics, "ddc.pp.malformed-condition", token->offset,
		           "unexpected token in preprocessor condition");
	}
	return 0;
}

static long long cond_unary(CondParser* cp, int* is_unsigned)
{
	TokenKind kind = cond_peek(cp)->kind;
	long long value;
	if (kind != T_BANG && kind != T_MINUS && kind != T_PLUS && kind != T_TILDE) return cond_primary(cp, is_unsigned);
	cp->pos += 1;
	cond_enter(cp);
	value = cond_unary(cp, is_unsigned);
	cond_leave(cp);
	switch (kind)
	{
	case T_BANG: *is_unsigned = 0; return value == 0;
	case T_MINUS: return (long long)(0ull - (unsigned long long)value);
	case T_TILDE: return ~value;
	default: return value;
	}
}

static long long cond_binary(CondParser* cp, int precedence, int* is_unsigned)
{
	long long left = cond_unary(cp, is_unsigned);
	for (;;)
	{
		TokenKind kind = cond_peek(cp)->kind;
		int level;
		int operator_offset;
		switch (kind)
		{
		case T_STAR:
		case T_SLASH:
		case T_PERCENT: level = 10; break;
		case T_PLUS:
		case T_MINUS: level = 9; break;
		case T_SHL:
		case T_SHR: level = 8; break;
		case T_LT:
		case T_GT:
		case T_LE:
		case T_GE: level = 7; break;
		case T_EQ:
		case T_NE: level = 6; break;
		case T_AMP: level = 5; break;
		case T_CARET: level = 4; break;
		case T_PIPE: level = 3; break;
		case T_ANDAND: level = 2; break;
		case T_OROR: level = 1; break;
		default: return left;
		}
		if (level < precedence) return left;
		operator_offset = cond_peek(cp)->offset;
		cp->pos += 1;
		{
			int right_unsigned = 0;
			/* A right operand that the left one decides is not evaluated. */
			int skipped = (kind == T_ANDAND && left == 0) || (kind == T_OROR && left != 0);
			int as_unsigned;
			unsigned long long ul;
			unsigned long long ur;
			long long right;
			long long result = 0;
			cp->unevaluated += skipped;
			right = cond_binary(cp, level + 1, &right_unsigned);
			cp->unevaluated -= skipped;
			/* The usual arithmetic conversions, except that a shift keeps the
			   type of its left operand. */
			as_unsigned = *is_unsigned || right_unsigned;
			ul = (unsigned long long)left;
			ur = (unsigned long long)right;
			switch (kind)
			{
			case T_STAR: left = (long long)(ul * ur); break;
			case T_SLASH:
			case T_PERCENT:
			{
				ConstFault fault = const_divide(left, right, 64, as_unsigned, kind == T_PERCENT, &result);
				cond_fault(cp, fault, kind == T_PERCENT, operator_offset);
				left = result;
				break;
			}
			case T_PLUS: left = (long long)(ul + ur); break;
			case T_MINUS: left = (long long)(ul - ur); break;
			case T_SHL:
			case T_SHR:
			{
				ConstFault fault = const_shift(left, right, 64, *is_unsigned, kind == T_SHL, &result);
				cond_fault(cp, fault, 0, operator_offset);
				left = result;
				break;
			}
			case T_LT: left = as_unsigned ? ul < ur : left < right; break;
			case T_GT: left = as_unsigned ? ul > ur : left > right; break;
			case T_LE: left = as_unsigned ? ul <= ur : left <= right; break;
			case T_GE: left = as_unsigned ? ul >= ur : left >= right; break;
			case T_EQ: left = left == right; break;
			case T_NE: left = left != right; break;
			case T_AMP: left = left & right; break;
			case T_CARET: left = left ^ right; break;
			case T_PIPE: left = left | right; break;
			case T_ANDAND: left = (left != 0) && (right != 0); break;
			case T_OROR: left = (left != 0) || (right != 0); break;
			default: break;
			}
			switch (kind)
			{
			case T_SHL:
			case T_SHR: break;
			case T_LT:
			case T_GT:
			case T_LE:
			case T_GE:
			case T_EQ:
			case T_NE:
			case T_ANDAND:
			case T_OROR: *is_unsigned = 0; break;
			default: *is_unsigned = as_unsigned; break;
			}
		}
	}
}

static long long cond_ternary(CondParser* cp, int* is_unsigned)
{
	long long condition = cond_binary(cp, 1, is_unsigned);
	if (cond_accept(cp, T_QUESTION))
	{
		int then_unsigned = 0;
		int else_unsigned = 0;
		long long then_value;
		long long else_value = 0;
		/* One level covers both arms, so a chain of ?: in the else arm
		   counts once per ?:. */
		cond_enter(cp);
		cp->unevaluated += condition == 0;
		then_value = cond_ternary(cp, &then_unsigned);
		cp->unevaluated -= condition == 0;
		if (!cond_accept(cp, T_COLON))
		{
			diag_error(cp->diagnostics, "ddc.pp.malformed-condition", cp->offset,
			           "expected ':' in preprocessor condition");
		}
		cp->unevaluated += condition != 0;
		else_value = cond_ternary(cp, &else_unsigned);
		cp->unevaluated -= condition != 0;
		cond_leave(cp);
		/* The result has the common type of both arms, whichever is chosen. */
		*is_unsigned = then_unsigned || else_unsigned;
		return condition != 0 ? then_value : else_value;
	}
	return condition;
}

/* Replaces `defined X` and `defined(X)` before the line is macro expanded. */
static void resolve_defined(Preprocessor* pp, TokenBuf* line)
{
	int index = 0;
	TokenBuf result;
	buf_init(&result);
	while (index < line->count)
	{
		Token token = line->data[index];
		if (spelled(&token, "defined"))
		{
			int cursor = index + 1;
			int parenthesised = 0;
			const char* name = NULL;
			if (cursor < line->count && line->data[cursor].kind == T_LPAREN)
			{
				parenthesised = 1;
				cursor += 1;
			}
			if (cursor < line->count && is_name(&line->data[cursor]))
			{
				name = line->data[cursor].text;
				cursor += 1;
			}
			if (parenthesised && cursor < line->count && line->data[cursor].kind == T_RPAREN)
			{
				cursor += 1;
			}
			else if (parenthesised && name != NULL)
			{
				diag_error(pp->diagnostics, "ddc.pp.malformed-condition", token.offset,
				           "expected ')' after 'defined(%s'", name);
			}
			if (name == NULL)
			{
				diag_error(pp->diagnostics, "ddc.pp.malformed-condition", token.offset,
				           "'defined' requires a macro name");
				buf_push(&result, make_number(0, token.offset));
			}
			else
			{
				buf_push(&result, make_number(find_macro(pp, name) != NULL ? 1 : 0, token.offset));
			}
			index = cursor;
			continue;
		}
		buf_push(&result, token);
		index += 1;
	}
	buf_free(line);
	*line = result;
}

static long long evaluate_condition(Preprocessor* pp, int offset)
{
	TokenBuf line;
	TokenBuf expanded;
	CondParser cp;
	long long value;
	int index;
	int valid = 1;
	int is_unsigned = 0;
	int errors_before = pp->diagnostics->error_count;

	buf_init(&line);
	while (!raw_at_line_end(pp)) buf_push(&line, pp->input.tokens[pp->input.pos++]);
	resolve_defined(pp, &line);

	buf_init(&expanded);
	expand_sequence(pp, line.data, line.count, &expanded);
	for (index = 0; index < expanded.count; index += 1)
	{
		if (!lex_validate_number(&expanded.data[index], pp->diagnostics)) valid = 0;
		if (!lex_validate_literal(&expanded.data[index], pp->diagnostics)) valid = 0;
	}

	cp.tokens = expanded.data;
	cp.count = expanded.count;
	cp.pos = 0;
	cp.diagnostics = pp->diagnostics;
	cp.offset = offset;
	cp.depth = 0;
	cp.unevaluated = 0;
	value = valid ? cond_ternary(&cp, &is_unsigned) : 0;
	if (valid && cp.pos < cp.count)
	{
		diag_error(pp->diagnostics, "ddc.pp.malformed-condition", cp.tokens[cp.pos].offset,
		           "unexpected token after preprocessor condition");
	}
	/* A malformed condition selects no group rather than a guessed value. */
	if (pp->diagnostics->error_count != errors_before) value = 0;

	buf_free(&line);
	buf_free(&expanded);
	return value;
}

/* -------------------------------------------------------------- directives */

static int run_tokens(Preprocessor* pp, Token* tokens, int count, TokenBuf* out);

static char* read_file_text(const char* path, size_t* length_out)
{
	FILE* handle = open_path(path, "rb");
	long size;
	char* text;
	size_t read;
	if (handle == NULL) return NULL;
	if (fseek(handle, 0, SEEK_END) != 0)
	{
		fclose(handle);
		return NULL;
	}
	size = ftell(handle);
	if (size < 0)
	{
		fclose(handle);
		return NULL;
	}
	if (fseek(handle, 0, SEEK_SET) != 0)
	{
		fclose(handle);
		return NULL;
	}
	text = (char*)xmalloc((size_t)size + 1);
	read = fread(text, 1, (size_t)size, handle);
	if (fclose(handle) != 0 || read != (size_t)size)
	{
		xfree(text);
		return NULL;
	}
	/* NOLINTNEXTLINE(clang-analyzer-security.ArrayBound): fread reads at most size, and text holds size + 1 */
	text[read] = '\0';
	*length_out = read;
	return text;
}

static char* pp_read(Preprocessor* pp, const char* path, size_t* length_out)
{
	if (pp->files != NULL) return pp->files->read(pp->files->context, path, length_out);
	return read_file_text(path, length_out);
}

static int pp_read_failed(const Preprocessor* pp)
{
	return pp->files != NULL && pp->files->failed(pp->files->context);
}

static int pp_identity(Preprocessor* pp, const char* path, unsigned long long* device, unsigned long long* number)
{
	if (pp->files != NULL) return pp->files->identity(pp->files->context, path, device, number);
	return read_file_identity(path, device, number);
}

/* Joins a directory and a file name. Result is malloc'd. Files supplied by a
   caller are named with '/', whatever the host. */
static char* join_path(const Preprocessor* pp, const char* directory, size_t directory_length, const char* name)
{
	size_t name_length = strlen(name);
	char* result;
	if (name[0] == '/' || name[0] == '\\' || (name_length >= 2 && name[1] == ':')) directory_length = 0;
	result = (char*)xmalloc(directory_length + name_length + 2);
	memcpy(result, directory, directory_length);
	if (directory_length > 0 && result[directory_length - 1] != '\\' && result[directory_length - 1] != '/')
	{
#ifdef _WIN32
		result[directory_length] = pp->files != NULL ? '/' : '\\';
#else
		(void)pp;
		result[directory_length] = '/';
#endif
		directory_length += 1;
	}
	memcpy(result + directory_length, name, name_length + 1);
	return result;
}

static char* directory_of(const char* path, size_t* length_out)
{
	size_t length = strlen(path);
	while (length > 0 && path[length - 1] != '\\' && path[length - 1] != '/') length -= 1;
	*length_out = length;
	return (char*)path;
}

static int was_included_once(Preprocessor* pp, unsigned long long device, unsigned long long number)
{
	OnceFile* entry;
	for (entry = pp->once_files; entry != NULL; entry = entry->next)
	{
		if (entry->device == device && entry->number == number) return 1;
	}
	return 0;
}

static int line_number(const Token* token, int* number);

static void malformed_pack(Preprocessor* pp, int offset)
{
	diag_error(pp->diagnostics, "ddc.pp.malformed-pragma-pack", offset,
	           "#pragma pack takes push, pop, or an alignment of 1, 2, 4, 8 or 16");
	raw_skip_line(pp);
}

/* #pragma pack(), pack(n), pack(push), pack(push, n) and pack(pop). */
static void handle_pragma_pack(Preprocessor* pp, int offset)
{
	int pack = -1;
	int needs_number = 0;
	pp->input.pos += 1;
	if (raw_at_line_end(pp) || raw_peek(pp, 0)->kind != T_LPAREN)
	{
		malformed_pack(pp, offset);
		return;
	}
	pp->input.pos += 1;
	if (!raw_at_line_end(pp) && spelled(raw_peek(pp, 0), "push"))
	{
		PackSave* save = (PackSave*)arena_alloc(pp->arena, sizeof(PackSave));
		save->next = pp->pack_saves;
		save->pack = pp->pack;
		pp->pack_saves = save;
		pack = pp->pack;
		pp->input.pos += 1;
		if (!raw_at_line_end(pp) && raw_peek(pp, 0)->kind == T_COMMA)
		{
			pp->input.pos += 1;
			needs_number = 1;
		}
	}
	else if (!raw_at_line_end(pp) && spelled(raw_peek(pp, 0), "pop"))
	{
		if (pp->pack_saves == NULL)
		{
			diag_error(pp->diagnostics, "ddc.pp.malformed-pragma-pack", offset,
			           "#pragma pack(pop) has no matching #pragma pack(push)");
			raw_skip_line(pp);
			return;
		}
		pack = pp->pack_saves->pack;
		pp->pack_saves = pp->pack_saves->next;
		pp->input.pos += 1;
	}
	else if (!raw_at_line_end(pp) && raw_peek(pp, 0)->kind == T_RPAREN)
	{
		pack = 0;
	}
	else
	{
		needs_number = 1;
	}
	if (needs_number)
	{
		int number = 0;
		if (raw_at_line_end(pp) || !line_number(raw_peek(pp, 0), &number) || number > 16 ||
		    (number & (number - 1)) != 0)
		{
			malformed_pack(pp, offset);
			return;
		}
		pack = number;
		pp->input.pos += 1;
	}
	if (raw_at_line_end(pp) || raw_peek(pp, 0)->kind != T_RPAREN)
	{
		malformed_pack(pp, offset);
		return;
	}
	pp->pack = pack;
	raw_skip_line(pp);
}

/* A name that can stand in a linker directive without quoting. */
static int is_library_name(const Token* token)
{
	int index;
	if (token->kind != T_STR_LIT || token->prefix != LIT_PREFIX_NONE || token->string_length < 1) return 0;
	for (index = 0; index < token->string_length; index += 1)
	{
		int c = (unsigned char)token->string_data[index];
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
		      (c != 0 && strchr("._-+", c) != NULL)))
			return 0;
	}
	return token->string_length <= 100;
}

/* #pragma comment(lib, "name") asks for a library at the link. The other kinds
   of comment say nothing the program depends on, and are ignored. */
static void handle_pragma_comment(Preprocessor* pp, int offset)
{
	Token* token = raw_peek(pp, 0);
	LinkLibrary* library;
	int left = pp->input.count - pp->input.pos;
	if (left < 6 || token[1].kind != T_LPAREN || !spelled(&token[2], "lib"))
	{
		raw_skip_line(pp);
		return;
	}
	if (token[3].kind != T_COMMA || !is_library_name(&token[4]) || token[5].kind != T_RPAREN)
	{
		diag_error(pp->diagnostics, "ddc.pp.malformed-pragma-comment", offset,
		           "#pragma comment(lib, \"name\") takes a library's file name, without a directory");
		raw_skip_line(pp);
		return;
	}
	library = (LinkLibrary*)arena_alloc(pp->arena, sizeof(LinkLibrary));
	library->name = arena_strndup(pp->arena, token[4].string_data, (size_t)token[4].string_length);
	library->next = NULL;
	if (pp->last_library != NULL) pp->last_library->next = library;
	else pp->libraries = library;
	pp->last_library = library;
	raw_skip_line(pp);
}

static void handle_pragma(Preprocessor* pp, int offset)
{
	SourceFile* file;
	OnceFile* entry;
	unsigned long long device;
	unsigned long long number;
	if (!raw_at_line_end(pp) && spelled(raw_peek(pp, 0), "pack"))
	{
		handle_pragma_pack(pp, offset);
		return;
	}
	if (!raw_at_line_end(pp) && spelled(raw_peek(pp, 0), "comment"))
	{
		handle_pragma_comment(pp, offset);
		return;
	}
	if (raw_at_line_end(pp) || !spelled(raw_peek(pp, 0), "once"))
	{
		raw_skip_line(pp);
		return;
	}
	pp->input.pos += 1;
	if (!raw_at_line_end(pp))
	{
		diag_error(pp->diagnostics, "ddc.pp.malformed-pragma-once", offset, "#pragma once does not accept operands");
		raw_skip_line(pp);
		return;
	}
	file = diag_resolve(pp->diagnostics, offset);
	if (file == NULL || !pp_identity(pp, file->name, &device, &number))
	{
		diag_error(pp->diagnostics, "ddc.pp.file-identity", offset,
		           "cannot determine physical file identity for #pragma once");
		return;
	}
	if (was_included_once(pp, device, number)) return;
	entry = (OnceFile*)arena_alloc(pp->arena, sizeof(OnceFile));
	entry->device = device;
	entry->number = number;
	entry->next = pp->once_files;
	pp->once_files = entry;
}

static int unspliced_character(const SourceFile* file, int* cursor)
{
	while ((size_t)*cursor < file->length && file->text[*cursor] == '\\')
	{
		if ((size_t)*cursor + 1 < file->length && file->text[*cursor + 1] == '\n')
		{
			*cursor += 2;
		}
		else if ((size_t)*cursor + 2 < file->length && file->text[*cursor + 1] == '\r' &&
		         file->text[*cursor + 2] == '\n')
		{
			*cursor += 3;
		}
		else
		{
			break;
		}
	}
	return (size_t)*cursor < file->length ? (unsigned char)file->text[*cursor] : -1;
}

/* The next source line, not the next token: blank lines after a directive
   still advance the presumed line. Spliced newlines do not end a directive. */
static int after_directive_line(const SourceFile* file, int offset)
{
	int cursor = offset - file->base;
	int block_comment = 0;
	int line_comment = 0;
	int quote = 0;
	for (;;)
	{
		int c = unspliced_character(file, &cursor);
		int ahead;
		int next;
		if (c < 0) return cursor;
		cursor += 1;
		ahead = cursor;
		next = unspliced_character(file, &ahead);
		if (block_comment)
		{
			if (c == '*' && next == '/')
			{
				block_comment = 0;
				cursor = ahead + 1;
			}
			continue;
		}
		if (c == '\n') return cursor;
		if (line_comment) continue;
		if (quote != 0)
		{
			if (c == '\\' && next >= 0)
			{
				cursor = ahead + 1;
				continue;
			}
			if (c == quote) quote = 0;
		}
		else if (c == '"' || c == '\'')
		{
			quote = c;
		}
		else if (c == '/')
		{
			if (next == '*')
			{
				block_comment = 1;
				cursor = ahead + 1;
				continue;
			}
			if (next == '/') line_comment = 1;
		}
	}
}

static int line_number(const Token* token, int* number)
{
	unsigned long long value = 0;
	const char* text = token->text;
	if (token->kind != T_INT_LIT) return 0;
	if (text == NULL && token->synthetic)
	{
		value = token->value;
	}
	else
	{
		if (text == NULL || *text == '\0') return 0;
		for (; *text != '\0'; text += 1)
		{
			unsigned int digit;
			if (*text < '0' || *text > '9') return 0;
			digit = (unsigned int)(*text - '0');
			if (value > (2147483647ull - digit) / 10) return 0;
			value = value * 10 + digit;
		}
	}
	if (value < 1 || value > 2147483647ull) return 0;
	*number = (int)value;
	return 1;
}

static void handle_line(Preprocessor* pp, int offset)
{
	TokenBuf operands;
	TokenBuf expanded;
	SourceFile* file = diag_resolve(pp->diagnostics, offset);
	const char* name = NULL;
	int number = 0;
	int valid;
	int errors = pp->diagnostics->error_count;
	int following = file != NULL ? after_directive_line(file, offset) : 0;
	buf_init(&operands);
	buf_init(&expanded);
	while (!raw_at_line_end(pp))
	{
		buf_push(&operands, pp->input.tokens[pp->input.pos++]);
	}
	expand_sequence(pp, operands.data, operands.count, &expanded);
	{
		/* A malformed filename literal is reported here, inside the
		   directive, which makes the directive itself malformed below. */
		int scan;
		for (scan = 0; scan < expanded.count; scan += 1)
		{
			lex_validate_literal(&expanded.data[scan], pp->diagnostics);
		}
	}
	valid = (expanded.count == 1 || expanded.count == 2) && line_number(&expanded.data[0], &number);
	if (valid && expanded.count == 2)
	{
		const Token* filename = &expanded.data[1];
		valid = filename->kind == T_STR_LIT && filename->prefix == LIT_PREFIX_NONE && filename->string_data != NULL &&
		        memchr(filename->string_data, '\0', (size_t)filename->string_length) == NULL;
		if (valid) name = filename->string_data;
	}
	if (valid && file != NULL)
	{
		Diagnostic* diagnostic;
		for (diagnostic = pp->diagnostics->first; diagnostic != NULL; diagnostic = diagnostic->next)
		{
			if (diagnostic->severity == DIAG_ERROR && diagnostic->span.start >= offset &&
			    diagnostic->span.start < file->base + following)
			{
				valid = 0;
				break;
			}
		}
	}
	if (!valid)
	{
		diag_error(pp->diagnostics, "ddc.pp.malformed-line", offset,
		           "#line requires a decimal number from 1 to 2147483647 "
		           "and an optional unprefixed filename string");
	}
	else if (file != NULL && errors == pp->diagnostics->error_count)
	{
		source_file_add_line_map(file, following, number, name);
	}
	buf_free(&expanded);
	buf_free(&operands);
}

/* Reads the file name of an #include, which may be spelled "x.h" or <x.h>. */
static char* include_name(Preprocessor* pp, int* is_system, int offset, int is_expanded)
{
	Token* token = raw_peek(pp, 0);
	if (token->kind == T_STR_LIT)
	{
		size_t length = (size_t)token->string_length;
		char* name = (char*)xmalloc(length + 1);
		lex_validate_literal(token, pp->diagnostics);
		memcpy(name, token->string_data, length);
		name[length] = '\0';
		pp->input.pos += 1;
		*is_system = 0;
		return name;
	}
	if (token->kind == T_LT)
	{
		StrBuf buffer;
		char* name;
		size_t name_size;
		sb_init(&buffer);
		pp->input.pos += 1;
		while (!raw_at_line_end(pp) && raw_peek(pp, 0)->kind != T_GT)
		{
			StrBuf piece;
			sb_init(&piece);
			spell_token(pp, &piece, raw_peek(pp, 0));
			if (piece.data != NULL) sb_add(&buffer, piece.data);
			sb_free(&piece);
			pp->input.pos += 1;
		}
		if (raw_peek(pp, 0)->kind == T_GT) pp->input.pos += 1;
		name_size = (buffer.data != NULL ? strlen(buffer.data) : 0) + 1;
		name = (char*)xmalloc(name_size);
		memcpy(name, buffer.data != NULL ? buffer.data : "", name_size);
		sb_free(&buffer);
		*is_system = 1;
		return name;
	}
	if (!is_expanded && is_name(token))
	{
		/* Any other form is macro expanded, and must then be one of the two. */
		TokenCursor saved;
		TokenBuf expanded;
		char* name;
		int start = pp->input.pos;
		raw_skip_line(pp);
		buf_init(&expanded);
		expand_sequence(pp, pp->input.tokens + start, pp->input.pos - start, &expanded);
		saved = pp->input;
		pp->input.tokens = expanded.data;
		pp->input.count = expanded.count;
		pp->input.pos = 0;
		name = include_name(pp, is_system, offset, 1);
		pp->input = saved;
		buf_free(&expanded);
		return name;
	}
	diag_error(pp->diagnostics, "ddc.pp.malformed-include", offset, "expected \"file\" or <file> after #include");
	return NULL;
}

static void handle_include(Preprocessor* pp, int offset, TokenBuf* out)
{
	int is_system = 0;
	int is_supplied = 0;
	char* name;
	char* path = NULL;
	char* text = NULL;
	size_t length = 0;
	SourceFile* file;
	TokenStream tokens;
	int index;

	name = include_name(pp, &is_system, offset, 0);
	raw_skip_line(pp);
	if (name == NULL) return;

	/* A quoted include is looked for beside the including file first. */
	if (!is_system)
	{
		size_t directory_length = 0;
		SourceFile* current = diag_resolve(pp->diagnostics, offset);
		const char* base = current != NULL ? current->name : (pp->primary != NULL ? pp->primary->name : "");
		directory_of(base, &directory_length);
		path = join_path(pp, base, directory_length, name);
		text = pp_read(pp, path, &length);
		if (text == NULL)
		{
			xfree(path);
			path = NULL;
		}
	}
	for (index = 0; text == NULL && !pp_read_failed(pp) && index < pp->includes.count; index += 1)
	{
		path = join_path(pp, pp->includes.paths[index], strlen(pp->includes.paths[index]), name);
		text = pp_read(pp, path, &length);
		if (text == NULL)
		{
			xfree(path);
			path = NULL;
		}
	}
	if (text == NULL && !pp_read_failed(pp) && target_kind() != TARGET_DOS)
	{
		text = crt_header(name, &length);
		if (text != NULL)
		{
			size_t name_length = strlen(name);
			is_supplied = 1;
			path = (char*)xmalloc(name_length + 3);
			path[0] = '<';
			memcpy(path + 1, name, name_length);
			memcpy(path + 1 + name_length, ">", 2);
		}
	}
	if (text == NULL && !pp_read_failed(pp))
	{
		text = pp_read(pp, name, &length);
		if (text != NULL)
		{
			size_t name_size = strlen(name) + 1;
			path = (char*)xmalloc(name_size);
			memcpy(path, name, name_size);
		}
	}
	if (text == NULL)
	{
		if (!pp_read_failed(pp))
			diag_error(pp->diagnostics, "ddc.pp.include-not-found", offset, "cannot open include file '%s'", name);
		xfree(name);
		return;
	}

	if (pp->once_files != NULL && !is_supplied)
	{
		unsigned long long device;
		unsigned long long number;
		int known = pp_identity(pp, path, &device, &number);
		if (!known)
		{
			diag_error(pp->diagnostics, "ddc.pp.file-identity", offset,
			           "cannot determine physical identity of include file '%s'", path);
		}
		if (!known || was_included_once(pp, device, number))
		{
			xfree(text);
			xfree(path);
			xfree(name);
			return;
		}
	}
	if (pp->include_depth >= PP_MAX_INCLUDE_DEPTH)
	{
		diag_error(pp->diagnostics, "ddc.pp.include-depth", offset,
		           "#include nested more than %d deep while including '%s'", PP_MAX_INCLUDE_DEPTH, name);
		xfree(text);
		xfree(path);
		xfree(name);
		return;
	}

	file = (SourceFile*)xcalloc(1, sizeof(SourceFile));
	source_file_init(file, path, text, length);
	xfree(path);
	diag_add_owned_file(pp->diagnostics, file);
	xfree(name);

	memset(&tokens, 0, sizeof(tokens));
	lex_preprocessing_file(file, pp->diagnostics, pp->arena, &pp->options, &tokens);
	pp->include_depth += 1;
	run_tokens(pp, tokens.tokens, tokens.count, out);
	pp->include_depth -= 1;
	xfree(tokens.tokens);
}

static void handle_define(Preprocessor* pp, int offset)
{
	Token* name_token = raw_peek(pp, 0);
	Macro* macro;
	TokenBuf body;

	if (!is_name(name_token) || raw_at_line_end(pp))
	{
		diag_error(pp->diagnostics, "ddc.pp.malformed-define", offset, "#define requires a macro name");
		raw_skip_line(pp);
		return;
	}
	macro = new_macro(pp, name_token->text);
	macro->name_offset = name_token->offset;
	pp->input.pos += 1;

	/* A '(' with no space before it starts a parameter list. */
	if (!raw_at_line_end(pp) && raw_peek(pp, 0)->kind == T_LPAREN && !raw_peek(pp, 0)->has_space)
	{
		const char** params = NULL;
		int count = 0;
		int capacity = 0;
		int awaits_name = 0;
		pp->input.pos += 1;
		macro->is_function_like = 1;
		while (!raw_at_line_end(pp) && raw_peek(pp, 0)->kind != T_RPAREN)
		{
			Token* param = raw_peek(pp, 0);
			const char* param_name = NULL;
			if (param->kind == T_ELLIPSIS)
			{
				macro->is_variadic = 1;
				param_name = "__VA_ARGS__";
			}
			else if (is_name(param))
			{
				int earlier;
				param_name = param->text;
				for (earlier = 0; earlier < count; earlier += 1)
				{
					if (strcmp(params[earlier], param_name) != 0) continue;
					diag_error(pp->diagnostics, "ddc.pp.malformed-define", param->offset,
					           "'%s' names two parameters of '%s'", param_name, macro->name);
					break;
				}
			}
			else
			{
				break;
			}
			if (count + 1 > capacity)
			{
				capacity = capacity != 0 ? capacity * 2 : 4;
				params = (const char**)xrealloc((void*)params, (size_t)capacity * sizeof(const char*));
			}
			awaits_name = 0;
			params[count] = param_name;
			count += 1;
			pp->input.pos += 1;
			if (macro->is_variadic || raw_at_line_end(pp) || raw_peek(pp, 0)->kind != T_COMMA) break;
			pp->input.pos += 1;
			awaits_name = 1;
		}
		if (!awaits_name && !raw_at_line_end(pp) && raw_peek(pp, 0)->kind == T_RPAREN)
		{
			pp->input.pos += 1;
		}
		else
		{
			diag_error(pp->diagnostics, "ddc.pp.malformed-define",
			           raw_at_line_end(pp) ? offset : raw_peek(pp, 0)->offset,
			           "expected %s in the parameter list of '%s'", awaits_name ? "a parameter name" : "',' or ')'",
			           macro->name);
			raw_skip_line(pp);
		}
		/* The names live in the arena, as long as the macro does. */
		if (count > 0)
		{
			const char** names = (const char**)arena_alloc(pp->arena, (size_t)count * sizeof(const char*));
			memcpy((void*)names, (const void*)params, (size_t)count * sizeof(const char*));
			macro->params = names;
		}
		xfree((void*)params);
		macro->param_count = count;
	}

	buf_init(&body);
	while (!raw_at_line_end(pp))
	{
		Token token = pp->input.tokens[pp->input.pos];
		token.at_line_start = 0;
		buf_push(&body, token);
		pp->input.pos += 1;
	}
	if (body.count > 0)
	{
		macro->body = (Token*)arena_alloc(pp->arena, (size_t)body.count * sizeof(Token));
		memcpy(macro->body, body.data, (size_t)body.count * sizeof(Token));
		macro->body_count = body.count;
		macro->body[0].has_space = 0;
		macro->body_start = macro->body[0].offset;
		macro->body_end = macro->body[body.count - 1].offset + macro->body[body.count - 1].length;
	}
	buf_free(&body);
}

static int check_conditional_depth(Preprocessor* pp, int depth, int offset)
{
	if (depth < DDC_MAX_NESTING) return 1;
	diag_fatal(pp->diagnostics, "ddc.pp.conditional-depth", offset, "conditional directives nested more than %d deep",
	           DDC_MAX_NESTING);
	return 0;
}

typedef struct
{
	unsigned char taken;   /* some branch of this conditional has run */
	unsigned char in_else; /* #else has been seen */
} Conditional;

/* #else ends the choices of a conditional: nothing but #endif may follow it. */
static void check_after_else(Preprocessor* pp, Conditional* conditional, const Token* directive)
{
	if (conditional->in_else)
	{
		diag_error(pp->diagnostics, "ddc.pp.unbalanced-conditional", directive->offset, "'#%s' after '#else'",
		           directive->text);
	}
	if (spelled(directive, "else")) conditional->in_else = 1;
}

/* Skips to the matching #else, #elif or #endif of a false branch. `taken`
   records whether any branch of this conditional has been taken. */
static int skip_false_branch(Preprocessor* pp, Conditional* conditional, int outer_depth)
{
	int depth = 0;
	for (;;)
	{
		Token* token;
		if (pp->input.pos >= pp->input.count) return 0;
		token = &pp->input.tokens[pp->input.pos];
		if (token->kind == T_HASH && token->at_line_start && !raw_peek(pp, 1)->at_line_start)
		{
			Token* directive = raw_peek(pp, 1);
			if (spelled(directive, "if") || spelled(directive, "ifdef") || spelled(directive, "ifndef"))
			{
				if (!check_conditional_depth(pp, outer_depth + depth, token->offset)) return 0;
				depth += 1;
			}
			else if (spelled(directive, "endif"))
			{
				if (depth == 0)
				{
					pp->input.pos += 2;
					raw_skip_line(pp);
					return 0;
				}
				depth -= 1;
			}
			else if (depth == 0 && (spelled(directive, "else") || spelled(directive, "elif") ||
			                        spelled(directive, "elifdef") || spelled(directive, "elifndef")))
			{
				if (conditional->taken)
				{
					/* A branch already ran, so keep skipping to #endif. */
					check_after_else(pp, conditional, directive);
					pp->input.pos += 2;
					raw_skip_line(pp);
					continue;
				}
				return 1; /* the caller evaluates this branch */
			}
		}
		pp->input.pos += 1;
	}
}

static void handle_directive(Preprocessor* pp, Conditional* stack, int* depth, TokenBuf* out)
{
	int offset = pp->input.tokens[pp->input.pos].offset;
	Token* directive;

	pp->input.pos += 1;              /* '#' */
	if (raw_at_line_end(pp)) return; /* a bare # is a null directive */
	directive = raw_peek(pp, 0);

	if (spelled(directive, "define"))
	{
		pp->input.pos += 1;
		handle_define(pp, offset);
		return;
	}
	if (spelled(directive, "undef"))
	{
		pp->input.pos += 1;
		if (!raw_at_line_end(pp) && raw_peek(pp, 0)->text != NULL)
		{
			undefine(pp, raw_peek(pp, 0)->text);
		}
		raw_skip_line(pp);
		return;
	}
	if (spelled(directive, "include"))
	{
		pp->input.pos += 1;
		handle_include(pp, offset, out);
		return;
	}
	if (spelled(directive, "if") || spelled(directive, "ifdef") || spelled(directive, "ifndef"))
	{
		int condition;
		int is_ifdef = spelled(directive, "ifdef");
		int is_ifndef = spelled(directive, "ifndef");
		if (!check_conditional_depth(pp, *depth, offset)) return;
		pp->input.pos += 1;
		if (is_ifdef || is_ifndef)
		{
			const char* name = raw_at_line_end(pp) ? NULL : raw_peek(pp, 0)->text;
			condition = name != NULL && find_macro(pp, name) != NULL;
			if (is_ifndef) condition = !condition;
			raw_skip_line(pp);
		}
		else
		{
			condition = evaluate_condition(pp, offset) != 0;
		}
		stack[*depth].taken = (unsigned char)condition;
		stack[*depth].in_else = 0;
		*depth += 1;
		if (!condition)
		{
			/* skip_false_branch stops either on #endif, which closes the
			   conditional, or on the '#' of an #else/#elif that the main loop
			   then dispatches with this conditional still on the stack. */
			if (!skip_false_branch(pp, &stack[*depth - 1], *depth)) *depth -= 1;
		}
		return;
	}
	if (spelled(directive, "elif") || spelled(directive, "elifdef") || spelled(directive, "elifndef") ||
	    spelled(directive, "else"))
	{
		int taken = *depth > 0 ? stack[*depth - 1].taken : 0;
		int condition = 0;
		int is_else = spelled(directive, "else");
		int is_elifdef = spelled(directive, "elifdef");
		int is_elifndef = spelled(directive, "elifndef");
		pp->input.pos += 1;
		if (*depth == 0)
		{
			diag_error(pp->diagnostics, "ddc.pp.unbalanced-conditional", offset, "'#%s' without a matching '#if'",
			           directive->text);
			raw_skip_line(pp);
			return;
		}
		check_after_else(pp, &stack[*depth - 1], directive);
		if (is_else)
		{
			condition = !taken;
			raw_skip_line(pp);
		}
		else if (is_elifdef || is_elifndef)
		{
			const char* name = raw_at_line_end(pp) ? NULL : raw_peek(pp, 0)->text;
			condition = name != NULL && find_macro(pp, name) != NULL;
			if (is_elifndef) condition = !condition;
			condition = condition && !taken;
			raw_skip_line(pp);
		}
		else
		{
			condition = !taken && evaluate_condition(pp, offset) != 0;
		}
		if (condition)
		{
			stack[*depth - 1].taken = 1;
			return;
		}
		if (!skip_false_branch(pp, &stack[*depth - 1], *depth)) *depth -= 1;
		return;
	}
	if (spelled(directive, "endif"))
	{
		pp->input.pos += 1;
		if (*depth == 0)
		{
			diag_error(pp->diagnostics, "ddc.pp.unbalanced-conditional", offset, "'#endif' without a matching '#if'");
		}
		else
		{
			*depth -= 1;
		}
		raw_skip_line(pp);
		return;
	}
	if (spelled(directive, "error"))
	{
		StrBuf message;
		pp->input.pos += 1;
		sb_init(&message);
		while (!raw_at_line_end(pp))
		{
			/* The text as written: tokens that touched, as in don't or a+b,
			   stay together. */
			if (message.count > 0 && pp->input.tokens[pp->input.pos].has_space)
			{
				sb_addch(&message, ' ');
			}
			spell_token(pp, &message, &pp->input.tokens[pp->input.pos]);
			pp->input.pos += 1;
		}
		diag_error(pp->diagnostics, "ddc.pp.error-directive", offset, "%s",
		           message.data != NULL ? message.data : "#error");
		sb_free(&message);
		return;
	}
	if (spelled(directive, "warning"))
	{
		StrBuf message;
		pp->input.pos += 1;
		sb_init(&message);
		while (!raw_at_line_end(pp))
		{
			if (message.count > 0 && pp->input.tokens[pp->input.pos].has_space)
			{
				sb_addch(&message, ' ');
			}
			spell_token(pp, &message, &pp->input.tokens[pp->input.pos]);
			pp->input.pos += 1;
		}
		diag_warning(pp->diagnostics, "ddc.pp.warning-directive", "preprocessor", offset, "%s",
		             message.data != NULL ? message.data : "#warning");
		sb_free(&message);
		return;
	}
	if (spelled(directive, "pragma"))
	{
		pp->input.pos += 1;
		handle_pragma(pp, offset);
		return;
	}
	if (spelled(directive, "line"))
	{
		pp->input.pos += 1;
		handle_line(pp, offset);
		return;
	}

	diag_error(pp->diagnostics, "ddc.pp.unknown-directive", offset, "unknown preprocessing directive '#%s'",
	           directive->text != NULL ? directive->text : "?");
	raw_skip_line(pp);
}

/* -------------------------------------------------------------------- driver */

static int run_tokens(Preprocessor* pp, Token* tokens, int count, TokenBuf* out)
{
	TokenCursor saved = pp->input;
	Conditional stack[DDC_MAX_NESTING];
	int depth = 0;

	pp->input.tokens = tokens;
	pp->input.count = count;
	pp->input.pos = 0;

	while (!pp_read_failed(pp) && !pp->diagnostics->fatal &&
	       (pp->input.pos < pp->input.count || pp->pushback.count > 0))
	{
		if (pp->pushback.count == 0)
		{
			Token* token = &pp->input.tokens[pp->input.pos];
			if (token->kind == T_HASH && token->at_line_start)
			{
				handle_directive(pp, stack, &depth, out);
				continue;
			}
		}
		{
			Token token = next_token(pp);
			if (token.kind == T_EOF) break;
			if (try_expand(pp, token, out)) continue;
			token.pack = (unsigned char)pp->pack;
			buf_push(out, token);
		}
	}

	if (depth != 0 && !pp_read_failed(pp))
	{
		diag_error(pp->diagnostics, "ddc.pp.unbalanced-conditional", -1,
		           "%d unterminated conditional directive(s) at end of file", depth);
	}
	pp->input = saved;
	return !pp_read_failed(pp) && pp->diagnostics->error_count == 0;
}

/* Runs text the preprocessor itself supplies, the target's prelude or the -D
   definitions, as though it were a file included before the source. */
static void run_text(Preprocessor* pp, const char* name, const char* text, TokenBuf* out)
{
	size_t length = strlen(text);
	char* copy = (char*)xmalloc(length + 1);
	SourceFile* file = (SourceFile*)xcalloc(1, sizeof(SourceFile));
	TokenStream tokens;
	memcpy(copy, text, length + 1);
	source_file_init(file, name, copy, length);
	diag_add_owned_file(pp->diagnostics, file);
	memset(&tokens, 0, sizeof(tokens));
	lex_preprocessing_file(file, pp->diagnostics, pp->arena, &pp->options, &tokens);
	run_tokens(pp, tokens.tokens, tokens.count, out);
	xfree(tokens.tokens);
}

/* What a DOS source written for libdos's cc expects to find: its builtins
   declared, and the memory-model and calling-convention keywords of 16-bit
   compilers accepted and ignored, as cc ignores them. */
static const char dos_prelude[] =
	"#define __far\n#define _far\n#define __near\n#define _near\n"
	"#define __huge\n#define _huge\n#define __interrupt\n#define _interrupt\n"
	"#define __cdecl\n#define _cdecl\n#define __attribute__(x)\n"
	"int __int21(int, int, int, int);\n"
	"int __int21si(int, int, int, int, int);\n"
	"int __int21di(int, int, int, int, int);\n"
	"int __int10(int, int, int, int);\n"
	"int __int13(int, int, int, int);\n"
	"int __int13si(int, int, int, int, int);\n"
	"int __int16(int, int, int, int);\n"
	"unsigned int __seg(void);\n"
	"unsigned int __psp(void);\n"
	"void __far_copy(unsigned int, unsigned int, unsigned int, unsigned int, unsigned int);\n"
	"int __inb(int);\n"
	"void __outb(int, int);\n"
	"extern int __cf;\nextern int __zf;\n"
	"extern int __bx;\nextern int __cx;\nextern int __dx;\n";

/* The spellings of Microsoft's C that ddc's headers and Windows sources share.
   x64 has one calling convention, so the names of the others mean nothing. */
static const char x64_prelude[] =
	"#define __cdecl\n#define __stdcall\n#define __fastcall\n"
	"#define __int8 char\n#define __int16 short\n#define __int32 int\n#define __int64 long long\n"
	"#define __inline inline\n#define __forceinline inline\n";

static void define_target(Preprocessor* pp, TokenBuf* out)
{
	if (target_kind() == TARGET_DOS)
	{
		define_number(pp, "__DOS__", 1);
		define_number(pp, "_M_I86", 1);
		define_number(pp, "__LIBDOS__", 1);
		run_text(pp, "<dos>", dos_prelude, out);
		return;
	}
	run_text(pp, "<x64>", x64_prelude, out);
	define_number(pp, "_WIN32", 1);
	define_number(pp, "_WIN64", 1);
	define_number(pp, "__x86_64__", 1);
	define_number(pp, "_M_X64", 100);
	define_number(pp, "_M_AMD64", 100);
}

/* -D NAME is NAME defined as 1, and -D NAME=VALUE defines it as VALUE. */
static void define_from_command_line(Preprocessor* pp, const PPConfig* config, TokenBuf* out)
{
	StrBuf text;
	int index;
	if (config->define_count == 0) return;
	sb_init(&text);
	for (index = 0; index < config->define_count; index += 1)
	{
		const char* definition = config->defines[index];
		const char* equals = strchr(definition, '=');
		sb_add(&text, "#define ");
		if (equals == NULL)
		{
			sb_add(&text, definition);
			sb_add(&text, " 1\n");
			continue;
		}
		sb_addn(&text, definition, (size_t)(equals - definition));
		sb_add(&text, " ");
		sb_add(&text, equals + 1);
		sb_add(&text, "\n");
	}
	run_text(pp, "<command line>", text.data, out);
	sb_free(&text);
}

int pp_run(TokenStream* input, SourceFile* primary, Diagnostics* diagnostics, Arena* arena, const LangOptions* options,
           const IncludePaths* includes, TokenStream* out)
{
	PPConfig config;
	memset(&config, 0, sizeof(config));
	if (includes != NULL) config.includes = *includes;
	return pp_run_config(input, primary, diagnostics, arena, options, &config, out);
}

int pp_run_config(TokenStream* input, SourceFile* primary, Diagnostics* diagnostics, Arena* arena,
                  const LangOptions* options, const PPConfig* config, TokenStream* out)
{
	Preprocessor pp;
	TokenBuf result;
	Token end;
	int ok;

	memset(&pp, 0, sizeof(pp));
	pp.diagnostics = diagnostics;
	pp.arena = arena;
	pp.options = *options;
	pp.primary = primary;
	pp.macros = (Macro**)arena_alloc(arena, MACRO_BUCKETS * sizeof(Macro*));
	if (primary != NULL) source_file_clear_line_maps(primary);
	pp.includes = config->includes;
	pp.files = config->files;
	buf_init(&pp.pushback);
	buf_init(&result);

	define_number(&pp, "__STDC__", 1);
	define_number(&pp, "__STDC_HOSTED__", 1);
	define_number(&pp, "__STDC_VERSION__",
	              options->standard >= LANG_C23   ? 202311LL
	              : options->standard == LANG_C17 ? 201710LL
	                                              : 201112LL);
	define_number(&pp, "__ddc__", 1);
	define_builtin(&pp, "__LINE__");
	define_builtin(&pp, "__FILE__");
	define_target(&pp, &result);
	define_from_command_line(&pp, config, &result);

	ok = run_tokens(&pp, input->tokens, input->count, &result);

	/* Publish the backtraces of the tokens that survived expansion, so a
	   diagnostic raised at an offset is told what produced the text there. */
	{
		int index;
		for (index = 0; index < result.count; index += 1)
		{
			if (result.data[index].expansion == NULL) continue;
			diag_register_expansion(diagnostics, result.data[index].offset, result.data[index].expansion);
		}
		for (index = 0; index < result.count; index += 1)
		{
			if (!lex_validate_number(&result.data[index], diagnostics)) ok = 0;
			if (!lex_validate_literal(&result.data[index], diagnostics)) ok = 0;
		}
	}

	end = eof_token();
	if (primary != NULL) end.offset = primary->base + (int)primary->length;
	buf_push(&result, end);

	out->tokens = result.data;
	out->count = result.count;
	out->arena = arena;
	out->libraries = pp.libraries;

	buf_free(&pp.pushback);
	return ok;
}
