/* C tokeniser. Produces a flat token array for the whole translation unit so the
   parser can look ahead and backtrack cheaply. */
#ifndef DDC_LEX_H
#define DDC_LEX_H

#include "diag.h"
#include "util.h"

typedef enum {
    T_EOF = 0,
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

    T_TOKEN_KIND_COUNT
} TokenKind;

/* Integer literal width as written, before the usual conversions. */
typedef enum { LIT_INT = 0, LIT_LONG = 1, LIT_LLONG = 2 } LiteralWidth;

typedef struct {
    TokenKind kind;
    int offset;
    int length;
    const char *text;         /* NUL terminated spelling, arena owned */
    unsigned long long value; /* integer / character literal value */
    double real;              /* floating literal value */
    const char *string_data;  /* decoded string bytes, arena owned */
    int string_length;        /* decoded length, excluding the trailing NUL */
    unsigned char is_unsigned;
    unsigned char width;      /* LiteralWidth */
    unsigned char is_float32; /* 'f' suffix on a floating literal */
} Token;

typedef struct {
    Token *tokens;
    int count;
    Arena *arena;
} TokenStream;

/* Tokenises the whole file. Returns 0 when a lexical error was reported. */
int lex_file(SourceFile *file, Diagnostics *diagnostics, Arena *arena, TokenStream *out);

const char *token_kind_name(TokenKind kind);
/* Maps an identifier spelling to its keyword token, or T_IDENT. */
TokenKind lex_keyword_lookup(const char *text, int length);

#endif
