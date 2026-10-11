#include "lex.h"

#include <float.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct
{
	const char* name;
	TokenKind kind;
	LangStandard since; /* the first standard in which this spelling is a keyword */
} KeywordEntry;

static const KeywordEntry keyword_table[] = {{"auto", T_KW_AUTO, LANG_C11},
                                             {"break", T_KW_BREAK, LANG_C11},
                                             {"case", T_KW_CASE, LANG_C11},
                                             {"char", T_KW_CHAR, LANG_C11},
                                             {"const", T_KW_CONST, LANG_C11},
                                             {"continue", T_KW_CONTINUE, LANG_C11},
                                             {"default", T_KW_DEFAULT, LANG_C11},
                                             {"do", T_KW_DO, LANG_C11},
                                             {"double", T_KW_DOUBLE, LANG_C11},
                                             {"else", T_KW_ELSE, LANG_C11},
                                             {"enum", T_KW_ENUM, LANG_C11},
                                             {"extern", T_KW_EXTERN, LANG_C11},
                                             {"float", T_KW_FLOAT, LANG_C11},
                                             {"for", T_KW_FOR, LANG_C11},
                                             {"goto", T_KW_GOTO, LANG_C11},
                                             {"if", T_KW_IF, LANG_C11},
                                             {"inline", T_KW_INLINE, LANG_C11},
                                             {"int", T_KW_INT, LANG_C11},
                                             {"long", T_KW_LONG, LANG_C11},
                                             {"register", T_KW_REGISTER, LANG_C11},
                                             {"restrict", T_KW_RESTRICT, LANG_C11},
                                             {"return", T_KW_RETURN, LANG_C11},
                                             {"short", T_KW_SHORT, LANG_C11},
                                             {"signed", T_KW_SIGNED, LANG_C11},
                                             {"sizeof", T_KW_SIZEOF, LANG_C11},
                                             {"static", T_KW_STATIC, LANG_C11},
                                             {"struct", T_KW_STRUCT, LANG_C11},
                                             {"switch", T_KW_SWITCH, LANG_C11},
                                             {"typedef", T_KW_TYPEDEF, LANG_C11},
                                             {"union", T_KW_UNION, LANG_C11},
                                             {"unsigned", T_KW_UNSIGNED, LANG_C11},
                                             {"void", T_KW_VOID, LANG_C11},
                                             {"volatile", T_KW_VOLATILE, LANG_C11},
                                             {"while", T_KW_WHILE, LANG_C11},
                                             {"_Bool", T_KW_BOOL, LANG_C11},
                                             {"_Static_assert", T_KW_STATIC_ASSERT, LANG_C11},
                                             {"_Alignof", T_KW_ALIGNOF, LANG_C11},
                                             {"_Alignas", T_KW_ALIGNAS, LANG_C11},
                                             {"_Thread_local", T_KW_THREAD_LOCAL, LANG_C11},
                                             {"_Generic", T_KW_GENERIC, LANG_C11},
                                             {"__inline", T_KW_INLINE, LANG_C11},
                                             {"__restrict", T_KW_RESTRICT, LANG_C11},
                                             {"__typeof__", T_KW_TYPEOF, LANG_C11},
                                             /* C23 promoted these from library macros to keywords. */
                                             {"bool", T_KW_BOOL, LANG_C23},
                                             {"true", T_KW_TRUE, LANG_C23},
                                             {"false", T_KW_FALSE, LANG_C23},
                                             {"static_assert", T_KW_STATIC_ASSERT, LANG_C23},
                                             {"alignof", T_KW_ALIGNOF, LANG_C23},
                                             {"alignas", T_KW_ALIGNAS, LANG_C23},
                                             {"thread_local", T_KW_THREAD_LOCAL, LANG_C23},
                                             {"typeof", T_KW_TYPEOF, LANG_C23},
                                             {"typeof_unqual", T_KW_TYPEOF_UNQUAL, LANG_C23},
                                             {"nullptr", T_KW_NULLPTR, LANG_C23},
                                             {"constexpr", T_KW_CONSTEXPR, LANG_C23},
                                             {NULL, T_EOF, LANG_C11}};

static const char* token_names[T_TOKEN_KIND_COUNT];
static int token_names_ready = 0;
static const char unknown_name[] = "?";

static void init_token_names(void)
{
	int index;
	if (token_names_ready) return;
	for (index = 0; index < T_TOKEN_KIND_COUNT; index += 1) token_names[index] = unknown_name;
	token_names[T_EOF] = "end of file";
	token_names[T_OTHER] = "unknown character";
	token_names[T_IDENT] = "identifier";
	token_names[T_INT_LIT] = "integer literal";
	token_names[T_FLOAT_LIT] = "floating literal";
	token_names[T_STR_LIT] = "string literal";
	token_names[T_CHAR_LIT] = "character literal";
	token_names[T_LPAREN] = "(";
	token_names[T_RPAREN] = ")";
	token_names[T_LBRACE] = "{";
	token_names[T_RBRACE] = "}";
	token_names[T_LBRACKET] = "[";
	token_names[T_RBRACKET] = "]";
	token_names[T_SEMI] = ";";
	token_names[T_COMMA] = ",";
	token_names[T_DOT] = ".";
	token_names[T_ARROW] = "->";
	token_names[T_ELLIPSIS] = "...";
	token_names[T_PLUS] = "+";
	token_names[T_MINUS] = "-";
	token_names[T_STAR] = "*";
	token_names[T_SLASH] = "/";
	token_names[T_PERCENT] = "%";
	token_names[T_AMP] = "&";
	token_names[T_PIPE] = "|";
	token_names[T_CARET] = "^";
	token_names[T_TILDE] = "~";
	token_names[T_BANG] = "!";
	token_names[T_SHL] = "<<";
	token_names[T_SHR] = ">>";
	token_names[T_LT] = "<";
	token_names[T_GT] = ">";
	token_names[T_LE] = "<=";
	token_names[T_GE] = ">=";
	token_names[T_EQ] = "==";
	token_names[T_NE] = "!=";
	token_names[T_ANDAND] = "&&";
	token_names[T_OROR] = "||";
	token_names[T_QUESTION] = "?";
	token_names[T_COLON] = ":";
	token_names[T_HASH] = "#";
	token_names[T_HASH_HASH] = "##";
	token_names[T_ASSIGN] = "=";
	token_names[T_PLUS_ASSIGN] = "+=";
	token_names[T_MINUS_ASSIGN] = "-=";
	token_names[T_STAR_ASSIGN] = "*=";
	token_names[T_SLASH_ASSIGN] = "/=";
	token_names[T_PERCENT_ASSIGN] = "%=";
	token_names[T_AMP_ASSIGN] = "&=";
	token_names[T_PIPE_ASSIGN] = "|=";
	token_names[T_CARET_ASSIGN] = "^=";
	token_names[T_SHL_ASSIGN] = "<<=";
	token_names[T_SHR_ASSIGN] = ">>=";
	token_names[T_INC] = "++";
	token_names[T_DEC] = "--";
	{
		int entry;
		/* The table lists the earliest spelling first, so keep that one: it is
		   valid in every standard ddc accepts. */
		for (entry = 0; keyword_table[entry].name != NULL; entry += 1)
		{
			TokenKind kind = keyword_table[entry].kind;
			if (token_names[kind] == unknown_name) token_names[kind] = keyword_table[entry].name;
		}
	}
	token_names_ready = 1;
}

const char* token_kind_name(TokenKind kind)
{
	init_token_names();
	if (kind < 0 || kind >= T_TOKEN_KIND_COUNT) return "?";
	return token_names[kind];
}

const char* token_kind_spelling(TokenKind kind)
{
	switch (kind)
	{
	case T_EOF:
	case T_OTHER:
	case T_IDENT:
	case T_INT_LIT:
	case T_FLOAT_LIT:
	case T_STR_LIT:
	case T_CHAR_LIT: return NULL;
	default: break;
	}
	if (kind < 0 || kind >= T_TOKEN_KIND_COUNT) return NULL;
	init_token_names();
	return token_names[kind] != unknown_name ? token_names[kind] : NULL;
}

TokenKind lex_keyword_lookup(const char* text, int length, const LangOptions* options)
{
	int index;
	if (options->enable_defer && length == 5 && memcmp("defer", text, 5) == 0) return T_KW_DEFER;
	for (index = 0; keyword_table[index].name != NULL; index += 1)
	{
		const char* candidate = keyword_table[index].name;
		if (keyword_table[index].since > options->standard) continue;
		if ((int)strlen(candidate) == length && memcmp(candidate, text, (size_t)length) == 0)
		{
			return keyword_table[index].kind;
		}
	}
	return T_IDENT;
}

void lang_options_defaults(LangOptions* options)
{
	options->standard = LANG_C23;
	options->enable_defer = 0;
}

int lex_standard_from_name(const char* name, LangStandard* out)
{
	if (strcmp(name, "c11") == 0)
	{
		*out = LANG_C11;
		return 1;
	}
	if (strcmp(name, "c17") == 0 || strcmp(name, "c18") == 0)
	{
		*out = LANG_C17;
		return 1;
	}
	if (strcmp(name, "c23") == 0 || strcmp(name, "c2x") == 0)
	{
		*out = LANG_C23;
		return 1;
	}
	return 0;
}

static int is_ident_start(int c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '$';
}

static int is_ident_char(int c)
{
	return is_ident_start(c) || (c >= '0' && c <= '9');
}

static int is_digit(int c)
{
	return c >= '0' && c <= '9';
}

static int hex_value(int c)
{
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	return -1;
}

typedef struct
{
	SourceFile* file;
	Diagnostics* diagnostics;
	Arena* arena;
	const char* text;
	int* physical_offsets;
	int length;
	int pos;
	int line_start;
	int preprocessing;
	Token* tokens;
	int count;
	int capacity;
	LangOptions options;
	LexFault* faults; /* what is wrong with the token being read, in order */
} Lexer;

static int lex_offset(const Lexer* lexer, int position)
{
	if (position > lexer->length) position = lexer->length;
	return lexer->file->base + (lexer->physical_offsets != NULL ? lexer->physical_offsets[position] : position);
}

/* Reports an error, or while preprocessing keeps it on the token: what a
   skipped group or an unused macro holds need not be valid C. */
static void lex_fault(Lexer* lexer, const char* code, int offset, const char* message)
{
	LexFault** link = &lexer->faults;
	if (!lexer->preprocessing)
	{
		diag_error(lexer->diagnostics, code, offset, "%s", message);
		return;
	}
	while (*link != NULL) link = &(*link)->next;
	*link = (LexFault*)arena_alloc(lexer->arena, sizeof(LexFault));
	(*link)->code = code;
	(*link)->offset = offset;
	(*link)->message = arena_strndup(lexer->arena, message, strlen(message));
	(*link)->next = NULL;
}

static int splice_length(const char* text, int length, int position)
{
	if (text[position] != '\\' || position + 1 >= length) return 0;
	if (text[position + 1] == '\n') return 2;
	if (text[position + 1] == '\r' && position + 2 < length && text[position + 2] == '\n') return 3;
	return 0;
}

/* Phase 2 precedes tokenisation, including inside identifiers and comments.
   Keep physical offsets so removing splices never changes source edits. */
static void splice_source(Lexer* lexer)
{
	int input;
	int output = 0;
	int length = lexer->length;
	char* text;
	for (input = 0; input < length; input += 1)
	{
		if (splice_length(lexer->text, length, input) != 0) break;
	}
	if (input == length) return;
	text = (char*)arena_alloc(lexer->arena, (size_t)length + 1);
	lexer->physical_offsets = (int*)arena_alloc(lexer->arena, ((size_t)length + 1) * sizeof(int));
	for (input = 0; input < length;)
	{
		int splice = splice_length(lexer->text, length, input);
		if (splice != 0)
		{
			input += splice;
			continue;
		}
		lexer->physical_offsets[output] = input;
		text[output++] = lexer->text[input++];
	}
	text[output] = '\0';
	lexer->physical_offsets[output] = length;
	lexer->text = text;
	lexer->length = output;
}

static void push_token(Lexer* lexer, Token token)
{
	if (lexer->count + 1 > lexer->capacity)
	{
		lexer->capacity = lexer->capacity != 0 ? lexer->capacity * 2 : 256;
		lexer->tokens = (Token*)xrealloc(lexer->tokens, (size_t)lexer->capacity * sizeof(Token));
	}
	lexer->tokens[lexer->count] = token;
	lexer->count += 1;
}

static int peek_at(Lexer* lexer, int ahead)
{
	int index = lexer->pos + ahead;
	if (index >= lexer->length) return -1;
	return (unsigned char)lexer->text[index];
}

static void skip_trivia(Lexer* lexer)
{
	for (;;)
	{
		int c = peek_at(lexer, 0);
		if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v')
		{
			if (c == '\n') lexer->line_start = 1;
			lexer->pos += 1;
		}
		else if (c == '/' && peek_at(lexer, 1) == '/')
		{
			while (lexer->pos < lexer->length && lexer->text[lexer->pos] != '\n') lexer->pos += 1;
		}
		else if (c == '/' && peek_at(lexer, 1) == '*')
		{
			int start = lexer->pos;
			lexer->pos += 2;
			for (;;)
			{
				if (lexer->pos + 1 >= lexer->length)
				{
					diag_error(lexer->diagnostics, "ddc.lex.unterminated-comment", lex_offset(lexer, start),
					           "unterminated block comment");
					lexer->pos = lexer->length;
					break;
				}
				if (lexer->text[lexer->pos] == '*' && lexer->text[lexer->pos + 1] == '/')
				{
					lexer->pos += 2;
					break;
				}
				lexer->pos += 1;
			}
		}
		else
		{
			return;
		}
	}
}

/* Decodes one escape sequence starting at the backslash and returns its value. */
/* Escapes that name a Unicode code point rather than a code unit value: a \u
   or \U sequence. The caller encodes the code point for the literal's width,
   while any other escape supplies the unit value as written. */
static unsigned long long read_universal_character(Lexer* lexer, int digits)
{
	unsigned long long value = 0;
	int index;
	int start = lexer->pos;
	for (index = 0; index < digits; index += 1)
	{
		int digit = hex_value(peek_at(lexer, 0));
		if (digit < 0) break;
		value = value * 16 + (unsigned long long)digit;
		lexer->pos += 1;
	}
	if (index != digits)
	{
		lex_fault(lexer, "ddc.lex.invalid-universal-character", lex_offset(lexer, start),
		          digits == 4 ? "\\u needs 4 hexadecimal digits" : "\\U needs 8 hexadecimal digits");
		return 0;
	}
	/* C23 6.4.3: a universal character name may not name a surrogate or a code
	   point outside Unicode. */
	if (value > 0x10ffffull || (value >= 0xd800ull && value <= 0xdfffull))
	{
		char message[64];
		snprintf(message, sizeof(message), "\\%c%0*llX is not a Unicode code point", digits == 4 ? 'u' : 'U', digits,
		         value);
		lex_fault(lexer, "ddc.lex.invalid-universal-character", lex_offset(lexer, start), message);
		return 0;
	}
	return value;
}

static unsigned long long read_escape(Lexer* lexer, int* is_code_point)
{
	int c;
	*is_code_point = 0;
	lexer->pos += 1; /* consume backslash */
	c = peek_at(lexer, 0);
	lexer->pos += 1;
	switch (c)
	{
	case 'u': *is_code_point = 1; return read_universal_character(lexer, 4);
	case 'U': *is_code_point = 1; return read_universal_character(lexer, 8);
	case 'n': return '\n';
	case 't': return '\t';
	case 'r': return '\r';
	case '0':
	case '1':
	case '2':
	case '3':
	case '4':
	case '5':
	case '6':
	case '7':
	{
		unsigned long long value = (unsigned long long)(c - '0');
		int digits = 1;
		while (digits < 3)
		{
			int next = peek_at(lexer, 0);
			if (next < '0' || next > '7') break;
			value = value * 8 + (unsigned long long)(next - '0');
			lexer->pos += 1;
			digits += 1;
		}
		return value;
	}
	case 'x':
	{
		unsigned long long value = 0;
		int digits = 0;
		for (;;)
		{
			int digit = hex_value(peek_at(lexer, 0));
			if (digit < 0) break;
			value = value * 16 + (unsigned long long)digit;
			lexer->pos += 1;
			digits += 1;
		}
		if (digits == 0)
			lex_fault(lexer, "ddc.lex.invalid-hex-escape", lex_offset(lexer, lexer->pos), "\\x needs hex digits");
		return value;
	}
	case 'a': return 7;
	case 'b': return 8;
	case 'f': return 12;
	case 'v': return 11;
	case 'e': return 27;
	case '\\': return '\\';
	case '\'': return '\'';
	case '"': return '"';
	case '?': return '?';
	case '\n':
	case '\r':
		lex_fault(lexer, "ddc.lex.unknown-escape", lex_offset(lexer, lexer->pos - 1), "newline in escape sequence");
		return 0;
	default:
	{
		char message[40];
		snprintf(message, sizeof(message), "unknown escape sequence '\\%c'", c);
		lex_fault(lexer, "ddc.lex.unknown-escape", lex_offset(lexer, lexer->pos - 1), message);
		return (unsigned long long)(c < 0 ? 0 : c);
	}
	}
}

#define NUMBER_INVALID_DIGIT 1
#define NUMBER_INVALID_FORM 2

#define LITERAL_UNTERMINATED_STRING 1
#define LITERAL_UNTERMINATED_CHAR 2
#define LITERAL_EMPTY_CHAR 3

int lex_validate_literal(const Token* token, Diagnostics* diagnostics)
{
	const LexFault* fault;
	/* The error belongs to the opening quote, after any encoding prefix. */
	int quote = token->offset + (token->prefix == LIT_PREFIX_U8 ? 2 : token->prefix == LIT_PREFIX_NONE ? 0 : 1);
	for (fault = token->fault; fault != NULL; fault = fault->next)
	{
		diag_error(diagnostics, fault->code, fault->offset, "%s", fault->message);
	}
	switch (token->literal_error)
	{
	case LITERAL_UNTERMINATED_STRING:
		diag_error(diagnostics, "ddc.lex.unterminated-string", quote, "unterminated string literal");
		return 0;
	case LITERAL_UNTERMINATED_CHAR:
		diag_error(diagnostics, "ddc.lex.unterminated-char", quote, "unterminated character literal");
		return 0;
	case LITERAL_EMPTY_CHAR: diag_error(diagnostics, "ddc.lex.empty-char", quote, "empty character literal"); return 0;
	default: return token->fault == NULL;
	}
}

int lex_validate_number(const Token* token, Diagnostics* diagnostics)
{
	if (token->number_error == 0) return 1;
	if (token->number_error == NUMBER_INVALID_DIGIT)
	{
		diag_error(diagnostics, "ddc.lex.invalid-digit", token->offset, "invalid digit in integer literal");
	}
	else
	{
		diag_error(diagnostics, "ddc.lex.invalid-number", token->offset, "invalid or out-of-range numeric literal '%s'",
		           token->text != NULL ? token->text : "");
	}
	return 0;
}

/* Scan a digit sequence, not separators next to a prefix, suffix or exponent.
   Unsigned arithmetic is bounded before every multiplication. */
static int number_digits(const char* text, int* cursor, int base, unsigned long long* value, int* overflow)
{
	int count = 0;
	for (;;)
	{
		int digit = hex_value((unsigned char)text[*cursor]);
		if (digit < 0 || digit >= base) break;
		if (*value > (~0ull - (unsigned int)digit) / (unsigned int)base) *overflow = 1;
		*value = *value * (unsigned int)base + (unsigned int)digit;
		*cursor += 1;
		count += 1;
		if (text[*cursor] == '\'')
		{
			digit = hex_value((unsigned char)text[*cursor + 1]);
			if (digit < 0 || digit >= base) break;
			*cursor += 1;
		}
	}
	return count;
}

static int number_suffix(const char* text, int* cursor, Token* token)
{
	char first;
	if (text[*cursor] == 'u' || text[*cursor] == 'U')
	{
		token->is_unsigned = 1;
		*cursor += 1;
	}
	first = text[*cursor];
	if (first == 'l' || first == 'L')
	{
		token->width = LIT_LONG;
		*cursor += 1;
		if (text[*cursor] == first)
		{
			token->width = LIT_LLONG;
			*cursor += 1;
		}
	}
	if (!token->is_unsigned && (text[*cursor] == 'u' || text[*cursor] == 'U'))
	{
		token->is_unsigned = 1;
		*cursor += 1;
	}
	return text[*cursor] == '\0';
}

static void lex_number(Lexer* lexer, Token* token)
{
	int start = lexer->pos;
	int cursor = 0;
	int base = 10;
	int digits;
	int is_float = 0;
	int exponent = 0;
	int overflow = 0;
	int valid = 1;
	int number_end;
	unsigned long long value = 0;
	const char* text;

	/* Maximal preprocessing-number munch: 0xE+1 and 12suffix are one invalid
	   C literal, never several seemingly valid adjacent tokens. */
	lexer->pos += 1;
	for (;;)
	{
		int c = peek_at(lexer, 0);
		int previous = (unsigned char)lexer->text[lexer->pos - 1];
		if (is_ident_char(c) || c == '.' || (c == '\'' && lexer->options.standard >= LANG_C23) ||
		    ((c == '+' || c == '-') && (previous == 'e' || previous == 'E' || previous == 'p' || previous == 'P')))
		{
			lexer->pos += 1;
		}
		else
		{
			break;
		}
	}
	text = arena_strndup(lexer->arena, lexer->text + start, (size_t)(lexer->pos - start));
	token->text = text;
	if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X'))
	{
		base = 16;
		cursor = 2;
	}
	else if (text[0] == '0' && (text[1] == 'b' || text[1] == 'B'))
	{
		base = 2;
		cursor = 2;
	}
	digits = number_digits(text, &cursor, base, &value, &overflow);
	if (base != 2 && text[cursor] == '.')
	{
		unsigned long long fraction = 0;
		int ignored_overflow = 0;
		is_float = 1;
		cursor += 1;
		digits += number_digits(text, &cursor, base, &fraction, &ignored_overflow);
	}
	if ((base == 10 && (text[cursor] == 'e' || text[cursor] == 'E')) ||
	    (base == 16 && (text[cursor] == 'p' || text[cursor] == 'P')))
	{
		unsigned long long power = 0;
		int ignored_overflow = 0;
		is_float = 1;
		exponent = 1;
		cursor += 1;
		if (text[cursor] == '+' || text[cursor] == '-') cursor += 1;
		if (number_digits(text, &cursor, 10, &power, &ignored_overflow) == 0) valid = 0;
	}
	number_end = cursor;
	if (digits == 0 || (is_float && base == 16 && !exponent)) valid = 0;
	if (is_float)
	{
		char* scratch;
		char* end;
		double limit;
		int read;
		int write = 0;
		token->kind = T_FLOAT_LIT;
		if (text[cursor] == 'f' || text[cursor] == 'F')
		{
			token->is_float32 = 1;
			cursor += 1;
		}
		else if (text[cursor] == 'l' || text[cursor] == 'L')
		{
			cursor += 1;
		}
		if (text[cursor] != '\0') valid = 0;
		scratch = arena_strndup(lexer->arena, text, (size_t)number_end);
		for (read = 0; read < number_end; read += 1)
		{
			if (scratch[read] != '\'') scratch[write++] = scratch[read];
		}
		scratch[write] = '\0';
		token->real = strtod(scratch, &end);
		if (*end != '\0') valid = 0;
		/* Rounding comes first: FLT_MAX is usually written a little above its
		   exact value. */
		limit = DBL_MAX;
		if (token->real > limit || (token->is_float32 && (double)(float)token->real > limit)) valid = 0;
	}
	else
	{
		token->kind = T_INT_LIT;
		if (base == 10 && text[0] == '0')
		{
			int read;
			value = 0;
			overflow = 0;
			for (read = 0; read < number_end; read += 1)
			{
				int digit;
				if (text[read] == '\'') continue;
				digit = text[read] - '0';
				if (digit >= 8)
				{
					token->number_error = NUMBER_INVALID_DIGIT;
					break;
				}
				if (value > (~0ull - (unsigned int)digit) / 8) overflow = 1;
				value = value * 8 + (unsigned int)digit;
			}
		}
		if (base == 2 && is_digit((unsigned char)text[cursor]))
		{
			token->number_error = NUMBER_INVALID_DIGIT;
		}
		if (!number_suffix(text, &cursor, token) || overflow) valid = 0;
		token->value = value;
		if (value > 0x7fffffffffffffffull)
		{
			/* A decimal constant with no 'u' suffix has only signed types in its
			   list (C23 6.4.4.1), so it must fit long long. Octal and hexadecimal
			   constants may take an unsigned type instead. */
			if (base == 10 && text[0] != '0' && !token->is_unsigned) valid = 0;
			else token->is_unsigned = 1;
		}
	}
	if (!valid && token->number_error == 0) token->number_error = NUMBER_INVALID_FORM;
	if (!lexer->preprocessing) lex_validate_number(token, lexer->diagnostics);
}

int lex_prefix_width(int prefix)
{
	if (prefix == LIT_PREFIX_U16 || prefix == LIT_PREFIX_WIDE) return 2;
	if (prefix == LIT_PREFIX_U32) return 4;
	return 1;
}

/* Appends one code unit of `width` bytes, little-endian, which is how both
   backends lay literal data out. */
static void append_unit(StrBuf* buffer, unsigned long long value, int width)
{
	int index;
	for (index = 0; index < width; index += 1)
	{
		sb_addch(buffer, (char)((value >> (8 * index)) & 0xff));
	}
}

/* Appends a code point in the literal's encoding: UTF-8 for a byte literal,
   UTF-16 with a surrogate pair where needed, or a single UTF-32 unit. */
static void append_code_point(StrBuf* buffer, unsigned long long code_point, int width)
{
	if (width == 4)
	{
		append_unit(buffer, code_point, 4);
		return;
	}
	if (width == 2)
	{
		if (code_point > 0xffffull)
		{
			unsigned long long rest = code_point - 0x10000ull;
			append_unit(buffer, 0xd800ull + (rest >> 10), 2);
			append_unit(buffer, 0xdc00ull + (rest & 0x3ffull), 2);
		}
		else
		{
			append_unit(buffer, code_point, 2);
		}
		return;
	}
	if (code_point < 0x80ull)
	{
		sb_addch(buffer, (char)code_point);
	}
	else if (code_point < 0x800ull)
	{
		sb_addch(buffer, (char)(0xc0 | (code_point >> 6)));
		sb_addch(buffer, (char)(0x80 | (code_point & 0x3f)));
	}
	else if (code_point < 0x10000ull)
	{
		sb_addch(buffer, (char)(0xe0 | (code_point >> 12)));
		sb_addch(buffer, (char)(0x80 | ((code_point >> 6) & 0x3f)));
		sb_addch(buffer, (char)(0x80 | (code_point & 0x3f)));
	}
	else
	{
		sb_addch(buffer, (char)(0xf0 | (code_point >> 18)));
		sb_addch(buffer, (char)(0x80 | ((code_point >> 12) & 0x3f)));
		sb_addch(buffer, (char)(0x80 | ((code_point >> 6) & 0x3f)));
		sb_addch(buffer, (char)(0x80 | (code_point & 0x3f)));
	}
}

/* Reads one UTF-8 sequence at the cursor. A literal with a wider unit has to
   understand its source as text rather than bytes, so malformed input is an
   error here where a plain string would simply copy the byte through. */
/* Decodes the UTF-8 sequence at bytes[*index], advancing it. `ok` reports
   whether the bytes were well formed. */
static unsigned long long decode_utf8(const char* bytes, int length, int* index, int* ok)
{
	unsigned char lead;
	int extra = 0;
	unsigned long long value = 0;
	int step;
	*ok = 1;
	if (*index >= length)
	{
		*ok = 0;
		return 0;
	}
	lead = (unsigned char)bytes[*index];
	*index += 1;
	if (lead < 0x80) return (unsigned long long)lead;
	if ((lead & 0xe0) == 0xc0)
	{
		extra = 1;
		value = (unsigned long long)(lead & 0x1f);
	}
	else if ((lead & 0xf0) == 0xe0)
	{
		extra = 2;
		value = (unsigned long long)(lead & 0x0f);
	}
	else if ((lead & 0xf8) == 0xf0)
	{
		extra = 3;
		value = (unsigned long long)(lead & 0x07);
	}
	else
	{
		*ok = 0;
		return 0;
	}
	for (step = 0; step < extra; step += 1)
	{
		unsigned char next;
		if (*index >= length)
		{
			*ok = 0;
			return 0;
		}
		next = (unsigned char)bytes[*index];
		if ((next & 0xc0) != 0x80)
		{
			*ok = 0;
			return 0;
		}
		value = (value << 6) | (unsigned long long)(next & 0x3f);
		*index += 1;
	}
	return value;
}

int lex_widen_literal(const char* bytes, int length, int width, StrBuf* out)
{
	int index = 0;
	while (index < length)
	{
		int ok = 0;
		unsigned long long code_point = decode_utf8(bytes, length, &index, &ok);
		if (!ok) return 0;
		append_code_point(out, code_point, width);
	}
	return 1;
}

/* Reads one UTF-8 sequence at the cursor. A literal with a wider unit has to
   understand its source as text rather than bytes, so malformed input is an
   error here where a plain string would simply copy the byte through. */
static unsigned long long read_source_code_point(Lexer* lexer)
{
	int start = lexer->pos;
	int index = lexer->pos;
	int ok = 0;
	unsigned long long value = decode_utf8(lexer->text, lexer->length, &index, &ok);
	if (!ok)
	{
		lex_fault(lexer, "ddc.lex.invalid-utf8", lex_offset(lexer, start), "the literal is not valid UTF-8");
		lexer->pos += 1;
		return 0;
	}
	lexer->pos = index;
	return value;
}

static void lex_string(Lexer* lexer, Token* token, int prefix)
{
	StrBuf buffer;
	int width = lex_prefix_width(prefix);
	sb_init(&buffer);
	lexer->pos += 1;
	for (;;)
	{
		int c = peek_at(lexer, 0);
		if (c < 0 || c == '\n')
		{
			token->literal_error = LITERAL_UNTERMINATED_STRING;
			break;
		}
		if (c == '"')
		{
			lexer->pos += 1;
			break;
		}
		if (c == '\\')
		{
			int is_code_point = 0;
			unsigned long long decoded = read_escape(lexer, &is_code_point);
			/* \u names a character; every other escape gives the unit value
			   exactly as written. */
			if (is_code_point)
			{
				append_code_point(&buffer, decoded, width);
			}
			else
			{
				append_unit(&buffer, decoded, width);
			}
			continue;
		}
		if (width == 1)
		{
			sb_addch(&buffer, (char)c);
			lexer->pos += 1;
			continue;
		}
		append_code_point(&buffer, read_source_code_point(lexer), width);
	}
	token->kind = T_STR_LIT;
	token->prefix = (unsigned char)prefix;
	token->string_length = (int)buffer.count;
	token->string_data = arena_strndup(lexer->arena, buffer.data != NULL ? buffer.data : "", buffer.count);
	sb_free(&buffer);
	if (!lexer->preprocessing) lex_validate_literal(token, lexer->diagnostics);
}

static void lex_char(Lexer* lexer, Token* token, int prefix)
{
	int start = lexer->pos;
	long long value = 0;
	unsigned long long bytes = 0;
	int count = 0;
	int width = lex_prefix_width(prefix);
	lexer->pos += 1;
	for (;;)
	{
		int c = peek_at(lexer, 0);
		unsigned long long code_point;
		int is_code_point = 0;
		if (c < 0 || c == '\n')
		{
			token->literal_error = LITERAL_UNTERMINATED_CHAR;
			break;
		}
		if (c == '\'')
		{
			lexer->pos += 1;
			break;
		}
		if (c == '\\')
		{
			code_point = read_escape(lexer, &is_code_point);
		}
		else if (prefix == LIT_PREFIX_NONE)
		{
			code_point = (unsigned long long)c;
			lexer->pos += 1;
		}
		else
		{
			code_point = read_source_code_point(lexer);
			is_code_point = 1;
		}
		if (prefix == LIT_PREFIX_NONE)
		{
			/* Each byte shifts the bytes before it up, so several bytes make
			   one value, as C23 6.4.4.4p10 leaves to the implementation. */
			bytes = (bytes << 8) | (code_point & 0xff);
		}
		else
		{
			/* A character, or a \u escape, names a character and so must encode
			   as a single code unit. A numeric escape instead gives the unit's
			   value directly, and only has to be representable in it
			   (C23 6.4.4.4p9). */
			unsigned long long limit;
			if (is_code_point)
			{
				limit = width == 1 ? 0x7full : width == 2 ? 0xffffull : 0x10ffffull;
			}
			else
			{
				limit = width == 1 ? 0xffull : width == 2 ? 0xffffull : 0xffffffffull;
			}
			if (code_point > limit)
			{
				char message[64];
				snprintf(message, sizeof(message), "this character does not fit one %d-byte code unit", width);
				lex_fault(lexer, "ddc.lex.multi-unit-char", lex_offset(lexer, start), message);
				code_point = 0;
			}
			value = (long long)code_point;
		}
		count += 1;
	}
	/* An unterminated literal is reported as that alone, not also as empty or
	   as holding several characters. */
	if (count == 0 && token->literal_error == 0) token->literal_error = LITERAL_EMPTY_CHAR;
	if (count > 1 && prefix != LIT_PREFIX_NONE && token->literal_error == 0)
	{
		lex_fault(lexer, "ddc.lex.multi-unit-char", lex_offset(lexer, start),
		          "a prefixed character constant holds exactly one character");
	}
	token->kind = T_CHAR_LIT;
	token->prefix = (unsigned char)prefix;
	if (prefix == LIT_PREFIX_NONE)
	{
		/* A lone byte is signed, as char is. Several keep their bits, and the
		   parser or the preprocessor reduces them to the width of its integer. */
		token->value = count == 1 ? (unsigned long long)(long long)(signed char)(bytes & 0xff) : bytes;
		token->char_units = (unsigned char)(count > 255 ? 255 : count);
	}
	else
	{
		token->value = (unsigned long long)value;
	}
	token->width = LIT_INT;
	if (!lexer->preprocessing) lex_validate_literal(token, lexer->diagnostics);
}

/* Recognises the longest matching punctuator at the cursor. */
static TokenKind lex_punctuator(Lexer* lexer)
{
	int c0 = peek_at(lexer, 0);
	int c1 = peek_at(lexer, 1);
	int c2 = peek_at(lexer, 2);
	switch (c0)
	{
	case '(': lexer->pos += 1; return T_LPAREN;
	case ')': lexer->pos += 1; return T_RPAREN;
	case '{': lexer->pos += 1; return T_LBRACE;
	case '}': lexer->pos += 1; return T_RBRACE;
	case '[': lexer->pos += 1; return T_LBRACKET;
	case ']': lexer->pos += 1; return T_RBRACKET;
	case ';': lexer->pos += 1; return T_SEMI;
	case ',': lexer->pos += 1; return T_COMMA;
	case '?': lexer->pos += 1; return T_QUESTION;
	case ':': lexer->pos += 1; return T_COLON;
	case '~': lexer->pos += 1; return T_TILDE;
	case '.':
		if (c1 == '.' && c2 == '.')
		{
			lexer->pos += 3;
			return T_ELLIPSIS;
		}
		lexer->pos += 1;
		return T_DOT;
	case '+':
		if (c1 == '+')
		{
			lexer->pos += 2;
			return T_INC;
		}
		if (c1 == '=')
		{
			lexer->pos += 2;
			return T_PLUS_ASSIGN;
		}
		lexer->pos += 1;
		return T_PLUS;
	case '-':
		if (c1 == '-')
		{
			lexer->pos += 2;
			return T_DEC;
		}
		if (c1 == '=')
		{
			lexer->pos += 2;
			return T_MINUS_ASSIGN;
		}
		if (c1 == '>')
		{
			lexer->pos += 2;
			return T_ARROW;
		}
		lexer->pos += 1;
		return T_MINUS;
	case '*':
		if (c1 == '=')
		{
			lexer->pos += 2;
			return T_STAR_ASSIGN;
		}
		lexer->pos += 1;
		return T_STAR;
	case '/':
		if (c1 == '=')
		{
			lexer->pos += 2;
			return T_SLASH_ASSIGN;
		}
		lexer->pos += 1;
		return T_SLASH;
	case '%':
		if (c1 == '=')
		{
			lexer->pos += 2;
			return T_PERCENT_ASSIGN;
		}
		lexer->pos += 1;
		return T_PERCENT;
	case '^':
		if (c1 == '=')
		{
			lexer->pos += 2;
			return T_CARET_ASSIGN;
		}
		lexer->pos += 1;
		return T_CARET;
	case '!':
		if (c1 == '=')
		{
			lexer->pos += 2;
			return T_NE;
		}
		lexer->pos += 1;
		return T_BANG;
	case '=':
		if (c1 == '=')
		{
			lexer->pos += 2;
			return T_EQ;
		}
		lexer->pos += 1;
		return T_ASSIGN;
	case '&':
		if (c1 == '&')
		{
			lexer->pos += 2;
			return T_ANDAND;
		}
		if (c1 == '=')
		{
			lexer->pos += 2;
			return T_AMP_ASSIGN;
		}
		lexer->pos += 1;
		return T_AMP;
	case '|':
		if (c1 == '|')
		{
			lexer->pos += 2;
			return T_OROR;
		}
		if (c1 == '=')
		{
			lexer->pos += 2;
			return T_PIPE_ASSIGN;
		}
		lexer->pos += 1;
		return T_PIPE;
	case '<':
		if (c1 == '<' && c2 == '=')
		{
			lexer->pos += 3;
			return T_SHL_ASSIGN;
		}
		if (c1 == '<')
		{
			lexer->pos += 2;
			return T_SHL;
		}
		if (c1 == '=')
		{
			lexer->pos += 2;
			return T_LE;
		}
		lexer->pos += 1;
		return T_LT;
	case '>':
		if (c1 == '>' && c2 == '=')
		{
			lexer->pos += 3;
			return T_SHR_ASSIGN;
		}
		if (c1 == '>')
		{
			lexer->pos += 2;
			return T_SHR;
		}
		if (c1 == '=')
		{
			lexer->pos += 2;
			return T_GE;
		}
		lexer->pos += 1;
		return T_GT;
	case '#':
		if (c1 == '#')
		{
			lexer->pos += 2;
			return T_HASH_HASH;
		}
		lexer->pos += 1;
		return T_HASH;
	default: return T_EOF;
	}
}

/* Phase 2 already removed splices. Keep the spelling rather than decoded
   units so # can reproduce its quotes, escapes and encoding prefix. */
static const char* literal_spelling(Lexer* lexer, int start, Arena* arena)
{
	int end = lexer->pos < lexer->length ? lexer->pos : lexer->length;
	return arena_strndup(arena, lexer->text + start, (size_t)(end - start));
}

static int lex_file_mode(SourceFile* file, Diagnostics* diagnostics, Arena* arena, const LangOptions* options,
                         TokenStream* out, int preprocessing)
{
	Lexer lexer;
	Token token;
	lexer.file = file;
	lexer.diagnostics = diagnostics;
	lexer.arena = arena;
	lexer.text = file->text;
	lexer.physical_offsets = NULL;
	lexer.length = (int)file->length;
	lexer.pos = 0;
	lexer.line_start = 1;
	lexer.preprocessing = preprocessing;
	lexer.tokens = NULL;
	lexer.count = 0;
	lexer.capacity = 0;
	lexer.options = *options;
	lexer.faults = NULL;
	splice_source(&lexer);

	for (;;)
	{
		int start;
		int c;
		int before_trivia = lexer.pos;
		skip_trivia(&lexer);
		c = peek_at(&lexer, 0);
		if (c < 0) break;

		start = lexer.pos;
		memset(&token, 0, sizeof(token));
		token.offset = lex_offset(&lexer, start);
		token.at_line_start = (unsigned char)lexer.line_start;
		token.has_space = (unsigned char)(lexer.pos != before_trivia || token.at_line_start);
		lexer.line_start = 0;
		lexer.faults = NULL;

		{
			/* u8, u, U and L are ordinary identifier characters until a quote
			   follows them, which is what makes them a literal's prefix. */
			int prefix = LIT_PREFIX_NONE;
			int prefix_length = 0;
			if (c == 'u' && peek_at(&lexer, 1) == '8')
			{
				prefix = LIT_PREFIX_U8;
				prefix_length = 2;
			}
			else if (c == 'u')
			{
				prefix = LIT_PREFIX_U16;
				prefix_length = 1;
			}
			else if (c == 'U')
			{
				prefix = LIT_PREFIX_U32;
				prefix_length = 1;
			}
			else if (c == 'L')
			{
				prefix = LIT_PREFIX_WIDE;
				prefix_length = 1;
			}
			if (prefix != LIT_PREFIX_NONE)
			{
				int quote = peek_at(&lexer, prefix_length);
				if (quote == '"' || quote == '\'')
				{
					if (quote == '\'' && prefix == LIT_PREFIX_U8 && lexer.options.standard < LANG_C23)
					{
						lex_fault(&lexer, "ddc.lex.u8-char-requires-c23", lex_offset(&lexer, start),
						          "u8 character constants need --std=c23");
					}
					lexer.pos += prefix_length;
					if (quote == '"')
					{
						lex_string(&lexer, &token, prefix);
					}
					else
					{
						lex_char(&lexer, &token, prefix);
					}
					token.text = literal_spelling(&lexer, start, arena);
					token.fault = lexer.faults;
					token.length = lex_offset(&lexer, lexer.pos - 1) + 1 - token.offset;
					push_token(&lexer, token);
					continue;
				}
			}
		}

		if (is_ident_start(c))
		{
			while (is_ident_char(peek_at(&lexer, 0))) lexer.pos += 1;
			token.kind = lex_keyword_lookup(lexer.text + start, lexer.pos - start, &lexer.options);
			token.text = arena_strndup(arena, lexer.text + start, (size_t)(lexer.pos - start));
		}
		else if (is_digit(c) || (c == '.' && is_digit(peek_at(&lexer, 1))))
		{
			lex_number(&lexer, &token);
		}
		else if (c == '"')
		{
			lex_string(&lexer, &token, LIT_PREFIX_NONE);
			token.text = literal_spelling(&lexer, start, arena);
		}
		else if (c == '\'')
		{
			lex_char(&lexer, &token, LIT_PREFIX_NONE);
			token.text = literal_spelling(&lexer, start, arena);
		}
		else
		{
			token.kind = lex_punctuator(&lexer);
			if (token.kind == T_EOF)
			{
				char message[32];
				snprintf(message, sizeof(message), "unexpected character '%c'", c);
				lex_fault(&lexer, "ddc.lex.unexpected-character", lex_offset(&lexer, start), message);
				lexer.pos += 1;
				if (!preprocessing) continue;
				token.kind = T_OTHER;
				token.text = arena_strndup(arena, lexer.text + start, 1);
			}
		}

		token.fault = lexer.faults;
		token.length = lex_offset(&lexer, lexer.pos - 1) + 1 - token.offset;
		push_token(&lexer, token);
	}

	memset(&token, 0, sizeof(token));
	token.kind = T_EOF;
	token.offset = file->base + (int)file->length;
	push_token(&lexer, token);

	out->tokens = lexer.tokens;
	out->count = lexer.count;
	out->arena = arena;
	out->libraries = NULL;
	return diagnostics->error_count == 0;
}

int lex_file(SourceFile* file, Diagnostics* diagnostics, Arena* arena, const LangOptions* options, TokenStream* out)
{
	return lex_file_mode(file, diagnostics, arena, options, out, 0);
}

int lex_preprocessing_file(SourceFile* file, Diagnostics* diagnostics, Arena* arena, const LangOptions* options,
                           TokenStream* out)
{
	return lex_file_mode(file, diagnostics, arena, options, out, 1);
}
