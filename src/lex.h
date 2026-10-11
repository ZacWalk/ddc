/* C tokeniser. Produces a flat token array for the whole translation unit so the
   parser can look ahead and backtrack cheaply. */
#ifndef DDC_LEX_H
#define DDC_LEX_H

#include "diag.h"
#include "util.h"

typedef enum
{
	T_EOF = 0,
	T_OTHER, /* a character that starts no other preprocessing token */
	T_IDENT,
	T_INT_LIT,
	T_FLOAT_LIT,
	T_STR_LIT,
	T_CHAR_LIT,

	T_LPAREN,
	T_RPAREN,
	T_LBRACE,
	T_RBRACE,
	T_LBRACKET,
	T_RBRACKET,
	T_SEMI,
	T_COMMA,
	T_DOT,
	T_ARROW,
	T_ELLIPSIS,

	T_PLUS,
	T_MINUS,
	T_STAR,
	T_SLASH,
	T_PERCENT,
	T_AMP,
	T_PIPE,
	T_CARET,
	T_TILDE,
	T_BANG,
	T_SHL,
	T_SHR,

	T_LT,
	T_GT,
	T_LE,
	T_GE,
	T_EQ,
	T_NE,
	T_ANDAND,
	T_OROR,

	T_QUESTION,
	T_COLON,
	T_HASH,      /* # — only meaningful to the preprocessor */
	T_HASH_HASH, /* ## */

	T_ASSIGN,
	T_PLUS_ASSIGN,
	T_MINUS_ASSIGN,
	T_STAR_ASSIGN,
	T_SLASH_ASSIGN,
	T_PERCENT_ASSIGN,
	T_AMP_ASSIGN,
	T_PIPE_ASSIGN,
	T_CARET_ASSIGN,
	T_SHL_ASSIGN,
	T_SHR_ASSIGN,
	T_INC,
	T_DEC,

	T_KW_AUTO,
	T_KW_BREAK,
	T_KW_CASE,
	T_KW_CHAR,
	T_KW_CONST,
	T_KW_CONTINUE,
	T_KW_DEFAULT,
	T_KW_DO,
	T_KW_DOUBLE,
	T_KW_ELSE,
	T_KW_ENUM,
	T_KW_EXTERN,
	T_KW_FLOAT,
	T_KW_FOR,
	T_KW_GOTO,
	T_KW_IF,
	T_KW_INLINE,
	T_KW_INT,
	T_KW_LONG,
	T_KW_REGISTER,
	T_KW_RESTRICT,
	T_KW_RETURN,
	T_KW_SHORT,
	T_KW_SIGNED,
	T_KW_SIZEOF,
	T_KW_STATIC,
	T_KW_STRUCT,
	T_KW_SWITCH,
	T_KW_TYPEDEF,
	T_KW_UNION,
	T_KW_UNSIGNED,
	T_KW_VOID,
	T_KW_VOLATILE,
	T_KW_WHILE,
	T_KW_BOOL,

	/* C23 keywords. In earlier standards these spellings stay identifiers. */
	T_KW_TRUE,
	T_KW_FALSE,
	T_KW_STATIC_ASSERT,
	T_KW_ALIGNOF,
	T_KW_ALIGNAS,
	T_KW_THREAD_LOCAL,
	T_KW_TYPEOF,
	T_KW_TYPEOF_UNQUAL,
	T_KW_NULLPTR,
	T_KW_GENERIC,
	T_KW_CONSTEXPR,

	/* Extension: N3199 defer, enabled with -fdefer. */
	T_KW_DEFER,

	T_TOKEN_KIND_COUNT
} TokenKind;

/* Which revision of C to accept. Newer keywords are only keywords in the
   standard that introduced them, so C11 sources may still use them as names. */
typedef enum
{
	LANG_C11 = 0,
	LANG_C17 = 1,
	LANG_C23 = 2
} LangStandard;

/* The accepted dialect: a standard plus any enabled extensions. */
typedef struct
{
	LangStandard standard;
	int enable_defer;
} LangOptions;

/* Bounds recursive parsing and later walks of nested syntax or expressions.
   Also limits preprocessor conditionals and macro argument expansion.
   256, as clang's default -fbracket-depth. */
#define DDC_MAX_NESTING 256

/* Integer literal width as written, before the usual conversions. */
typedef enum
{
	LIT_INT = 0,
	LIT_LONG = 1,
	LIT_LLONG = 2
} LiteralWidth;

/* The encoding prefix on a character constant or string literal. NONE and U8
   are byte oriented; the rest are sequences of wider code units. */
typedef enum
{
	LIT_PREFIX_NONE = 0,
	LIT_PREFIX_U8,  /* u8: UTF-8 code units */
	LIT_PREFIX_U16, /* u:  UTF-16 code units */
	LIT_PREFIX_U32, /* U:  UTF-32 code units */
	LIT_PREFIX_WIDE /* L:  wchar_t, UTF-16 on Windows */
} LiteralPrefix;

/* Bytes per code unit of a prefixed literal. */
int lex_prefix_width(int prefix);
/* Re-encodes byte-oriented literal text into `width`-byte code units, which is
   what an unprefixed piece of a concatenation becomes. Returns 0 when the bytes
   are not valid UTF-8 and so cannot be read as characters. */
int lex_widen_literal(const char* bytes, int length, int width, StrBuf* out);

typedef struct PPHideSet PPHideSet;

/* An error met while lexing a preprocessing token, reported only if the token
   survives preprocessing. */
typedef struct LexFault LexFault;
struct LexFault
{
	const char* code;
	int offset;
	const char* message;
	LexFault* next;
};

typedef struct
{
	TokenKind kind;
	int offset;
	int length;
	const char* text;         /* NUL terminated spelling, arena owned */
	unsigned long long value; /* integer / character literal value */
	double real;              /* floating literal value */
	const char* string_data;  /* decoded string bytes, arena owned */
	int string_length;        /* decoded length, excluding the trailing NUL */
	unsigned char is_unsigned;
	unsigned char width;      /* LiteralWidth */
	unsigned char prefix;     /* LiteralPrefix, for T_CHAR_LIT and T_STR_LIT */
	unsigned char is_float32; /* 'f' suffix on a floating literal */
	/* Plain characters in an ordinary character constant, saturating at 255. Two
	   or more make one integer, whose width the consumer decides. */
	unsigned char char_units;
	unsigned char at_line_start; /* first token on its logical line */
	unsigned char has_space;     /* whitespace preceded this token */
	unsigned char pack;          /* #pragma pack in effect here, or 0 */
	/* A preprocessing number is not required to be a C literal until it
	   survives preprocessing. #line, # and inactive branches use its spelling. */
	unsigned char number_error;
	/* Likewise an unterminated or empty character constant or string literal:
	   an apostrophe in a skipped group, such as "don't" under #if 0, is only
	   reported if the token reaches the parser. */
	unsigned char literal_error;
	/* What is wrong inside the literal, or that the character starts no token
	   (T_OTHER), kept for the same reason. */
	const LexFault* fault;
	/* Set when the token came from a macro's replacement list: the backtrace
	   from the innermost macro outwards. Its offset is then the invocation
	   rather than text the user wrote, so source edits must not be suggested
	   for it. NULL for ordinary source tokens and for macro arguments, which
	   are the user's own text. */
	const DiagExpansion* expansion;
	/* Set for a token that sits inside a macro invocation — an argument, or the
	   result of ## — whose surrounding text is the call rather than anything a
	   fix may edit. */
	unsigned char in_macro_use;
	/* Built by the preprocessor rather than read from a file, so its offset and
	   length describe no source text. */
	unsigned char synthetic;
	/* Macros that must not be expanded again at this token. This is what stops
	   both `#define X X` and mutually recursive pairs. */
	const PPHideSet* hide;
} Token;

/* Libraries named by #pragma comment(lib, "name"), in order. */
typedef struct LinkLibrary LinkLibrary;
struct LinkLibrary
{
	const char* name;
	LinkLibrary* next;
};

typedef struct
{
	Token* tokens;
	int count;
	Arena* arena;
	LinkLibrary* libraries;
} TokenStream;

/* Tokenises the whole file. Returns 0 when a lexical error was reported. */
int lex_file(SourceFile* file, Diagnostics* diagnostics, Arena* arena, const LangOptions* options, TokenStream* out);
int lex_preprocessing_file(SourceFile* file, Diagnostics* diagnostics, Arena* arena, const LangOptions* options,
                           TokenStream* out);
/* Reports a deferred malformed-number error, if any. Returns 0 on error. */
int lex_validate_number(const Token* token, Diagnostics* diagnostics);
/* Reports a deferred malformed character or string literal, if any. Returns 0
   on error. */
int lex_validate_literal(const Token* token, Diagnostics* diagnostics);

const char* token_kind_name(TokenKind kind);
/* The text a token kind is written as, or NULL for kinds such as an identifier
   whose name is a description rather than a spelling. Only a kind with a
   spelling can be suggested as an insertion. */
const char* token_kind_spelling(TokenKind kind);
/* Maps an identifier spelling to its keyword token, or T_IDENT. */
TokenKind lex_keyword_lookup(const char* text, int length, const LangOptions* options);
/* Maps a --std= argument to a standard. Returns 0 when unrecognised. */
int lex_standard_from_name(const char* name, LangStandard* out);
void lang_options_defaults(LangOptions* options);

#endif
