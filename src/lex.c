#include "lex.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *name;
    TokenKind kind;
} KeywordEntry;

static const KeywordEntry keyword_table[] = {
    {"auto", T_KW_AUTO},         {"break", T_KW_BREAK},       {"case", T_KW_CASE},
    {"char", T_KW_CHAR},         {"const", T_KW_CONST},       {"continue", T_KW_CONTINUE},
    {"default", T_KW_DEFAULT},   {"do", T_KW_DO},             {"double", T_KW_DOUBLE},
    {"else", T_KW_ELSE},         {"enum", T_KW_ENUM},         {"extern", T_KW_EXTERN},
    {"float", T_KW_FLOAT},       {"for", T_KW_FOR},           {"goto", T_KW_GOTO},
    {"if", T_KW_IF},             {"inline", T_KW_INLINE},     {"int", T_KW_INT},
    {"long", T_KW_LONG},         {"register", T_KW_REGISTER}, {"restrict", T_KW_RESTRICT},
    {"return", T_KW_RETURN},     {"short", T_KW_SHORT},       {"signed", T_KW_SIGNED},
    {"sizeof", T_KW_SIZEOF},     {"static", T_KW_STATIC},     {"struct", T_KW_STRUCT},
    {"switch", T_KW_SWITCH},     {"typedef", T_KW_TYPEDEF},   {"union", T_KW_UNION},
    {"unsigned", T_KW_UNSIGNED}, {"void", T_KW_VOID},         {"volatile", T_KW_VOLATILE},
    {"while", T_KW_WHILE},       {"_Bool", T_KW_BOOL},        {"__inline", T_KW_INLINE},
    {"__restrict", T_KW_RESTRICT}, {NULL, T_EOF}};

static const char *token_names[T_TOKEN_KIND_COUNT];
static int token_names_ready = 0;

static void init_token_names(void) {
    int index;
    if (token_names_ready) return;
    for (index = 0; index < T_TOKEN_KIND_COUNT; index += 1) token_names[index] = "?";
    token_names[T_EOF] = "end of file";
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
        for (entry = 0; keyword_table[entry].name != NULL; entry += 1) {
            token_names[keyword_table[entry].kind] = keyword_table[entry].name;
        }
    }
    token_names_ready = 1;
}

const char *token_kind_name(TokenKind kind) {
    init_token_names();
    if (kind < 0 || kind >= T_TOKEN_KIND_COUNT) return "?";
    return token_names[kind];
}

TokenKind lex_keyword_lookup(const char *text, int length) {
    int index;
    for (index = 0; keyword_table[index].name != NULL; index += 1) {
        const char *candidate = keyword_table[index].name;
        if ((int)strlen(candidate) == length && memcmp(candidate, text, (size_t)length) == 0) {
            return keyword_table[index].kind;
        }
    }
    return T_IDENT;
}

static int is_ident_start(int c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '$';
}

static int is_ident_char(int c) { return is_ident_start(c) || (c >= '0' && c <= '9'); }

static int is_digit(int c) { return c >= '0' && c <= '9'; }

static int hex_value(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

typedef struct {
    SourceFile *file;
    Diagnostics *diagnostics;
    Arena *arena;
    const char *text;
    int length;
    int pos;
    Token *tokens;
    int count;
    int capacity;
} Lexer;

static void push_token(Lexer *lexer, Token token) {
    if (lexer->count + 1 > lexer->capacity) {
        lexer->capacity = lexer->capacity != 0 ? lexer->capacity * 2 : 256;
        lexer->tokens = (Token *)xrealloc(lexer->tokens, (size_t)lexer->capacity * sizeof(Token));
    }
    lexer->tokens[lexer->count] = token;
    lexer->count += 1;
}

static int peek_at(Lexer *lexer, int ahead) {
    int index = lexer->pos + ahead;
    if (index >= lexer->length) return -1;
    return (unsigned char)lexer->text[index];
}

static void skip_trivia(Lexer *lexer) {
    for (;;) {
        int c = peek_at(lexer, 0);
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v') {
            lexer->pos += 1;
        } else if (c == '/' && peek_at(lexer, 1) == '/') {
            while (lexer->pos < lexer->length && lexer->text[lexer->pos] != '\n') lexer->pos += 1;
        } else if (c == '/' && peek_at(lexer, 1) == '*') {
            int start = lexer->pos;
            lexer->pos += 2;
            for (;;) {
                if (lexer->pos + 1 >= lexer->length) {
                    diag_error(lexer->diagnostics, start, "unterminated block comment");
                    lexer->pos = lexer->length;
                    break;
                }
                if (lexer->text[lexer->pos] == '*' && lexer->text[lexer->pos + 1] == '/') {
                    lexer->pos += 2;
                    break;
                }
                lexer->pos += 1;
            }
        } else if (c == '\\' && peek_at(lexer, 1) == '\n') {
            lexer->pos += 2;
        } else {
            return;
        }
    }
}

/* Decodes one escape sequence starting at the backslash and returns its value. */
static unsigned long long read_escape(Lexer *lexer) {
    int c;
    lexer->pos += 1; /* consume backslash */
    c = peek_at(lexer, 0);
    lexer->pos += 1;
    switch (c) {
    case 'n': return '\n';
    case 't': return '\t';
    case 'r': return '\r';
    case '0': case '1': case '2': case '3':
    case '4': case '5': case '6': case '7': {
        unsigned long long value = (unsigned long long)(c - '0');
        int digits = 1;
        while (digits < 3) {
            int next = peek_at(lexer, 0);
            if (next < '0' || next > '7') break;
            value = value * 8 + (unsigned long long)(next - '0');
            lexer->pos += 1;
            digits += 1;
        }
        return value;
    }
    case 'x': {
        unsigned long long value = 0;
        int digits = 0;
        for (;;) {
            int digit = hex_value(peek_at(lexer, 0));
            if (digit < 0) break;
            value = value * 16 + (unsigned long long)digit;
            lexer->pos += 1;
            digits += 1;
        }
        if (digits == 0) diag_error(lexer->diagnostics, lexer->pos, "\\x needs hex digits");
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
    case '\n': return 0x100000000ull; /* line continuation marker: contributes nothing */
    default:
        diag_error(lexer->diagnostics, lexer->pos - 1, "unknown escape sequence '\\%c'", c);
        return (unsigned long long)(c < 0 ? 0 : c);
    }
}

static void lex_number(Lexer *lexer, Token *token) {
    int start = lexer->pos;
    int is_float = 0;
    int base = 10;
    unsigned long long value = 0;

    if (peek_at(lexer, 0) == '0' && (peek_at(lexer, 1) == 'x' || peek_at(lexer, 1) == 'X')) {
        base = 16;
        lexer->pos += 2;
        while (hex_value(peek_at(lexer, 0)) >= 0) {
            value = value * 16 + (unsigned long long)hex_value(peek_at(lexer, 0));
            lexer->pos += 1;
        }
    } else if (peek_at(lexer, 0) == '0' && (peek_at(lexer, 1) == 'b' || peek_at(lexer, 1) == 'B')) {
        base = 2;
        lexer->pos += 2;
        while (peek_at(lexer, 0) == '0' || peek_at(lexer, 0) == '1') {
            value = value * 2 + (unsigned long long)(peek_at(lexer, 0) - '0');
            lexer->pos += 1;
        }
    } else {
        while (is_digit(peek_at(lexer, 0))) lexer->pos += 1;
        if (peek_at(lexer, 0) == '.' && is_digit(peek_at(lexer, 1))) is_float = 1;
        if (peek_at(lexer, 0) == '.' && !is_ident_start(peek_at(lexer, 1))) is_float = 1;
        if (is_float) {
            lexer->pos += 1;
            while (is_digit(peek_at(lexer, 0))) lexer->pos += 1;
        }
        if (peek_at(lexer, 0) == 'e' || peek_at(lexer, 0) == 'E') {
            int save = lexer->pos;
            int cursor = 1;
            if (peek_at(lexer, cursor) == '+' || peek_at(lexer, cursor) == '-') cursor += 1;
            if (is_digit(peek_at(lexer, cursor))) {
                is_float = 1;
                lexer->pos += cursor;
                while (is_digit(peek_at(lexer, 0))) lexer->pos += 1;
            } else {
                lexer->pos = save;
            }
        }
        if (!is_float) {
            int cursor = start;
            if (lexer->text[start] == '0' && lexer->pos - start > 1) {
                base = 8;
                cursor = start + 1;
            }
            for (; cursor < lexer->pos; cursor += 1) {
                int digit = hex_value((unsigned char)lexer->text[cursor]);
                if (digit < 0 || digit >= base) {
                    diag_error(lexer->diagnostics, cursor, "invalid digit in integer literal");
                    break;
                }
                value = value * (unsigned long long)base + (unsigned long long)digit;
            }
        }
    }

    if (is_float) {
        char *end = NULL;
        char *scratch = arena_strndup(lexer->arena, lexer->text + start, (size_t)(lexer->pos - start));
        token->kind = T_FLOAT_LIT;
        token->real = strtod(scratch, &end);
        if (peek_at(lexer, 0) == 'f' || peek_at(lexer, 0) == 'F') {
            token->is_float32 = 1;
            lexer->pos += 1;
        } else if (peek_at(lexer, 0) == 'l' || peek_at(lexer, 0) == 'L') {
            lexer->pos += 1;
        }
    } else {
        int saw_unsigned = 0;
        int long_count = 0;
        for (;;) {
            int c = peek_at(lexer, 0);
            if (c == 'u' || c == 'U') {
                saw_unsigned = 1;
                lexer->pos += 1;
            } else if (c == 'l' || c == 'L') {
                long_count += 1;
                lexer->pos += 1;
            } else {
                break;
            }
        }
        token->kind = T_INT_LIT;
        token->value = value;
        token->is_unsigned = (unsigned char)saw_unsigned;
        token->width = (unsigned char)(long_count >= 2 ? LIT_LLONG : (long_count == 1 ? LIT_LONG : LIT_INT));
        /* A decimal literal that does not fit in a signed 64-bit value is unsigned. */
        if (value > 0x7fffffffffffffffull) token->is_unsigned = 1;
    }
}

static void lex_string(Lexer *lexer, Token *token) {
    StrBuf buffer;
    int start = lexer->pos;
    sb_init(&buffer);
    lexer->pos += 1;
    for (;;) {
        int c = peek_at(lexer, 0);
        if (c < 0 || c == '\n') {
            diag_error(lexer->diagnostics, start, "unterminated string literal");
            break;
        }
        if (c == '"') {
            lexer->pos += 1;
            break;
        }
        if (c == '\\') {
            unsigned long long decoded = read_escape(lexer);
            if (decoded != 0x100000000ull) sb_addch(&buffer, (char)(decoded & 0xff));
        } else {
            sb_addch(&buffer, (char)c);
            lexer->pos += 1;
        }
    }
    token->kind = T_STR_LIT;
    token->string_length = (int)buffer.count;
    token->string_data = arena_strndup(lexer->arena, buffer.data != NULL ? buffer.data : "", buffer.count);
    sb_free(&buffer);
}

static void lex_char(Lexer *lexer, Token *token) {
    int start = lexer->pos;
    long long value = 0;
    int count = 0;
    lexer->pos += 1;
    for (;;) {
        int c = peek_at(lexer, 0);
        if (c < 0 || c == '\n') {
            diag_error(lexer->diagnostics, start, "unterminated character literal");
            break;
        }
        if (c == '\'') {
            lexer->pos += 1;
            break;
        }
        if (c == '\\') {
            unsigned long long decoded = read_escape(lexer);
            if (decoded != 0x100000000ull) {
                value = (long long)(signed char)(decoded & 0xff);
                count += 1;
            }
        } else {
            value = (long long)(signed char)c;
            lexer->pos += 1;
            count += 1;
        }
    }
    if (count == 0) diag_error(lexer->diagnostics, start, "empty character literal");
    token->kind = T_CHAR_LIT;
    token->value = (unsigned long long)value;
    token->width = LIT_INT;
}

/* Recognises the longest matching punctuator at the cursor. */
static TokenKind lex_punctuator(Lexer *lexer) {
    int c0 = peek_at(lexer, 0);
    int c1 = peek_at(lexer, 1);
    int c2 = peek_at(lexer, 2);
    switch (c0) {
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
        if (c1 == '.' && c2 == '.') {
            lexer->pos += 3;
            return T_ELLIPSIS;
        }
        lexer->pos += 1;
        return T_DOT;
    case '+':
        if (c1 == '+') { lexer->pos += 2; return T_INC; }
        if (c1 == '=') { lexer->pos += 2; return T_PLUS_ASSIGN; }
        lexer->pos += 1;
        return T_PLUS;
    case '-':
        if (c1 == '-') { lexer->pos += 2; return T_DEC; }
        if (c1 == '=') { lexer->pos += 2; return T_MINUS_ASSIGN; }
        if (c1 == '>') { lexer->pos += 2; return T_ARROW; }
        lexer->pos += 1;
        return T_MINUS;
    case '*':
        if (c1 == '=') { lexer->pos += 2; return T_STAR_ASSIGN; }
        lexer->pos += 1;
        return T_STAR;
    case '/':
        if (c1 == '=') { lexer->pos += 2; return T_SLASH_ASSIGN; }
        lexer->pos += 1;
        return T_SLASH;
    case '%':
        if (c1 == '=') { lexer->pos += 2; return T_PERCENT_ASSIGN; }
        lexer->pos += 1;
        return T_PERCENT;
    case '^':
        if (c1 == '=') { lexer->pos += 2; return T_CARET_ASSIGN; }
        lexer->pos += 1;
        return T_CARET;
    case '!':
        if (c1 == '=') { lexer->pos += 2; return T_NE; }
        lexer->pos += 1;
        return T_BANG;
    case '=':
        if (c1 == '=') { lexer->pos += 2; return T_EQ; }
        lexer->pos += 1;
        return T_ASSIGN;
    case '&':
        if (c1 == '&') { lexer->pos += 2; return T_ANDAND; }
        if (c1 == '=') { lexer->pos += 2; return T_AMP_ASSIGN; }
        lexer->pos += 1;
        return T_AMP;
    case '|':
        if (c1 == '|') { lexer->pos += 2; return T_OROR; }
        if (c1 == '=') { lexer->pos += 2; return T_PIPE_ASSIGN; }
        lexer->pos += 1;
        return T_PIPE;
    case '<':
        if (c1 == '<' && c2 == '=') { lexer->pos += 3; return T_SHL_ASSIGN; }
        if (c1 == '<') { lexer->pos += 2; return T_SHL; }
        if (c1 == '=') { lexer->pos += 2; return T_LE; }
        lexer->pos += 1;
        return T_LT;
    case '>':
        if (c1 == '>' && c2 == '=') { lexer->pos += 3; return T_SHR_ASSIGN; }
        if (c1 == '>') { lexer->pos += 2; return T_SHR; }
        if (c1 == '=') { lexer->pos += 2; return T_GE; }
        lexer->pos += 1;
        return T_GT;
    default: return T_EOF;
    }
}

/* Preprocessor directives are not handled yet; the line is skipped so simple
   translation units still compile. */
static int at_line_start(Lexer *lexer) {
    int cursor = lexer->pos - 1;
    while (cursor >= 0) {
        char c = lexer->text[cursor];
        if (c == '\n') return 1;
        if (c != ' ' && c != '\t' && c != '\r') return 0;
        cursor -= 1;
    }
    return 1;
}

int lex_file(SourceFile *file, Diagnostics *diagnostics, Arena *arena, TokenStream *out) {
    Lexer lexer;
    Token token;
    lexer.file = file;
    lexer.diagnostics = diagnostics;
    lexer.arena = arena;
    lexer.text = file->text;
    lexer.length = (int)file->length;
    lexer.pos = 0;
    lexer.tokens = NULL;
    lexer.count = 0;
    lexer.capacity = 0;

    for (;;) {
        int start;
        int c;
        skip_trivia(&lexer);
        c = peek_at(&lexer, 0);
        if (c < 0) break;

        if (c == '#' && at_line_start(&lexer)) {
            int directive_start = lexer.pos;
            while (lexer.pos < lexer.length && lexer.text[lexer.pos] != '\n') {
                if (lexer.text[lexer.pos] == '\\' && lexer.pos + 1 < lexer.length &&
                    lexer.text[lexer.pos + 1] == '\n') {
                    lexer.pos += 2;
                    continue;
                }
                lexer.pos += 1;
            }
            diag_warning(diagnostics, directive_start,
                         "preprocessor directives are not supported yet; line ignored");
            continue;
        }

        start = lexer.pos;
        memset(&token, 0, sizeof(token));
        token.offset = start;

        if (is_ident_start(c)) {
            while (is_ident_char(peek_at(&lexer, 0))) lexer.pos += 1;
            token.kind = lex_keyword_lookup(lexer.text + start, lexer.pos - start);
            token.text = arena_strndup(arena, lexer.text + start, (size_t)(lexer.pos - start));
        } else if (is_digit(c) || (c == '.' && is_digit(peek_at(&lexer, 1)))) {
            lex_number(&lexer, &token);
            token.text = arena_strndup(arena, lexer.text + start, (size_t)(lexer.pos - start));
        } else if (c == '"') {
            lex_string(&lexer, &token);
        } else if (c == '\'') {
            lex_char(&lexer, &token);
        } else {
            token.kind = lex_punctuator(&lexer);
            if (token.kind == T_EOF) {
                diag_error(diagnostics, start, "unexpected character '%c'", c);
                lexer.pos += 1;
                continue;
            }
        }

        token.length = lexer.pos - start;
        push_token(&lexer, token);
    }

    memset(&token, 0, sizeof(token));
    token.kind = T_EOF;
    token.offset = lexer.length;
    push_token(&lexer, token);

    out->tokens = lexer.tokens;
    out->count = lexer.count;
    out->arena = arena;
    return diagnostics->error_count == 0;
}
