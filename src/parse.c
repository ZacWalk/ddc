#include "parse.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct VarScope VarScope;
typedef struct TagScope TagScope;
typedef struct Scope Scope;

struct VarScope {
    VarScope *next;
    const char *name;
    Obj *var;
    Type *type_def;
    Type *enum_type;
    long long enum_value;
    unsigned char is_enum_const;
};

struct TagScope {
    TagScope *next;
    const char *name;
    Type *type;
};

struct Scope {
    Scope *parent;
    VarScope *vars;
    TagScope *tags;
};

typedef struct {
    unsigned char is_typedef;
    unsigned char is_static;
    unsigned char is_extern;
    unsigned char is_inline;
    unsigned char is_auto; /* C23: infer the type from the initialiser */
    unsigned char is_noreturn;
    int noreturn_offset;
    unsigned char is_constexpr;
    unsigned char is_maybe_unused; /* [[maybe_unused]] on the declaration */
    int alignment;                 /* alignas: the strictest value requested, or 0 */
} Storage;

typedef struct {
    TokenStream *tokens;
    int pos;
    Diagnostics *diagnostics;
    Arena *arena;
    Scope *scope;
    Obj *globals_head;
    Obj *globals_tail;
    Obj *locals_head;
    Obj *locals_tail;
    int local_count;
    Obj *current_function;
    Type *current_return;
    Node *current_switch;
    int anonymous_counter;
    int label_counter;
    LangOptions options;
} Parser;

static Node *parse_expression(Parser *parser);
static Node *parse_assignment(Parser *parser);
static Node *parse_conditional(Parser *parser);
static Node *parse_cast_expression(Parser *parser);
static Node *parse_unary(Parser *parser);
static Node *parse_statement(Parser *parser);
static Node *parse_compound_statement(Parser *parser);
static Type *parse_declspec(Parser *parser, Storage *storage);
static Type *parse_declarator(Parser *parser, Type *base, const char **name, int *name_offset,
                              Storage *attributes);
static Type *parse_abstract_declarator(Parser *parser, Type *base);
static Type *parse_type_name(Parser *parser);
static int is_typename(Parser *parser, int lookahead);
static void parse_initializer(Parser *parser, Type *type, int base_offset, InitElem **head,
                              InitElem **tail);
static Node *convert_to(Parser *parser, Node *node, Type *target);
static Node *decay(Parser *parser, Node *node);
static int eval_const(Parser *parser, Node *node, long long *out);

/* ------------------------------------------------------------------ tokens */

static Token *peek(Parser *parser) { return &parser->tokens->tokens[parser->pos]; }

static Token *peek_ahead(Parser *parser, int ahead) {
    int index = parser->pos + ahead;
    if (index >= parser->tokens->count) index = parser->tokens->count - 1;
    return &parser->tokens->tokens[index];
}

static TokenKind current_kind(Parser *parser) { return peek(parser)->kind; }

static int at(Parser *parser, TokenKind kind) { return current_kind(parser) == kind; }

static Token *advance(Parser *parser) {
    Token *token = peek(parser);
    if (token->kind != T_EOF) parser->pos += 1;
    return token;
}

static int accept(Parser *parser, TokenKind kind) {
    if (!at(parser, kind)) return 0;
    advance(parser);
    return 1;
}

/* A fix may only edit text the user wrote, in a place where inserting it means
   what it says. A token from a macro's replacement list is reported at the
   invocation, and a token inside an invocation is surrounded by the call
   itself, so neither offers a position an edit may use. */
static int token_is_editable(const Token *token) {
    return token->offset >= 0 && token->length > 0 && token->expansion == NULL &&
           !token->in_macro_use;
}

static Token *expect(Parser *parser, TokenKind kind) {
    Token *token = peek(parser);
    Diagnostic *diagnostic;
    const char *spelling;
    if (token->kind == kind) return advance(parser);
    diagnostic = diag_report(parser->diagnostics, DIAG_ERROR, "ddc.parse.expected-token", NULL,
                             diag_point(token->offset), "expected '%s' but found '%s'",
                             token_kind_name(kind), token_kind_name(token->kind));
    spelling = token_kind_spelling(kind);
    if (spelling != NULL && parser->pos > 0) {
        /* The token belongs after what was already accepted, not in front of
           whatever turned up instead. */
        Token *previous = &parser->tokens->tokens[parser->pos - 1];
        if (token_is_editable(previous)) {
            DiagFix *fix =
                diag_fix(parser->diagnostics, diagnostic, "insert the missing '%s'", spelling);
            diag_fix_insert(parser->diagnostics, fix, previous->offset + previous->length,
                            spelling);
        }
    }
    return token;
}

/* ------------------------------------------------------------------ scopes */

static void scope_enter(Parser *parser) {
    Scope *scope = (Scope *)arena_alloc(parser->arena, sizeof(Scope));
    scope->parent = parser->scope;
    parser->scope = scope;
}

/* Reports the locals of a scope that were declared and never read. A scope
   closing is the first point at which "never referenced" is settled, so the
   check belongs here rather than at the end of the function. */
static void report_unused(Parser *parser, Scope *scope) {
    VarScope *entry;
    for (entry = scope->vars; entry != NULL; entry = entry->next) {
        Obj *var = entry->var;
        if (var == NULL || var->kind != OBJ_LOCAL) continue;
        if (var->name == NULL || var->is_referenced || var->is_maybe_unused) continue;
        if (var->is_parameter) {
            diag_warning(parser->diagnostics, "ddc.sema.unused-parameter", "unused-parameter",
                         var->offset, "unused parameter '%s'", var->name);
        } else {
            diag_warning(parser->diagnostics, "ddc.sema.unused-variable", "unused", var->offset,
                         "unused variable '%s'", var->name);
        }
    }
}

static void scope_leave(Parser *parser) {
    if (parser->scope == NULL) return;
    report_unused(parser, parser->scope);
    parser->scope = parser->scope->parent;
}

static VarScope *scope_declare(Parser *parser, const char *name) {
    VarScope *entry = (VarScope *)arena_alloc(parser->arena, sizeof(VarScope));
    entry->name = name;
    entry->next = parser->scope->vars;
    parser->scope->vars = entry;
    return entry;
}

static VarScope *scope_lookup(Parser *parser, const char *name) {
    Scope *scope;
    for (scope = parser->scope; scope != NULL; scope = scope->parent) {
        VarScope *entry;
        for (entry = scope->vars; entry != NULL; entry = entry->next) {
            if (strcmp(entry->name, name) == 0) return entry;
        }
    }
    return NULL;
}

static VarScope *scope_lookup_local(Parser *parser, const char *name) {
    VarScope *entry;
    for (entry = parser->scope->vars; entry != NULL; entry = entry->next) {
        if (strcmp(entry->name, name) == 0) return entry;
    }
    return NULL;
}

/* Warns when a declaration hides one from an enclosing scope. Shadowing is
   legal and often deliberate, so the group is off unless asked for. */
static void check_shadowing(Parser *parser, const char *name, int offset) {
    VarScope *outer;
    Diagnostic *diagnostic;
    if (name == NULL || parser->scope == NULL) return;
    /* A name already declared in this scope is a redeclaration, reported by
       the caller; it hides nothing. */
    if (scope_lookup_local(parser, name) != NULL) return;
    outer = scope_lookup(parser, name);
    if (outer == NULL || outer->var == NULL) return;
    diagnostic = diag_report(parser->diagnostics, DIAG_WARNING, "ddc.sema.shadowed-declaration",
                             "shadow", diag_point(offset), "declaration of '%s' hides an outer one",
                             name);
    diag_attach_note(parser->diagnostics, diagnostic, diag_point(outer->var->offset),
                     "the declaration it hides is here");
}

static void scope_declare_tag(Parser *parser, const char *name, Type *type) {
    TagScope *entry = (TagScope *)arena_alloc(parser->arena, sizeof(TagScope));
    entry->name = name;
    entry->type = type;
    entry->next = parser->scope->tags;
    parser->scope->tags = entry;
}

static Type *scope_lookup_tag(Parser *parser, const char *name, int current_scope_only) {
    Scope *scope;
    for (scope = parser->scope; scope != NULL; scope = scope->parent) {
        TagScope *entry;
        for (entry = scope->tags; entry != NULL; entry = entry->next) {
            if (strcmp(entry->name, name) == 0) return entry->type;
        }
        if (current_scope_only) break;
    }
    return NULL;
}

/* ------------------------------------------------------------------- nodes */

static Node *new_node(Parser *parser, NodeKind kind, int offset) {
    Node *node = (Node *)arena_alloc(parser->arena, sizeof(Node));
    node->kind = kind;
    node->offset = offset;
    return node;
}

static Node *new_number(Parser *parser, long long value, Type *type, int offset) {
    Node *node = new_node(parser, ND_NUM, offset);
    node->int_value = value;
    node->type = type;
    return node;
}

static Node *new_unary(Parser *parser, NodeKind kind, Node *operand, int offset) {
    Node *node = new_node(parser, kind, offset);
    node->lhs = operand;
    return node;
}

static Node *new_binary(Parser *parser, NodeKind kind, Node *left, Node *right, int offset) {
    Node *node = new_node(parser, kind, offset);
    node->lhs = left;
    node->rhs = right;
    return node;
}

static Node *new_cast(Parser *parser, Node *operand, Type *target) {
    Node *node;
    if (operand == NULL || operand->type == NULL) return operand;
    node = new_node(parser, ND_CAST, operand->offset);
    node->lhs = operand;
    node->type = target;
    return node;
}

/* ----------------------------------------------------------------- symbols */

static Obj *new_object(Parser *parser, ObjKind kind, const char *name, Type *type, int offset) {
    Obj *object = (Obj *)arena_alloc(parser->arena, sizeof(Obj));
    object->kind = kind;
    object->name = name;
    object->type = type;
    object->offset = offset;
    object->slot = -1;
    return object;
}

static void append_global(Parser *parser, Obj *object) {
    if (parser->globals_tail == NULL) {
        parser->globals_head = object;
    } else {
        parser->globals_tail->next = object;
    }
    parser->globals_tail = object;
}

static Obj *new_local(Parser *parser, const char *name, Type *type, int offset) {
    Obj *object = new_object(parser, OBJ_LOCAL, name, type, offset);
    object->slot = parser->local_count;
    parser->local_count += 1;
    if (parser->locals_tail == NULL) {
        parser->locals_head = object;
    } else {
        parser->locals_tail->next = object;
    }
    parser->locals_tail = object;
    if (name != NULL) scope_declare(parser, name)->var = object;
    return object;
}

static Obj *new_global(Parser *parser, const char *name, Type *type, int offset) {
    Obj *object = new_object(parser, OBJ_GLOBAL, name, type, offset);
    append_global(parser, object);
    if (name != NULL) scope_declare(parser, name)->var = object;
    return object;
}

static const char *unique_name(Parser *parser, const char *prefix) {
    char buffer[64];
    snprintf(buffer, sizeof(buffer), "%s%d", prefix, parser->anonymous_counter);
    parser->anonymous_counter += 1;
    return arena_strdup(parser->arena, buffer);
}

/* The type one code unit of a prefixed literal has. C23 gives u8 literals
   char8_t and the others char16_t/char32_t/wchar_t, which on this target are
   these unsigned integer types. */
static Type *literal_unit_type(int prefix) {
    switch (prefix) {
    case LIT_PREFIX_U8: return type_uchar();
    case LIT_PREFIX_U16: return type_ushort();
    case LIT_PREFIX_U32: return type_uint();
    case LIT_PREFIX_WIDE: return type_ushort(); /* wchar_t is 16-bit on Windows */
    default: return type_char();
    }
}

/* String literals become anonymous read-only globals of array-of-unit type. */
static Obj *new_string_literal(Parser *parser, const char *data, int length, int prefix,
                               int offset) {
    int unit = lex_prefix_width(prefix);
    Type *type = type_array_of(parser->arena, literal_unit_type(prefix),
                               (long long)(length / unit) + 1);
    Obj *object = new_object(parser, OBJ_GLOBAL, unique_name(parser, "__ddc_str"), type, offset);
    object->is_static = 1;
    object->is_definition = 1;
    object->is_string_literal = 1;
    /* One more unit of zeroes for the terminator. */
    object->init_size = length + unit;
    object->init_bytes = (char *)arena_alloc(parser->arena, (size_t)length + (size_t)unit);
    if (length > 0) memcpy(object->init_bytes, data, (size_t)length);
    append_global(parser, object);
    return object;
}

/* --------------------------------------------------------------- utilities */

static const char *describe(Parser *parser, Type *type) {
    return type_to_string(parser->arena, type);
}

static Node *decay(Parser *parser, Node *node) {
    if (node == NULL || node->type == NULL) return node;
    if (node->type->kind == TY_ARRAY) {
        Node *address = new_unary(parser, ND_ADDR, node, node->offset);
        address->type = type_pointer_to(parser->arena, node->type->base);
        return address;
    }
    if (node->type->kind == TY_FUNC) {
        Node *address = new_unary(parser, ND_ADDR, node, node->offset);
        address->type = type_pointer_to(parser->arena, node->type);
        return address;
    }
    return node;
}

static Node *convert_to(Parser *parser, Node *node, Type *target) {
    if (node == NULL || node->type == NULL || target == NULL) return node;
    if (node->type == target) return node;
    if (type_equal(node->type, target)) return node;
    if (target->kind == TY_VOID) {
        Node *cast = new_cast(parser, node, target);
        return cast;
    }
    return new_cast(parser, node, target);
}

/* Converts a scalar to the boolean value used by control flow. */
static Node *to_condition(Parser *parser, Node *node) {
    node = decay(parser, node);
    if (node != NULL && node->type != NULL && !type_is_scalar(node->type)) {
        diag_error(parser->diagnostics, "ddc.type.invalid-condition", node->offset,
                   "value of type '%s' is not a valid condition", describe(parser, node->type));
    }
    return node;
}

static int is_lvalue(Node *node) {
    if (node == NULL) return 0;
    switch (node->kind) {
    case ND_VAR: return node->var == NULL || node->var->kind != OBJ_FUNCTION;
    case ND_DEREF: return 1;
    case ND_MEMBER: return 1;
    case ND_COMPOUND_LITERAL: return 1;
    default: return 0;
    }
}

static void require_lvalue(Parser *parser, Node *node, const char *what) {
    if (!is_lvalue(node)) {
        diag_error(parser->diagnostics, "ddc.type.not-assignable", node != NULL ? node->offset : -1,
                   "%s requires a modifiable lvalue", what);
    }
}

/* ------------------------------------------------- arithmetic node building */

/* Builds `left + right` applying pointer scaling and the usual conversions. */
static Node *build_add(Parser *parser, Node *left, Node *right, int offset) {
    Node *node;
    left = decay(parser, left);
    right = decay(parser, right);
    if (left->type == NULL || right->type == NULL) return left;

    if (type_is_arithmetic(left->type) && type_is_arithmetic(right->type)) {
        Type *common = type_usual_arithmetic(left->type, right->type);
        node = new_binary(parser, ND_ADD, convert_to(parser, left, common),
                          convert_to(parser, right, common), offset);
        node->type = common;
        return node;
    }
    if (left->type->kind == TY_PTR && type_is_integer(right->type)) {
        int scale = left->type->base != NULL ? left->type->base->size : 1;
        Node *scaled = convert_to(parser, right, type_llong());
        if (scale != 1) {
            Node *factor = new_number(parser, scale, type_llong(), offset);
            scaled = new_binary(parser, ND_MUL, scaled, factor, offset);
            scaled->type = type_llong();
        }
        node = new_binary(parser, ND_ADD, left, scaled, offset);
        node->type = left->type;
        return node;
    }
    if (type_is_integer(left->type) && right->type->kind == TY_PTR) {
        return build_add(parser, right, left, offset);
    }
    diag_error(parser->diagnostics, "ddc.type.invalid-addition", offset,
               "invalid operands to '+': '%s' and '%s'", describe(parser, left->type),
               describe(parser, right->type));
    return new_number(parser, 0, type_int(), offset);
}

static Node *build_sub(Parser *parser, Node *left, Node *right, int offset) {
    Node *node;
    left = decay(parser, left);
    right = decay(parser, right);
    if (left->type == NULL || right->type == NULL) return left;

    if (type_is_arithmetic(left->type) && type_is_arithmetic(right->type)) {
        Type *common = type_usual_arithmetic(left->type, right->type);
        node = new_binary(parser, ND_SUB, convert_to(parser, left, common),
                          convert_to(parser, right, common), offset);
        node->type = common;
        return node;
    }
    if (left->type->kind == TY_PTR && type_is_integer(right->type)) {
        int scale = left->type->base != NULL ? left->type->base->size : 1;
        Node *scaled = convert_to(parser, right, type_llong());
        if (scale != 1) {
            Node *factor = new_number(parser, scale, type_llong(), offset);
            scaled = new_binary(parser, ND_MUL, scaled, factor, offset);
            scaled->type = type_llong();
        }
        node = new_binary(parser, ND_SUB, left, scaled, offset);
        node->type = left->type;
        return node;
    }
    if (left->type->kind == TY_PTR && right->type->kind == TY_PTR) {
        int scale = left->type->base != NULL ? left->type->base->size : 1;
        Node *difference = new_binary(parser, ND_SUB, left, right, offset);
        difference->type = type_llong();
        if (scale != 1) {
            Node *divisor = new_number(parser, scale, type_llong(), offset);
            difference = new_binary(parser, ND_DIV, difference, divisor, offset);
            difference->type = type_llong();
        }
        return difference;
    }
    diag_error(parser->diagnostics, "ddc.type.invalid-subtraction", offset,
               "invalid operands to '-': '%s' and '%s'", describe(parser, left->type),
               describe(parser, right->type));
    return new_number(parser, 0, type_int(), offset);
}

/* Builds an arithmetic, bitwise, shift or relational node with C semantics. */
static Node *build_binary(Parser *parser, NodeKind kind, Node *left, Node *right, int offset) {
    Node *node;
    if (kind == ND_ADD) return build_add(parser, left, right, offset);
    if (kind == ND_SUB) return build_sub(parser, left, right, offset);

    left = decay(parser, left);
    right = decay(parser, right);
    if (left->type == NULL || right->type == NULL) return left;

    switch (kind) {
    case ND_MUL:
    case ND_DIV: {
        Type *common;
        if (!type_is_arithmetic(left->type) || !type_is_arithmetic(right->type)) {
            diag_error(parser->diagnostics, "ddc.type.invalid-arithmetic", offset,
                       "invalid operands to arithmetic operator");
            return new_number(parser, 0, type_int(), offset);
        }
        common = type_usual_arithmetic(left->type, right->type);
        node = new_binary(parser, kind, convert_to(parser, left, common),
                          convert_to(parser, right, common), offset);
        node->type = common;
        return node;
    }
    case ND_MOD:
    case ND_BITAND:
    case ND_BITOR:
    case ND_BITXOR: {
        Type *common;
        if (!type_is_integer(left->type) || !type_is_integer(right->type)) {
            diag_error(parser->diagnostics, "ddc.type.expected-integer", offset,
                       "operand of integer operator is not an integer");
            return new_number(parser, 0, type_int(), offset);
        }
        common = type_usual_arithmetic(left->type, right->type);
        node = new_binary(parser, kind, convert_to(parser, left, common),
                          convert_to(parser, right, common), offset);
        node->type = common;
        return node;
    }
    case ND_SHL:
    case ND_SHR: {
        Type *result;
        if (!type_is_integer(left->type) || !type_is_integer(right->type)) {
            diag_error(parser->diagnostics, "ddc.type.invalid-shift-operand", offset,
                       "operand of shift operator is not an integer");
            return new_number(parser, 0, type_int(), offset);
        }
        result = type_promote(left->type);
        node = new_binary(parser, kind, convert_to(parser, left, result),
                          convert_to(parser, right, type_int()), offset);
        node->type = result;
        return node;
    }
    case ND_EQ:
    case ND_NE:
    case ND_LT:
    case ND_LE: {
        if (type_is_arithmetic(left->type) && type_is_arithmetic(right->type)) {
            Type *common = type_usual_arithmetic(left->type, right->type);
            node = new_binary(parser, kind, convert_to(parser, left, common),
                              convert_to(parser, right, common), offset);
        } else if (left->type->kind == TY_PTR || right->type->kind == TY_PTR) {
            Type *pointer = left->type->kind == TY_PTR ? left->type : right->type;
            node = new_binary(parser, kind, convert_to(parser, left, pointer),
                              convert_to(parser, right, pointer), offset);
        } else {
            diag_error(parser->diagnostics, "ddc.type.invalid-comparison", offset,
                       "invalid operands to comparison");
            return new_number(parser, 0, type_int(), offset);
        }
        node->arith_type = node->lhs->type;
        node->type = type_int();
        return node;
    }
    default: break;
    }
    diag_error(parser->diagnostics, "ddc.internal.unsupported-binary-operator", offset,
               "unsupported binary operator");
    return new_number(parser, 0, type_int(), offset);
}

/* --------------------------------------------------- constant  expressions */

static int eval_const_addr(Parser *parser, Node *node, const char **symbol, long long *addend);

static int eval_const(Parser *parser, Node *node, long long *out) {
    long long left = 0;
    long long right = 0;
    if (node == NULL) return 0;
    switch (node->kind) {
    case ND_NUM: *out = node->int_value; return 1;
    case ND_FNUM: *out = (long long)node->float_value; return 1;
    case ND_VAR:
        if (node->var != NULL && node->var->kind == OBJ_ENUM_CONST) {
            *out = node->var->enum_value;
            return 1;
        }
        return 0;
    case ND_CAST: {
        long long value;
        if (!eval_const(parser, node->lhs, &value)) return 0;
        if (node->type != NULL && type_is_integer(node->type)) {
            int bits = node->type->size * 8;
            if (bits < 64) {
                unsigned long long mask = (1ull << bits) - 1ull;
                unsigned long long truncated = (unsigned long long)value & mask;
                if (!node->type->is_unsigned && (truncated & (1ull << (bits - 1))) != 0) {
                    truncated |= ~mask;
                }
                value = (long long)truncated;
            }
        }
        *out = value;
        return 1;
    }
    case ND_NEG:
        if (!eval_const(parser, node->lhs, &left)) return 0;
        *out = -left;
        return 1;
    case ND_BITNOT:
        if (!eval_const(parser, node->lhs, &left)) return 0;
        *out = ~left;
        return 1;
    case ND_NOT:
        if (!eval_const(parser, node->lhs, &left)) return 0;
        *out = left == 0 ? 1 : 0;
        return 1;
    case ND_COND: {
        long long condition;
        if (!eval_const(parser, node->cond, &condition)) return 0;
        return eval_const(parser, condition != 0 ? node->then_arm : node->else_arm, out);
    }
    case ND_LOGAND:
        if (!eval_const(parser, node->lhs, &left) || !eval_const(parser, node->rhs, &right)) return 0;
        *out = (left != 0 && right != 0) ? 1 : 0;
        return 1;
    case ND_LOGOR:
        if (!eval_const(parser, node->lhs, &left) || !eval_const(parser, node->rhs, &right)) return 0;
        *out = (left != 0 || right != 0) ? 1 : 0;
        return 1;
    default: break;
    }

    if (node->lhs == NULL || node->rhs == NULL) return 0;
    if (!eval_const(parser, node->lhs, &left)) return 0;
    if (!eval_const(parser, node->rhs, &right)) return 0;
    {
        int is_unsigned = node->lhs->type != NULL && node->lhs->type->is_unsigned;
        switch (node->kind) {
        case ND_ADD: *out = left + right; return 1;
        case ND_SUB: *out = left - right; return 1;
        case ND_MUL: *out = left * right; return 1;
        case ND_DIV:
            if (right == 0) return 0;
            *out = is_unsigned ? (long long)((unsigned long long)left / (unsigned long long)right)
                               : left / right;
            return 1;
        case ND_MOD:
            if (right == 0) return 0;
            *out = is_unsigned ? (long long)((unsigned long long)left % (unsigned long long)right)
                               : left % right;
            return 1;
        case ND_BITAND: *out = left & right; return 1;
        case ND_BITOR: *out = left | right; return 1;
        case ND_BITXOR: *out = left ^ right; return 1;
        case ND_SHL: *out = (long long)((unsigned long long)left << (right & 63)); return 1;
        case ND_SHR:
            *out = is_unsigned ? (long long)((unsigned long long)left >> (right & 63))
                               : (left >> (right & 63));
            return 1;
        case ND_EQ: *out = left == right; return 1;
        case ND_NE: *out = left != right; return 1;
        case ND_LT:
            *out = is_unsigned ? ((unsigned long long)left < (unsigned long long)right)
                               : (left < right);
            return 1;
        case ND_LE:
            *out = is_unsigned ? ((unsigned long long)left <= (unsigned long long)right)
                               : (left <= right);
            return 1;
        case ND_COMMA: *out = right; return 1;
        default: return 0;
        }
    }
}

/* Recognises `&global`, `array`, `function` and offsets thereof. */
static int eval_const_addr(Parser *parser, Node *node, const char **symbol, long long *addend) {
    if (node == NULL) return 0;
    switch (node->kind) {
    case ND_ADDR:
        if (node->lhs != NULL && node->lhs->kind == ND_VAR && node->lhs->var != NULL &&
            node->lhs->var->kind != OBJ_LOCAL) {
            *symbol = node->lhs->var->name;
            *addend = 0;
            return 1;
        }
        if (node->lhs != NULL && node->lhs->kind == ND_MEMBER) {
            const char *base_symbol;
            long long base_addend;
            Node *inner = new_node(parser, ND_ADDR, node->offset);
            inner->lhs = node->lhs->lhs;
            if (!eval_const_addr(parser, inner, &base_symbol, &base_addend)) return 0;
            *symbol = base_symbol;
            *addend = base_addend + node->lhs->member->offset;
            return 1;
        }
        return 0;
    case ND_VAR:
        if (node->var != NULL && node->var->kind != OBJ_LOCAL &&
            (node->type->kind == TY_ARRAY || node->type->kind == TY_FUNC)) {
            *symbol = node->var->name;
            *addend = 0;
            return 1;
        }
        return 0;
    case ND_CAST: return eval_const_addr(parser, node->lhs, symbol, addend);
    case ND_ADD:
    case ND_SUB: {
        long long value;
        if (eval_const_addr(parser, node->lhs, symbol, addend) &&
            eval_const(parser, node->rhs, &value)) {
            *addend += node->kind == ND_ADD ? value : -value;
            return 1;
        }
        if (node->kind == ND_ADD && eval_const_addr(parser, node->rhs, symbol, addend) &&
            eval_const(parser, node->lhs, &value)) {
            *addend += value;
            return 1;
        }
        return 0;
    }
    default: return 0;
    }
}

static long long parse_const_expression(Parser *parser) {
    int offset = peek(parser)->offset;
    Node *node = parse_conditional(parser);
    long long value = 0;
    if (!eval_const(parser, node, &value)) {
        diag_error(parser->diagnostics, "ddc.sema.expected-constant", offset,
                   "expected a constant expression");
    }
    return value;
}

/* The strictest alignment ddc can honour. The stack frame is kept 16-byte
   aligned and both backends align data sections to 16, so anything beyond that
   would need frame realignment and wider section alignment. */
#define DDC_MAX_ALIGNMENT 16

/* alignas(constant-expression) or alignas(type-name), C23 6.7.5. The strictest
   request on one declaration wins. */
static void parse_alignment_specifier(Parser *parser, Storage *storage) {
    int offset = peek(parser)->offset;
    long long requested = 0;
    advance(parser);
    if (!accept(parser, T_LPAREN)) {
        diag_error(parser->diagnostics, "ddc.parse.expected-token", peek(parser)->offset,
                   "expected '(' after 'alignas'");
        return;
    }
    if (is_typename(parser, 0)) {
        Type *type = parse_type_name(parser);
        requested = type != NULL && type->align > 0 ? type->align : 1;
    } else {
        requested = parse_const_expression(parser);
    }
    expect(parser, T_RPAREN);
    /* alignas(0) is required to have no effect at all. */
    if (requested == 0) return;
    if (requested < 0 || (requested & (requested - 1)) != 0) {
        diag_error(parser->diagnostics, "ddc.sema.invalid-alignment", offset,
                   "alignment %lld is not a positive power of two", requested);
        return;
    }
    if (requested > DDC_MAX_ALIGNMENT) {
        diag_error(parser->diagnostics, "ddc.limit.over-alignment", offset,
                   "alignment %lld is stricter than the %d bytes ddc can guarantee", requested,
                   DDC_MAX_ALIGNMENT);
        return;
    }
    if (storage == NULL) {
        diag_error(parser->diagnostics, "ddc.sema.unexpected-alignas", offset,
                   "'alignas' is not permitted here");
        return;
    }
    if ((int)requested > storage->alignment) storage->alignment = (int)requested;
}

/* Checks an alignas request against the declared type and reports the value to
   use. Alignment belongs to the declaration rather than the type — a shared
   struct type must stay the one its tag names — so the caller records it on the
   object or member it declares. Returns 0 when nothing was requested. */
static int checked_alignment(Parser *parser, Type *type, const Storage *storage, int offset) {
    if (storage->alignment == 0 || type == NULL) return 0;
    if (type->kind == TY_FUNC) {
        diag_error(parser->diagnostics, "ddc.sema.unexpected-alignas", offset,
                   "'alignas' cannot be applied to a function");
        return 0;
    }
    if (storage->is_typedef) {
        diag_error(parser->diagnostics, "ddc.sema.unexpected-alignas", offset,
                   "'alignas' cannot be applied to a typedef");
        return 0;
    }
    if (storage->alignment < type->align) {
        diag_error(parser->diagnostics, "ddc.sema.alignment-too-weak", offset,
                   "alignment %d is weaker than the %d bytes '%s' requires", storage->alignment,
                   type->align, describe(parser, type));
        return 0;
    }
    return storage->alignment;
}

/* -------------------------------------------------------------- type names */

static int is_typename(Parser *parser, int lookahead) {
    Token *token = peek_ahead(parser, lookahead);
    switch (token->kind) {
    case T_KW_VOID:
    case T_KW_BOOL:
    case T_KW_CHAR:
    case T_KW_SHORT:
    case T_KW_INT:
    case T_KW_LONG:
    case T_KW_FLOAT:
    case T_KW_DOUBLE:
    case T_KW_SIGNED:
    case T_KW_UNSIGNED:
    case T_KW_STRUCT:
    case T_KW_UNION:
    case T_KW_ENUM:
    case T_KW_CONST:
    case T_KW_VOLATILE:
    case T_KW_STATIC:
    case T_KW_EXTERN:
    case T_KW_TYPEDEF:
    case T_KW_AUTO:
    case T_KW_REGISTER:
    case T_KW_INLINE:
    case T_KW_RESTRICT:
    case T_KW_CONSTEXPR:
    case T_KW_THREAD_LOCAL:
    case T_KW_TYPEOF:
    case T_KW_TYPEOF_UNQUAL:
    case T_KW_ALIGNAS: return 1;
    case T_LBRACKET:
        return peek_ahead(parser, lookahead + 1)->kind == T_LBRACKET;
    case T_IDENT: {
        VarScope *entry = scope_lookup(parser, token->text);
        if (strcmp(token->text, "_Noreturn") == 0) return 1;
        return entry != NULL && entry->type_def != NULL;
    }
    default: return 0;
    }
}

static Type *parse_struct_or_union(Parser *parser, TypeKind kind) {
    int keyword_offset = peek(parser)->offset;
    const char *tag = NULL;
    Type *type = NULL;
    advance(parser);
    if (at(parser, T_IDENT)) tag = advance(parser)->text;

    if (tag != NULL && !at(parser, T_LBRACE)) {
        Type *found = scope_lookup_tag(parser, tag, 0);
        if (found != NULL) return found;
        type = type_new_record(parser->arena, kind, tag);
        scope_declare_tag(parser, tag, type);
        return type;
    }

    if (tag != NULL) {
        Type *found = scope_lookup_tag(parser, tag, 1);
        if (found != NULL && found->kind == kind && !found->is_complete) {
            type = found;
        }
    }
    if (type == NULL) {
        type = type_new_record(parser->arena, kind, tag);
        if (tag != NULL) scope_declare_tag(parser, tag, type);
    }

    expect(parser, T_LBRACE);
    {
        Member *tail = NULL;
        int index = 0;
        while (!at(parser, T_RBRACE) && !at(parser, T_EOF)) {
            Storage storage;
            Type *base;
            memset(&storage, 0, sizeof(storage));
            base = parse_declspec(parser, &storage);
            if (accept(parser, T_SEMI)) {
                if (storage.is_noreturn) {
                    diag_error(parser->diagnostics, "ddc.sema.invalid-noreturn",
                               storage.noreturn_offset, "'noreturn' applies only to functions");
                }
                continue;
            }
            for (;;) {
                const char *name = NULL;
                int name_offset = peek(parser)->offset;
                Type *member_type = parse_declarator(parser, base, &name, &name_offset, &storage);
                Member *member = (Member *)arena_alloc(parser->arena, sizeof(Member));
                if (storage.is_noreturn) {
                    diag_error(parser->diagnostics, "ddc.sema.invalid-noreturn",
                               storage.noreturn_offset, "'noreturn' applies only to functions");
                }
                member->align = checked_alignment(parser, member_type, &storage, name_offset);
                if (accept(parser, T_COLON)) {
                    diag_error(parser->diagnostics, "ddc.limit.bit-fields", name_offset,
                               "bit-fields are not supported yet");
                    parse_const_expression(parser);
                }
                member->type = member_type;
                member->name = name;
                member->index = index;
                index += 1;
                if (tail == NULL) {
                    type->members = member;
                } else {
                    tail->next = member;
                }
                tail = member;
                type->member_count += 1;
                if (!accept(parser, T_COMMA)) break;
            }
            expect(parser, T_SEMI);
        }
        expect(parser, T_RBRACE);
    }
    type_finish_record(type);
    if (type->member_count == 0) {
        diag_warning(parser->diagnostics, "ddc.sema.empty-record", "empty-record", keyword_offset,
                     "empty struct or union");
    }
    return type;
}

static Type *parse_enum(Parser *parser) {
    const char *tag = NULL;
    Type *type;
    Type *fixed = NULL;
    advance(parser);
    if (at(parser, T_IDENT)) tag = advance(parser)->text;
    /* C23 allows a fixed underlying type: `enum E : unsigned char { ... }`. */
    if (accept(parser, T_COLON)) {
        fixed = parse_type_name(parser);
        if (fixed != NULL && !type_is_integer(fixed)) {
            diag_error(parser->diagnostics, "ddc.sema.enum-underlying-type", peek(parser)->offset,
                       "the underlying type of an enumeration must be an integer type");
            fixed = NULL;
        }
    }
    if (tag != NULL && !at(parser, T_LBRACE)) {
        Type *found = scope_lookup_tag(parser, tag, 0);
        if (found != NULL) return found;
    }
    type = type_new_enum(parser->arena, tag);
    if (fixed != NULL) {
        type->size = fixed->size;
        type->align = fixed->align;
        type->is_unsigned = fixed->is_unsigned;
        type->has_fixed_underlying = 1;
    }
    if (tag != NULL) scope_declare_tag(parser, tag, type);

    expect(parser, T_LBRACE);
    {
        long long next_value = 0;
        while (!at(parser, T_RBRACE) && !at(parser, T_EOF)) {
            Token *name_token = expect(parser, T_IDENT);
            Obj *constant;
            if (accept(parser, T_ASSIGN)) next_value = parse_const_expression(parser);
            constant = new_object(parser, OBJ_ENUM_CONST, name_token->text, type, name_token->offset);
            constant->enum_value = next_value;
            scope_declare(parser, name_token->text)->var = constant;
            next_value += 1;
            if (!accept(parser, T_COMMA)) break;
        }
        expect(parser, T_RBRACE);
    }
    type->is_complete = 1;
    return type;
}

/* C23 attribute sequences. Unknown attributes must be ignored rather than
   rejected, so they are reported under an opt-out warning group instead. */
static int at_attribute_start(Parser *parser) {
    return at(parser, T_LBRACKET) && peek_ahead(parser, 1)->kind == T_LBRACKET;
}

static void parse_attribute_specifiers(Parser *parser, Storage *storage) {
    while (at_attribute_start(parser)) {
        int depth = 0;
        int parens = 0;
        advance(parser);
        advance(parser);
        depth = 2;
        while (depth > 0 && !at(parser, T_EOF)) {
            if (at(parser, T_LBRACKET)) {
                depth += 1;
            } else if (at(parser, T_RBRACKET)) {
                depth -= 1;
            } else if (at(parser, T_LPAREN)) {
                parens += 1;
            } else if (at(parser, T_RPAREN) && parens > 0) {
                parens -= 1;
            } else if (depth == 2 && parens == 0 && at(parser, T_IDENT)) {
                const char *name = peek(parser)->text;
                int offset = peek(parser)->offset;
                /* A `vendor::name` attribute is entirely vendor-specific, so
                   consume both halves without complaining about the name. */
                if (peek_ahead(parser, 1)->kind == T_COLON &&
                    peek_ahead(parser, 2)->kind == T_COLON) {
                    advance(parser);
                    advance(parser);
                    advance(parser);
                    if (at(parser, T_IDENT)) advance(parser);
                    continue;
                }
                if (strcmp(name, "noreturn") == 0 || strcmp(name, "__noreturn__") == 0 ||
                    strcmp(name, "_Noreturn") == 0 || strcmp(name, "___Noreturn__") == 0) {
                    if (storage != NULL) {
                        storage->is_noreturn = 1;
                        storage->noreturn_offset = offset;
                    } else {
                        diag_error(parser->diagnostics, "ddc.sema.invalid-noreturn", offset,
                                   "'noreturn' applies only to a function declaration");
                    }
                    if (peek_ahead(parser, 1)->kind == T_LPAREN) {
                        diag_error(parser->diagnostics, "ddc.sema.invalid-noreturn", offset,
                                   "'noreturn' does not accept attribute arguments");
                    }
                } else if (strcmp(name, "maybe_unused") == 0) {
                    if (storage != NULL) storage->is_maybe_unused = 1;
                } else if (strcmp(name, "deprecated") != 0 && strcmp(name, "fallthrough") != 0 &&
                           strcmp(name, "nodiscard") != 0 && strcmp(name, "unsequenced") != 0 &&
                           strcmp(name, "reproducible") != 0) {
                    diag_warning(parser->diagnostics, "ddc.sema.unknown-attribute", "attributes",
                                 offset, "unknown attribute '%s' ignored", name);
                }
            }
            advance(parser);
        }
    }
}

static Type *parse_declspec(Parser *parser, Storage *storage) {
    int void_count = 0;
    int bool_count = 0;
    int char_count = 0;
    int short_count = 0;
    int int_count = 0;
    int long_count = 0;
    int float_count = 0;
    int double_count = 0;
    int signed_count = 0;
    int unsigned_count = 0;
    int is_const = 0;
    int is_volatile = 0;
    Type *named = NULL;
    int start_offset = peek(parser)->offset;
    int saw_any = 0;

    for (;;) {
        TokenKind kind = current_kind(parser);
        if (at_attribute_start(parser)) {
            parse_attribute_specifiers(parser, saw_any ? NULL : storage);
            saw_any = 1;
            continue;
        }
        if (kind == T_IDENT && strcmp(peek(parser)->text, "_Noreturn") == 0) {
            if (storage != NULL) {
                storage->is_noreturn = 1;
                storage->noreturn_offset = peek(parser)->offset;
            } else {
                diag_error(parser->diagnostics, "ddc.sema.invalid-noreturn", peek(parser)->offset,
                           "'_Noreturn' applies only to a function declaration");
            }
            advance(parser);
            saw_any = 1;
            continue;
        }
        if (kind == T_KW_TYPEDEF || kind == T_KW_STATIC || kind == T_KW_EXTERN ||
            kind == T_KW_AUTO || kind == T_KW_REGISTER || kind == T_KW_INLINE ||
            kind == T_KW_CONSTEXPR) {
            if (storage == NULL) {
                diag_error(parser->diagnostics, "ddc.sema.unexpected-storage-class",
                           peek(parser)->offset, "storage class is not allowed here");
            } else if (kind == T_KW_TYPEDEF) {
                storage->is_typedef = 1;
            } else if (kind == T_KW_STATIC) {
                storage->is_static = 1;
            } else if (kind == T_KW_EXTERN) {
                storage->is_extern = 1;
            } else if (kind == T_KW_INLINE) {
                storage->is_inline = 1;
            } else if (kind == T_KW_CONSTEXPR) {
                /* A constexpr object is a named constant: const, and required
                   to have a constant initialiser. */
                storage->is_constexpr = 1;
                is_const = 1;
            } else if (kind == T_KW_AUTO) {
                storage->is_auto = 1;
            }
            advance(parser);
            saw_any = 1;
            continue;
        }
        if (kind == T_KW_CONST) { is_const = 1; advance(parser); saw_any = 1; continue; }
        if (kind == T_KW_VOLATILE) { is_volatile = 1; advance(parser); saw_any = 1; continue; }
        if (kind == T_KW_RESTRICT) { advance(parser); saw_any = 1; continue; }
        if (kind == T_KW_THREAD_LOCAL) {
            diag_error(parser->diagnostics, "ddc.limit.thread-local", peek(parser)->offset,
                       "thread-local storage is not supported yet");
            advance(parser);
            saw_any = 1;
            continue;
        }
        if (kind == T_KW_ALIGNAS) {
            parse_alignment_specifier(parser, storage);
            saw_any = 1;
            continue;
        }

        if (kind == T_KW_TYPEOF || kind == T_KW_TYPEOF_UNQUAL) {
            int unqualified = kind == T_KW_TYPEOF_UNQUAL;
            Type *result;
            if (named != NULL) break;
            advance(parser);
            expect(parser, T_LPAREN);
            if (is_typename(parser, 0)) {
                result = parse_type_name(parser);
            } else {
                /* The operand is unevaluated: the AST is built to resolve its
                   type and then discarded, so no code is generated for it. */
                Node *operand = parse_expression(parser);
                result = operand != NULL ? operand->type : type_int();
            }
            expect(parser, T_RPAREN);
            if (result == NULL) result = type_int();
            if (unqualified && (result->is_const || result->is_volatile)) {
                result = type_clone(parser->arena, result);
                result->is_const = 0;
                result->is_volatile = 0;
            }
            named = result;
            saw_any = 1;
            continue;
        }
        if (kind == T_KW_STRUCT || kind == T_KW_UNION) {
            if (named != NULL) break;
            named = parse_struct_or_union(parser, kind == T_KW_STRUCT ? TY_STRUCT : TY_UNION);
            saw_any = 1;
            continue;
        }
        if (kind == T_KW_ENUM) {
            if (named != NULL) break;
            named = parse_enum(parser);
            saw_any = 1;
            continue;
        }
        if (kind == T_IDENT) {
            VarScope *entry;
            if (named != NULL || void_count || bool_count || char_count || short_count ||
                int_count || long_count || float_count || double_count || signed_count ||
                unsigned_count) {
                break;
            }
            entry = scope_lookup(parser, peek(parser)->text);
            if (entry == NULL || entry->type_def == NULL) break;
            named = entry->type_def;
            advance(parser);
            saw_any = 1;
            continue;
        }

        switch (kind) {
        case T_KW_VOID: void_count += 1; break;
        case T_KW_BOOL: bool_count += 1; break;
        case T_KW_CHAR: char_count += 1; break;
        case T_KW_SHORT: short_count += 1; break;
        case T_KW_INT: int_count += 1; break;
        case T_KW_LONG: long_count += 1; break;
        case T_KW_FLOAT: float_count += 1; break;
        case T_KW_DOUBLE: double_count += 1; break;
        case T_KW_SIGNED: signed_count += 1; break;
        case T_KW_UNSIGNED: unsigned_count += 1; break;
        default: goto done;
        }
        advance(parser);
        saw_any = 1;
    }

done:
    if (!saw_any) {
        diag_error(parser->diagnostics, "ddc.parse.expected-type-specifier", start_offset,
                   "expected a type specifier");
        return type_int();
    }

    /* C23 `auto x = expr;`. Reported as a distinct type so the declaration
       parser knows to take the type from the initialiser instead. */
    if (storage != NULL && storage->is_auto && named == NULL && parser->options.standard >= LANG_C23 &&
        !void_count && !bool_count && !char_count && !short_count && !int_count && !long_count &&
        !float_count && !double_count && !signed_count && !unsigned_count) {
        return type_auto();
    }

    if (named != NULL) {
        if (is_const || is_volatile) {
            Type *qualified = type_clone(parser->arena, named);
            qualified->is_const = (unsigned char)is_const;
            qualified->is_volatile = (unsigned char)is_volatile;
            return qualified;
        }
        return named;
    }

    {
        Type *result = NULL;
        if (void_count) {
            result = type_void();
        } else if (bool_count) {
            result = type_bool();
        } else if (float_count) {
            result = type_float();
        } else if (double_count) {
            result = type_double();
        } else if (char_count) {
            result = unsigned_count ? type_uchar() : (signed_count ? type_schar() : type_char());
        } else if (short_count) {
            result = unsigned_count ? type_ushort() : type_short();
        } else if (long_count >= 2) {
            result = unsigned_count ? type_ullong() : type_llong();
        } else if (long_count == 1) {
            result = unsigned_count ? type_ulong() : type_long();
        } else {
            result = unsigned_count ? type_uint() : type_int();
        }
        if (is_const || is_volatile) {
            Type *qualified = type_clone(parser->arena, result);
            qualified->is_const = (unsigned char)is_const;
            qualified->is_volatile = (unsigned char)is_volatile;
            return qualified;
        }
        return result;
    }
}

static Type *parse_pointers(Parser *parser, Type *base) {
    while (accept(parser, T_STAR)) {
        base = type_pointer_to(parser->arena, base);
        while (at(parser, T_KW_CONST) || at(parser, T_KW_VOLATILE) || at(parser, T_KW_RESTRICT)) {
            if (at(parser, T_KW_CONST)) base->is_const = 1;
            advance(parser);
        }
        if (at_attribute_start(parser)) parse_attribute_specifiers(parser, NULL);
    }
    return base;
}

static Type *parse_function_params(Parser *parser, Type *return_type) {
    Type *function = type_function(parser->arena, return_type);
    Param *tail = NULL;

    if (at(parser, T_KW_VOID) && peek_ahead(parser, 1)->kind == T_RPAREN) {
        advance(parser);
        advance(parser);
        function->has_prototype = 1;
        return function;
    }
    if (accept(parser, T_RPAREN)) {
        function->has_prototype = 0;
        return function;
    }

    function->has_prototype = 1;
    for (;;) {
        Storage storage;
        Type *base;
        const char *name = NULL;
        int name_offset = peek(parser)->offset;
        Type *param_type;
        Param *param;

        if (accept(parser, T_ELLIPSIS)) {
            function->is_variadic = 1;
            break;
        }
        memset(&storage, 0, sizeof(storage));
        base = parse_declspec(parser, &storage);
        param_type = parse_declarator(parser, base, &name, &name_offset, &storage);
        if (storage.is_noreturn) {
            diag_error(parser->diagnostics, "ddc.sema.invalid-noreturn", storage.noreturn_offset,
                       "'noreturn' cannot be applied to a parameter");
        }
        if (storage.alignment != 0) {
            diag_error(parser->diagnostics, "ddc.sema.unexpected-alignas", name_offset,
                       "'alignas' cannot be applied to a parameter");
        }
        if (param_type->kind == TY_ARRAY) {
            param_type = type_pointer_to(parser->arena, param_type->base);
        } else if (param_type->kind == TY_FUNC) {
            param_type = type_pointer_to(parser->arena, param_type);
        }
        param = (Param *)arena_alloc(parser->arena, sizeof(Param));
        param->type = param_type;
        param->name = name;
        param->offset = name_offset;
        param->is_maybe_unused = storage.is_maybe_unused;
        if (tail == NULL) {
            function->params = param;
        } else {
            tail->next = param;
        }
        tail = param;
        function->param_count += 1;
        if (!accept(parser, T_COMMA)) break;
    }
    expect(parser, T_RPAREN);
    return function;
}

static Type *parse_type_suffix(Parser *parser, Type *base) {
    if (accept(parser, T_LPAREN)) {
        Type *function = parse_function_params(parser, base);
        if (at_attribute_start(parser)) parse_attribute_specifiers(parser, NULL);
        return function;
    }
    if (accept(parser, T_LBRACKET)) {
        long long length = -1;
        if (!at(parser, T_RBRACKET)) length = parse_const_expression(parser);
        expect(parser, T_RBRACKET);
        if (at_attribute_start(parser)) parse_attribute_specifiers(parser, NULL);
        base = parse_type_suffix(parser, base);
        return type_array_of(parser->arena, base, length);
    }
    return base;
}

static Type placeholder_type;

static Type *parse_declarator(Parser *parser, Type *base, const char **name, int *name_offset,
                              Storage *attributes) {
    base = parse_pointers(parser, base);

    if (at(parser, T_LPAREN)) {
        int start = parser->pos;
        int after_inner;
        advance(parser);
        placeholder_type.kind = TY_INT;
        placeholder_type.size = 4;
        placeholder_type.align = 4;
        parse_declarator(parser, &placeholder_type, name, name_offset, attributes);
        expect(parser, T_RPAREN);
        base = parse_type_suffix(parser, base);
        after_inner = parser->pos;
        parser->pos = start + 1;
        base = parse_declarator(parser, base, name, name_offset, attributes);
        parser->pos = after_inner;
        return base;
    }

    if (at(parser, T_IDENT)) {
        Token *token = advance(parser);
        *name = token->text;
        *name_offset = token->offset;
        if (at_attribute_start(parser)) parse_attribute_specifiers(parser, attributes);
    }
    return parse_type_suffix(parser, base);
}

static Type *parse_abstract_declarator(Parser *parser, Type *base) {
    const char *name = NULL;
    int offset = 0;
    return parse_declarator(parser, base, &name, &offset, NULL);
}

static Type *parse_type_name(Parser *parser) {
    Storage storage;
    Type *base;
    memset(&storage, 0, sizeof(storage));
    base = parse_declspec(parser, &storage);
    if (storage.is_noreturn) {
        diag_error(parser->diagnostics, "ddc.sema.invalid-noreturn", storage.noreturn_offset,
                   "'noreturn' is not a type property");
    }
    return parse_abstract_declarator(parser, base);
}

/* ------------------------------------------------------------ initialisers */

static void append_init(InitElem **head, InitElem **tail, InitElem *element) {
    if (*tail == NULL) {
        *head = element;
    } else {
        (*tail)->next = element;
    }
    *tail = element;
}

static InitElem *new_init(Parser *parser, int offset, Type *type, Node *expr) {
    InitElem *element = (InitElem *)arena_alloc(parser->arena, sizeof(InitElem));
    element->offset = offset;
    element->type = type;
    element->expr = expr;
    return element;
}

/* Resolves a designator chain such as `.member`, `[3]`, `.a.b` or `[2].x`.
   `type`/`base_offset` describe the aggregate being initialised. On success the
   innermost target is written to `out_type`/`out_offset`, and the position
   consumed at this level to `out_index` or `out_member`, so the caller can
   continue with the element after it. Returns 0 when no designator is present
   and -1 after reporting an error. */
static int parse_designator_chain(Parser *parser, Type *type, int base_offset, Type **out_type,
                                  int *out_offset, int *out_index, Member **out_member) {
    Type *current = type;
    int offset = base_offset;
    int first = 1;

    if (!at(parser, T_DOT) && !at(parser, T_LBRACKET)) return 0;

    while (at(parser, T_DOT) || at(parser, T_LBRACKET)) {
        int designator_offset = peek(parser)->offset;
        if (at(parser, T_DOT)) {
            Token *name_token;
            Member *member;
            advance(parser);
            if (!at(parser, T_IDENT)) {
                diag_error(parser->diagnostics, "ddc.parse.expected-token", designator_offset,
                           "expected a member name after '.' in an initialiser");
                return -1;
            }
            name_token = advance(parser);
            if (current == NULL || !type_is_record(current)) {
                diag_error(parser->diagnostics, "ddc.sema.designator-kind", designator_offset,
                           "member designator '.%s' requires a struct or union",
                           name_token->text != NULL ? name_token->text : "?");
                return -1;
            }
            member = type_find_member(current, name_token->text);
            if (member == NULL) {
                diag_error(parser->diagnostics, "ddc.type.unknown-member", designator_offset,
                           "no member named '%s' in '%s'",
                           name_token->text != NULL ? name_token->text : "?",
                           describe(parser, current));
                return -1;
            }
            offset += member->offset;
            current = member->type;
            if (first) *out_member = member;
        } else {
            long long value;
            advance(parser);
            value = parse_const_expression(parser);
            expect(parser, T_RBRACKET);
            if (current == NULL || current->kind != TY_ARRAY) {
                diag_error(parser->diagnostics, "ddc.sema.designator-kind", designator_offset,
                           "array designator requires an array type");
                return -1;
            }
            if (value < 0) {
                diag_error(parser->diagnostics, "ddc.sema.designator-range", designator_offset,
                           "array designator is negative");
                return -1;
            }
            if (current->length >= 0 && value >= current->length) {
                diag_error(parser->diagnostics, "ddc.sema.designator-range", designator_offset,
                           "array designator %lld is past the end of the array", value);
                return -1;
            }
            offset += (int)value * (current->base != NULL ? current->base->size : 1);
            current = current->base;
            if (first) *out_index = (int)value;
        }
        first = 0;
    }

    *out_type = current;
    *out_offset = offset;
    return 1;
}

/* Parses one initialiser and appends flattened stores at absolute byte offsets. */
static void parse_initializer(Parser *parser, Type *type, int base_offset, InitElem **head,
                              InitElem **tail) {
    int from_string = type->kind == TY_ARRAY && type->base != NULL &&
                      (at(parser, T_STR_LIT) ||
                       (at(parser, T_LBRACE) && peek_ahead(parser, 1)->kind == T_STR_LIT &&
                        peek_ahead(parser, 2)->kind == T_RBRACE));
    if (from_string) {
        /* The array takes the literal's bytes only when its elements are the
           literal's code units: `char[]` from "..." or `unsigned short[]`
           from u"...". */
        Token *literal = at(parser, T_LBRACE) ? peek_ahead(parser, 1) : peek(parser);
        from_string = type->base->size == lex_prefix_width(literal->prefix);
    }
    if (from_string) {
        int braced = at(parser, T_LBRACE);
        Token *token;
        InitElem *element;
        int unit;
        if (braced) advance(parser);
        token = advance(parser);
        unit = lex_prefix_width(token->prefix);
        if (braced) expect(parser, T_RBRACE);
        element = new_init(parser, base_offset, type, NULL);
        element->raw = token->string_data;
        element->raw_length = token->string_length + unit;
        if (type->length < 0) {
            type->length = token->string_length / unit + 1;
            type->size = (int)type->length * unit;
            type->is_complete = 1;
        }
        if (element->raw_length > type->size) element->raw_length = type->size;
        append_init(head, tail, element);
        return;
    }

    if (at(parser, T_LBRACE)) {
        int index = 0;
        advance(parser);
        /* C23 empty initializer. Aggregates are already zeroed (memset for
           memory locals, a zeroed arena image for globals), but a scalar kept
           in a register has no store unless one is made here. */
        if (at(parser, T_RBRACE)) {
            advance(parser);
            if (!type_is_record(type) && type->kind != TY_ARRAY) {
                Node *zero = new_number(parser, 0, type_int(), base_offset);
                append_init(head, tail, new_init(parser, base_offset, type,
                                                 convert_to(parser, zero, type)));
            }
            if (type->kind == TY_ARRAY && type->length < 0) {
                type->length = 0;
                type->size = 0;
                type->is_complete = 1;
            }
            return;
        }
        if (type->kind == TY_ARRAY) {
            int element_size = type->base != NULL ? type->base->size : 1;
            int highest = 0;
            while (!at(parser, T_RBRACE) && !at(parser, T_EOF)) {
                Type *target = NULL;
                int target_offset = 0;
                Member *ignored = NULL;
                int designated = parse_designator_chain(parser, type, base_offset, &target,
                                                        &target_offset, &index, &ignored);
                if (designated < 0) break;
                if (designated > 0) {
                    expect(parser, T_ASSIGN);
                    parse_initializer(parser, target, target_offset, head, tail);
                } else {
                    if (type->length >= 0 && index >= type->length) {
                        diag_error(parser->diagnostics, "ddc.sema.excess-initialisers",
                                   peek(parser)->offset, "too many initialisers for array");
                        break;
                    }
                    parse_initializer(parser, type->base, base_offset + index * element_size, head,
                                      tail);
                }
                index += 1;
                if (index > highest) highest = index;
                if (!accept(parser, T_COMMA)) break;
            }
            while (!at(parser, T_RBRACE) && !at(parser, T_EOF)) advance(parser);
            expect(parser, T_RBRACE);
            if (type->length < 0) {
                /* A designator may set an index beyond the last one written in
                   order, so the length is the highest position reached. */
                type->length = highest;
                type->size = element_size * highest;
                type->is_complete = 1;
            }
        } else if (type_is_record(type)) {
            Member *member = type->members;
            while (!at(parser, T_RBRACE) && !at(parser, T_EOF)) {
                Type *target = NULL;
                int target_offset = 0;
                int ignored_index = 0;
                Member *designated_member = NULL;
                int designated = parse_designator_chain(parser, type, base_offset, &target,
                                                        &target_offset, &ignored_index,
                                                        &designated_member);
                if (designated < 0) break;
                if (designated > 0) {
                    expect(parser, T_ASSIGN);
                    parse_initializer(parser, target, target_offset, head, tail);
                    member = designated_member != NULL ? designated_member->next : NULL;
                } else {
                    if (member == NULL) break;
                    parse_initializer(parser, member->type, base_offset + member->offset, head,
                                      tail);
                    member = type->kind == TY_UNION ? NULL : member->next;
                }
                if (!accept(parser, T_COMMA)) break;
            }
            while (!at(parser, T_RBRACE) && !at(parser, T_EOF)) advance(parser);
            expect(parser, T_RBRACE);
        } else {
            /* A scalar wrapped in braces, as in `int x = {1};`. */
            parse_initializer(parser, type, base_offset, head, tail);
            accept(parser, T_COMMA);
            expect(parser, T_RBRACE);
        }
        return;
    }

    {
        Node *value = parse_assignment(parser);
        InitElem *element;
        value = decay(parser, value);
        value = convert_to(parser, value, type);
        element = new_init(parser, base_offset, type, value);
        append_init(head, tail, element);
    }
}

static void store_bytes(char *destination, int size, unsigned long long value) {
    int index;
    for (index = 0; index < size; index += 1) {
        destination[index] = (char)((value >> (index * 8)) & 0xff);
    }
}

/* Materialises the constant image of a global from its flattened initialiser. */
static void build_global_image(Parser *parser, Obj *object, InitElem *elements) {
    InitElem *element;
    int size = object->type->size;
    Relocation *reloc_tail = NULL;
    if (size <= 0) size = 1;
    object->init_bytes = (char *)arena_alloc(parser->arena, (size_t)size);
    object->init_size = size;

    for (element = elements; element != NULL; element = element->next) {
        if (element->offset < 0 || element->offset >= size) continue;
        if (element->raw != NULL) {
            int length = element->raw_length;
            if (element->offset + length > size) length = size - element->offset;
            if (length > 0) memcpy(object->init_bytes + element->offset, element->raw, (size_t)length);
            continue;
        }
        if (element->expr == NULL) continue;
        if (element->type != NULL && type_is_float(element->type)) {
            long long integral;
            double value = 0.0;
            Node *expr = element->expr;
            while (expr != NULL && expr->kind == ND_CAST) expr = expr->lhs;
            if (expr != NULL && expr->kind == ND_FNUM) {
                value = expr->float_value;
            } else if (eval_const(parser, element->expr, &integral)) {
                value = (double)integral;
            } else {
                diag_error(parser->diagnostics, "ddc.sema.non-constant-initialiser",
                           element->expr->offset, "initialiser element is not a constant");
                continue;
            }
            if (element->type->kind == TY_FLOAT) {
                float narrowed = (float)value;
                unsigned int bits;
                memcpy(&bits, &narrowed, sizeof(bits));
                store_bytes(object->init_bytes + element->offset, 4, bits);
            } else {
                unsigned long long bits;
                memcpy(&bits, &value, sizeof(bits));
                store_bytes(object->init_bytes + element->offset, 8, bits);
            }
            continue;
        }
        {
            long long value;
            const char *symbol = NULL;
            long long addend = 0;
            if (eval_const(parser, element->expr, &value)) {
                store_bytes(object->init_bytes + element->offset, element->type->size,
                            (unsigned long long)value);
            } else if (eval_const_addr(parser, element->expr, &symbol, &addend)) {
                Relocation *relocation =
                    (Relocation *)arena_alloc(parser->arena, sizeof(Relocation));
                relocation->offset = element->offset;
                relocation->symbol = symbol;
                relocation->addend = addend;
                if (reloc_tail == NULL) {
                    object->relocations = relocation;
                } else {
                    reloc_tail->next = relocation;
                }
                reloc_tail = relocation;
            } else {
                diag_error(parser->diagnostics, "ddc.sema.non-constant-initialiser",
                           element->expr->offset, "initialiser element is not a constant");
            }
        }
    }
}

/* ------------------------------------------------------------- expressions */

static Node *parse_primary(Parser *parser) {
    Token *token = peek(parser);

    if (accept(parser, T_LPAREN)) {
        Node *inner = parse_expression(parser);
        expect(parser, T_RPAREN);
        return inner;
    }
    if (at(parser, T_INT_LIT)) {
        Type *type;
        advance(parser);
        if (token->width == LIT_LLONG) {
            type = token->is_unsigned ? type_ullong() : type_llong();
        } else if (token->width == LIT_LONG) {
            type = token->is_unsigned ? type_ulong() : type_long();
        } else if (token->value > 0x7fffffffull || token->is_unsigned) {
            if (token->value > 0xffffffffull) {
                type = token->is_unsigned ? type_ullong() : type_llong();
            } else {
                type = token->is_unsigned ? type_uint() : type_llong();
            }
        } else {
            type = type_int();
        }
        return new_number(parser, (long long)token->value, type, token->offset);
    }
    if (at(parser, T_CHAR_LIT)) {
        advance(parser);
        /* An ordinary constant has type int; a prefixed one has the type of its
           code unit. */
        return new_number(parser, (long long)token->value,
                          token->prefix == LIT_PREFIX_NONE ? type_int()
                                                           : literal_unit_type(token->prefix),
                          token->offset);
    }
    if (at(parser, T_FLOAT_LIT)) {
        Node *node;
        advance(parser);
        node = new_node(parser, ND_FNUM, token->offset);
        node->float_value = token->real;
        node->type = token->is_float32 ? type_float() : type_double();
        return node;
    }
    if (at(parser, T_STR_LIT)) {
        Obj *object;
        Node *node;
        StrBuf buffer;
        int prefix = LIT_PREFIX_NONE;
        int width;
        int scan = parser->pos;
        /* Adjacent literals concatenate, and an unprefixed piece takes on the
           encoding of its neighbours (C23 6.4.5p2) — so the encoding has to be
           settled before any of the text is copied. */
        while (parser->tokens->tokens[scan].kind == T_STR_LIT) {
            Token *piece = &parser->tokens->tokens[scan];
            if (piece->prefix != LIT_PREFIX_NONE) {
                if (prefix != LIT_PREFIX_NONE && prefix != piece->prefix) {
                    diag_error(parser->diagnostics, "ddc.sema.mismatched-string-prefix",
                               piece->offset, "concatenating string literals of different kinds");
                } else {
                    prefix = piece->prefix;
                }
            }
            scan += 1;
        }
        width = lex_prefix_width(prefix);
        sb_init(&buffer);
        while (at(parser, T_STR_LIT)) {
            Token *piece = advance(parser);
            if (lex_prefix_width(piece->prefix) == width) {
                sb_addn(&buffer, piece->string_data, (size_t)piece->string_length);
            } else if (!lex_widen_literal(piece->string_data, piece->string_length, width,
                                          &buffer)) {
                diag_error(parser->diagnostics, "ddc.lex.invalid-utf8", piece->offset,
                           "this literal is not valid UTF-8, so it has no wide form");
            }
        }
        object = new_string_literal(parser, buffer.data != NULL ? buffer.data : "",
                                    (int)buffer.count, prefix, token->offset);
        sb_free(&buffer);
        node = new_node(parser, ND_VAR, token->offset);
        node->var = object;
        node->type = object->type;
        return node;
    }
    if (at(parser, T_KW_GENERIC)) {
        /* _Generic selects one association at compile time. Only the selected
           expression contributes to the result; the others are parsed to keep
           the token stream aligned and then discarded. */
        int offset = token->offset;
        Type *controlling;
        Node *selected = NULL;
        Node *fallback = NULL;
        int matched = 0;
        int saw_default = 0;
        advance(parser);
        expect(parser, T_LPAREN);
        {
            Node *controlling_expr = decay(parser, parse_assignment(parser));
            controlling = controlling_expr != NULL && controlling_expr->type != NULL
                              ? controlling_expr->type
                              : type_int();
            /* The controlling expression is unevaluated, and its type is used
               after lvalue conversion, which drops qualifiers. */
            if (controlling->is_const || controlling->is_volatile) {
                controlling = type_clone(parser->arena, controlling);
                controlling->is_const = 0;
                controlling->is_volatile = 0;
            }
        }
        expect(parser, T_COMMA);
        while (!at(parser, T_RPAREN) && !at(parser, T_EOF)) {
            if (at(parser, T_KW_DEFAULT)) {
                advance(parser);
                expect(parser, T_COLON);
                if (saw_default) {
                    diag_error(parser->diagnostics, "ddc.sema.generic-duplicate-default", offset,
                               "'_Generic' has more than one default association");
                }
                saw_default = 1;
                fallback = parse_assignment(parser);
            } else {
                Type *association = parse_type_name(parser);
                Node *value;
                expect(parser, T_COLON);
                value = parse_assignment(parser);
                if (association != NULL && type_equal(association, controlling)) {
                    if (matched) {
                        diag_error(parser->diagnostics, "ddc.sema.generic-duplicate-type", offset,
                                   "'_Generic' has more than one association for '%s'",
                                   describe(parser, controlling));
                    }
                    matched = 1;
                    selected = value;
                }
            }
            if (!accept(parser, T_COMMA)) break;
        }
        expect(parser, T_RPAREN);
        if (selected == NULL) selected = fallback;
        if (selected == NULL) {
            diag_error(parser->diagnostics, "ddc.sema.generic-no-match", offset,
                       "no '_Generic' association matches type '%s'", describe(parser, controlling));
            return new_number(parser, 0, type_int(), offset);
        }
        return selected;
    }
    if (at(parser, T_KW_NULLPTR)) {
        /* A null pointer constant. ddc gives it type `void *` rather than a
           distinct nullptr_t: without _Generic nothing can observe the
           difference, and every conversion and comparison behaves the same. */
        Node *node = new_number(parser, 0, type_pointer_to(parser->arena, type_void()),
                                token->offset);
        advance(parser);
        return node;
    }
    if (at(parser, T_KW_TRUE) || at(parser, T_KW_FALSE)) {
        long long value = at(parser, T_KW_TRUE) ? 1 : 0;
        advance(parser);
        return new_number(parser, value, type_bool(), token->offset);
    }
    if (at(parser, T_KW_ALIGNOF)) {
        int offset = token->offset;
        Type *type;
        advance(parser);
        expect(parser, T_LPAREN);
        type = parse_type_name(parser);
        expect(parser, T_RPAREN);
        return new_number(parser, type != NULL ? type->align : 1, type_ullong(), offset);
    }
    if (at(parser, T_KW_SIZEOF)) {
        int offset = token->offset;
        advance(parser);
        if (at(parser, T_LPAREN) && is_typename(parser, 1)) {
            Type *type;
            advance(parser);
            type = parse_type_name(parser);
            expect(parser, T_RPAREN);
            return new_number(parser, type->size, type_ullong(), offset);
        }
        {
            Node *operand = parse_unary(parser);
            long long size = operand != NULL && operand->type != NULL ? operand->type->size : 0;
            return new_number(parser, size, type_ullong(), offset);
        }
    }
    if (at(parser, T_IDENT)) {
        VarScope *entry = scope_lookup(parser, token->text);
        Node *node;
        /* C23 unreachable(). Provided by <stddef.h> as a macro elsewhere, but
           ddc has no preprocessor yet, so it is recognised directly when no
           declaration shadows it. */
        if (entry == NULL && parser->options.standard >= LANG_C23 &&
            strcmp(token->text, "unreachable") == 0 &&
            peek_ahead(parser, 1)->kind == T_LPAREN &&
            peek_ahead(parser, 2)->kind == T_RPAREN) {
            advance(parser);
            advance(parser);
            advance(parser);
            node = new_node(parser, ND_UNREACHABLE, token->offset);
            node->type = type_void();
            return node;
        }
        advance(parser);
        if (entry == NULL || entry->var == NULL) {
            if (at(parser, T_LPAREN)) {
                /* Implicit declaration: assume `int name()`. */
                Type *function = type_function(parser->arena, type_int());
                Obj *object = new_object(parser, OBJ_FUNCTION, token->text, function, token->offset);
                object->is_extern = 1;
                append_global(parser, object);
                scope_declare(parser, token->text)->var = object;
                diag_warning(parser->diagnostics, "ddc.sema.implicit-function-declaration",
                             "implicit-function-declaration", token->offset,
                             "implicit declaration of function '%s'", token->text);
                node = new_node(parser, ND_VAR, token->offset);
                node->var = object;
                node->type = function;
                return node;
            }
            diag_error(parser->diagnostics, "ddc.sema.undeclared-identifier", token->offset,
                       "undeclared identifier '%s'", token->text);
            return new_number(parser, 0, type_int(), token->offset);
        }
        if (entry->var->kind == OBJ_ENUM_CONST) {
            /* An enumeration constant has type int, unless the enumeration has
               a C23 fixed underlying type, in which case it has the enumerated
               type. A constexpr object keeps its declared type. */
            Type *constant_type = type_int();
            if (entry->var->is_constexpr) {
                constant_type = entry->var->type;
            } else if (entry->var->type != NULL && entry->var->type->has_fixed_underlying) {
                constant_type = entry->var->type;
            }
            return new_number(parser, entry->var->enum_value, constant_type, token->offset);
        }
        entry->var->is_referenced = 1;
        node = new_node(parser, ND_VAR, token->offset);
        node->var = entry->var;
        node->type = entry->var->type;
        return node;
    }

    diag_error(parser->diagnostics, "ddc.parse.unexpected-token-in-expression", token->offset,
               "unexpected '%s' in expression", token_kind_name(token->kind));
    advance(parser);
    return new_number(parser, 0, type_int(), token->offset);
}

static Node *parse_call(Parser *parser, Node *callee) {
    Node *node = new_node(parser, ND_CALL, callee->offset);
    Type *function_type = NULL;
    Node *args_tail = NULL;
    Param *param = NULL;
    int index = 0;

    callee = decay(parser, callee);
    if (callee->type != NULL && callee->type->kind == TY_PTR &&
        callee->type->base != NULL && callee->type->base->kind == TY_FUNC) {
        function_type = callee->type->base;
    } else {
        diag_error(parser->diagnostics, "ddc.type.not-callable", callee->offset,
                   "called object is not a function");
        function_type = type_function(parser->arena, type_int());
    }
    param = function_type->params;
    node->lhs = callee;
    node->type = function_type->base != NULL ? function_type->base : type_int();

    expect(parser, T_LPAREN);
    while (!at(parser, T_RPAREN) && !at(parser, T_EOF)) {
        Node *argument = parse_assignment(parser);
        argument = decay(parser, argument);
        if (param != NULL) {
            argument = convert_to(parser, argument, param->type);
            param = param->next;
        } else if (argument->type != NULL) {
            /* Default argument promotions for variadic and unprototyped calls. */
            if (argument->type->kind == TY_FLOAT) {
                argument = convert_to(parser, argument, type_double());
            } else if (type_is_integer(argument->type) && argument->type->size < 4) {
                argument = convert_to(parser, argument, type_int());
            }
        }
        argument->next = NULL;
        if (args_tail == NULL) {
            node->args = argument;
        } else {
            args_tail->next = argument;
        }
        args_tail = argument;
        index += 1;
        if (!accept(parser, T_COMMA)) break;
    }
    expect(parser, T_RPAREN);
    node->arg_count = index;
    if (function_type->has_prototype && !function_type->is_variadic &&
        index != function_type->param_count) {
        diag_error(parser->diagnostics, "ddc.type.argument-count", node->offset,
                   "function expects %d argument(s) but %d were given", function_type->param_count,
                   index);
    }
    return node;
}

/* Offers the other member operator, but only when the swap would resolve: a
   suggestion that does not compile is worse than no suggestion at all. */
static void suggest_member_operator(Parser *parser, Diagnostic *diagnostic, Type *record,
                                    const Token *operator_token, const Token *name_token,
                                    const char *replacement) {
    DiagFix *fix;
    if (diagnostic == NULL || record == NULL || !type_is_record(record)) return;
    if (name_token->text == NULL || !token_is_editable(operator_token)) return;
    if (type_find_member(record, name_token->text) == NULL) return;
    fix = diag_fix(parser->diagnostics, diagnostic, "use '%s' to reach the member", replacement);
    diag_fix_replace(
        parser->diagnostics, fix,
        diag_span(operator_token->offset, operator_token->offset + operator_token->length),
        replacement);
}

static Node *parse_member_access(Parser *parser, Node *base, int through_pointer) {
    Token *name_token;
    Token *operator_token = peek(parser);
    Member *member;
    Node *node;
    Diagnostic *diagnostic;
    int offset = operator_token->offset;
    advance(parser); /* '.' or '->' */
    name_token = expect(parser, T_IDENT);

    if (through_pointer) {
        base = decay(parser, base);
        if (base->type == NULL || base->type->kind != TY_PTR) {
            diagnostic =
                diag_report(parser->diagnostics, DIAG_ERROR, "ddc.type.arrow-on-non-pointer", NULL,
                            diag_point(offset), "'->' applied to a non-pointer");
            suggest_member_operator(parser, diagnostic, base->type, operator_token, name_token,
                                    ".");
            return new_number(parser, 0, type_int(), offset);
        }
        node = new_unary(parser, ND_DEREF, base, offset);
        node->type = base->type->base;
        base = node;
    }
    if (base->type == NULL || !type_is_record(base->type)) {
        diagnostic = diag_report(parser->diagnostics, DIAG_ERROR, "ddc.type.member-on-non-record",
                                 NULL, diag_point(offset), "member access on non-struct type '%s'",
                                 describe(parser, base != NULL ? base->type : NULL));
        if (!through_pointer && base->type != NULL && base->type->kind == TY_PTR) {
            suggest_member_operator(parser, diagnostic, base->type->base, operator_token,
                                    name_token, "->");
        }
        return new_number(parser, 0, type_int(), offset);
    }
    member = type_find_member(base->type, name_token->text != NULL ? name_token->text : "");
    if (member == NULL) {
        diag_error(parser->diagnostics, "ddc.type.unknown-member", name_token->offset,
                   "no member named '%s' in '%s'",
                   name_token->text != NULL ? name_token->text : "?", describe(parser, base->type));
        return new_number(parser, 0, type_int(), offset);
    }
    node = new_node(parser, ND_MEMBER, offset);
    node->lhs = base;
    node->member = member;
    node->type = member->type;
    return node;
}

/* Applies postfix suffixes to an already-parsed primary expression. Compound
   literals reuse this so that `(struct P){1, 2}.x` works. */
static Node *parse_postfix_suffixes(Parser *parser, Node *node) {
    for (;;) {
        int offset = peek(parser)->offset;
        if (at(parser, T_LBRACKET)) {
            Node *index;
            Node *sum;
            advance(parser);
            index = parse_expression(parser);
            expect(parser, T_RBRACKET);
            sum = build_add(parser, node, index, offset);
            if (sum->type == NULL || sum->type->kind != TY_PTR) {
                diag_error(parser->diagnostics, "ddc.type.not-subscriptable", offset,
                           "subscripted value is not a pointer");
                node = new_number(parser, 0, type_int(), offset);
                continue;
            }
            node = new_unary(parser, ND_DEREF, sum, offset);
            node->type = sum->type->base;
            continue;
        }
        if (at(parser, T_LPAREN)) {
            node = parse_call(parser, node);
            continue;
        }
        if (at(parser, T_DOT)) {
            node = parse_member_access(parser, node, 0);
            continue;
        }
        if (at(parser, T_ARROW)) {
            node = parse_member_access(parser, node, 1);
            continue;
        }
        if (at(parser, T_INC) || at(parser, T_DEC)) {
            NodeKind kind = at(parser, T_INC) ? ND_POSTINC : ND_POSTDEC;
            Node *result;
            advance(parser);
            require_lvalue(parser, node, "'++'/'--'");
            result = new_unary(parser, kind, node, offset);
            result->type = node->type;
            result->int_value = 1;
            if (node->type != NULL && node->type->kind == TY_PTR && node->type->base != NULL) {
                result->int_value = node->type->base->size;
            }
            node = result;
            continue;
        }
        return node;
    }
}

static Node *parse_postfix(Parser *parser) {
    return parse_postfix_suffixes(parser, parse_primary(parser));
}

static Node *parse_unary(Parser *parser) {
    Token *token = peek(parser);
    int offset = token->offset;

    switch (token->kind) {
    case T_PLUS: {
        Node *operand;
        advance(parser);
        operand = decay(parser, parse_cast_expression(parser));
        if (operand->type != NULL && type_is_integer(operand->type)) {
            operand = convert_to(parser, operand, type_promote(operand->type));
        }
        return operand;
    }
    case T_MINUS: {
        Node *operand;
        Node *node;
        advance(parser);
        operand = decay(parser, parse_cast_expression(parser));
        if (operand->type == NULL || !type_is_arithmetic(operand->type)) {
            diag_error(parser->diagnostics, "ddc.type.invalid-negation", offset,
                       "unary '-' requires an arithmetic operand");
            return new_number(parser, 0, type_int(), offset);
        }
        operand = convert_to(parser, operand, type_promote(operand->type));
        node = new_unary(parser, ND_NEG, operand, offset);
        node->type = operand->type;
        return node;
    }
    case T_TILDE: {
        Node *operand;
        Node *node;
        advance(parser);
        operand = decay(parser, parse_cast_expression(parser));
        if (operand->type == NULL || !type_is_integer(operand->type)) {
            diag_error(parser->diagnostics, "ddc.type.invalid-bitnot", offset,
                       "'~' requires an integer operand");
            return new_number(parser, 0, type_int(), offset);
        }
        operand = convert_to(parser, operand, type_promote(operand->type));
        node = new_unary(parser, ND_BITNOT, operand, offset);
        node->type = operand->type;
        return node;
    }
    case T_BANG: {
        Node *node;
        advance(parser);
        node = new_unary(parser, ND_NOT, to_condition(parser, parse_cast_expression(parser)), offset);
        node->type = type_int();
        return node;
    }
    case T_AMP: {
        Node *operand;
        Node *node;
        advance(parser);
        operand = parse_cast_expression(parser);
        if (operand->kind == ND_VAR && operand->type != NULL && operand->type->kind == TY_FUNC) {
            return decay(parser, operand);
        }
        if (!is_lvalue(operand)) {
            diag_error(parser->diagnostics, "ddc.type.not-addressable", offset,
                       "cannot take the address of this expression");
            return new_number(parser, 0, type_int(), offset);
        }
        node = new_unary(parser, ND_ADDR, operand, offset);
        node->type = type_pointer_to(parser->arena, operand->type);
        return node;
    }
    case T_STAR: {
        Node *operand;
        Node *node;
        advance(parser);
        operand = decay(parser, parse_cast_expression(parser));
        if (operand->type == NULL || operand->type->kind != TY_PTR) {
            diag_error(parser->diagnostics, "ddc.type.not-dereferenceable", offset,
                       "cannot dereference a non-pointer");
            return new_number(parser, 0, type_int(), offset);
        }
        if (operand->type->base != NULL && operand->type->base->kind == TY_FUNC) return operand;
        node = new_unary(parser, ND_DEREF, operand, offset);
        node->type = operand->type->base;
        return node;
    }
    case T_INC:
    case T_DEC: {
        NodeKind operation = token->kind == T_INC ? ND_ADD : ND_SUB;
        Node *target;
        Node *node;
        long long delta = 1;
        advance(parser);
        target = parse_unary(parser);
        require_lvalue(parser, target, "'++'/'--'");
        if (target->type != NULL && target->type->kind == TY_PTR && target->type->base != NULL) {
            delta = target->type->base->size;
        }
        node = new_node(parser, ND_OP_ASSIGN, offset);
        node->op = operation;
        node->lhs = target;
        node->rhs = new_number(parser, delta, type_llong(), offset);
        node->type = target->type;
        node->arith_type = target->type;
        return node;
    }
    default: break;
    }
    return parse_postfix(parser);
}

static Node *parse_cast_expression(Parser *parser) {
    if (at(parser, T_LPAREN) && is_typename(parser, 1)) {
        int offset = peek(parser)->offset;
        Type *target;
        Node *operand;
        Node *node;
        advance(parser);
        target = parse_type_name(parser);
        expect(parser, T_RPAREN);
        if (at(parser, T_LBRACE)) {
            /* C99 compound literal: an unnamed object of the given type. At
               block scope it has automatic storage and is re-initialised each
               time it is evaluated; at file scope it is static. */
            InitElem *elements = NULL;
            InitElem *elements_tail = NULL;

            if (parser->current_function == NULL) {
                Obj *object = new_object(parser, OBJ_GLOBAL,
                                         unique_name(parser, "__ddc_compound"), target, offset);
                object->is_static = 1;
                object->is_definition = 1;
                append_global(parser, object);
                parse_initializer(parser, target, 0, &elements, &elements_tail);
                build_global_image(parser, object, elements);
                node = new_node(parser, ND_VAR, offset);
                node->var = object;
                node->type = object->type;
                return parse_postfix_suffixes(parser, node);
            }

            {
                Obj *object = new_local(parser, NULL, target, offset);
                object->is_definition = 1;
                object->is_compound_literal = 1;
                parse_initializer(parser, target, 0, &elements, &elements_tail);
                node = new_node(parser, ND_COMPOUND_LITERAL, offset);
                node->var = object;
                node->type = object->type;
                node->init_list = elements;
                node->has_initializer = 1;
                return parse_postfix_suffixes(parser, node);
            }
        }
        operand = decay(parser, parse_cast_expression(parser));
        node = new_node(parser, ND_CAST, offset);
        node->lhs = operand;
        node->type = target;
        return node;
    }
    return parse_unary(parser);
}

typedef struct {
    TokenKind token;
    NodeKind node;
    int precedence;
    unsigned char swap_operands;
} BinaryRule;

static const BinaryRule binary_rules[] = {
    {T_STAR, ND_MUL, 10, 0},    {T_SLASH, ND_DIV, 10, 0},   {T_PERCENT, ND_MOD, 10, 0},
    {T_PLUS, ND_ADD, 9, 0},     {T_MINUS, ND_SUB, 9, 0},    {T_SHL, ND_SHL, 8, 0},
    {T_SHR, ND_SHR, 8, 0},      {T_LT, ND_LT, 7, 0},        {T_LE, ND_LE, 7, 0},
    {T_GT, ND_LT, 7, 1},        {T_GE, ND_LE, 7, 1},        {T_EQ, ND_EQ, 6, 0},
    {T_NE, ND_NE, 6, 0},        {T_AMP, ND_BITAND, 5, 0},   {T_CARET, ND_BITXOR, 4, 0},
    {T_PIPE, ND_BITOR, 3, 0},   {T_ANDAND, ND_LOGAND, 2, 0}, {T_OROR, ND_LOGOR, 1, 0},
    {T_EOF, ND_NULL, 0, 0}};

static const BinaryRule *find_binary_rule(TokenKind kind) {
    int index;
    for (index = 0; binary_rules[index].token != T_EOF; index += 1) {
        if (binary_rules[index].token == kind) return &binary_rules[index];
    }
    return NULL;
}

static Node *parse_binary_expression(Parser *parser, int minimum_precedence) {
    Node *left = parse_cast_expression(parser);
    for (;;) {
        const BinaryRule *rule = find_binary_rule(current_kind(parser));
        int offset;
        Node *right;
        if (rule == NULL || rule->precedence < minimum_precedence) return left;
        offset = peek(parser)->offset;
        advance(parser);
        right = parse_binary_expression(parser, rule->precedence + 1);
        if (rule->node == ND_LOGAND || rule->node == ND_LOGOR) {
            Node *node = new_binary(parser, rule->node, to_condition(parser, left),
                                    to_condition(parser, right), offset);
            node->type = type_int();
            left = node;
            continue;
        }
        if (rule->swap_operands) {
            left = build_binary(parser, rule->node, right, left, offset);
        } else {
            left = build_binary(parser, rule->node, left, right, offset);
        }
    }
}

static Node *parse_conditional(Parser *parser) {
    Node *condition = parse_binary_expression(parser, 1);
    Node *node;
    int offset;
    if (!at(parser, T_QUESTION)) return condition;
    offset = peek(parser)->offset;
    advance(parser);
    node = new_node(parser, ND_COND, offset);
    node->cond = to_condition(parser, condition);
    node->then_arm = decay(parser, parse_expression(parser));
    expect(parser, T_COLON);
    node->else_arm = decay(parser, parse_conditional(parser));

    if (node->then_arm->type != NULL && node->else_arm->type != NULL) {
        if (node->then_arm->type->kind == TY_VOID || node->else_arm->type->kind == TY_VOID) {
            node->type = type_void();
        } else if (type_is_arithmetic(node->then_arm->type) &&
                   type_is_arithmetic(node->else_arm->type)) {
            Type *common = type_usual_arithmetic(node->then_arm->type, node->else_arm->type);
            node->then_arm = convert_to(parser, node->then_arm, common);
            node->else_arm = convert_to(parser, node->else_arm, common);
            node->type = common;
        } else {
            node->type = node->then_arm->type->kind == TY_PTR ? node->then_arm->type
                                                              : node->else_arm->type;
            node->then_arm = convert_to(parser, node->then_arm, node->type);
            node->else_arm = convert_to(parser, node->else_arm, node->type);
        }
    } else {
        node->type = type_int();
    }
    return node;
}

static NodeKind compound_operation(TokenKind kind) {
    switch (kind) {
    case T_PLUS_ASSIGN: return ND_ADD;
    case T_MINUS_ASSIGN: return ND_SUB;
    case T_STAR_ASSIGN: return ND_MUL;
    case T_SLASH_ASSIGN: return ND_DIV;
    case T_PERCENT_ASSIGN: return ND_MOD;
    case T_AMP_ASSIGN: return ND_BITAND;
    case T_PIPE_ASSIGN: return ND_BITOR;
    case T_CARET_ASSIGN: return ND_BITXOR;
    case T_SHL_ASSIGN: return ND_SHL;
    case T_SHR_ASSIGN: return ND_SHR;
    default: return ND_NULL;
    }
}

static Node *parse_assignment(Parser *parser) {
    Node *left = parse_conditional(parser);
    int offset = peek(parser)->offset;

    if (at(parser, T_ASSIGN)) {
        Node *node;
        Node *value;
        advance(parser);
        require_lvalue(parser, left, "assignment");
        value = decay(parser, parse_assignment(parser));
        if (left->type != NULL && type_is_record(left->type)) {
            node = new_binary(parser, ND_ASSIGN, left, value, offset);
            node->type = left->type;
            return node;
        }
        value = convert_to(parser, value, left->type);
        node = new_binary(parser, ND_ASSIGN, left, value, offset);
        node->type = left->type;
        return node;
    }

    {
        NodeKind operation = compound_operation(current_kind(parser));
        if (operation != ND_NULL) {
            Node *node;
            Node *value;
            advance(parser);
            require_lvalue(parser, left, "compound assignment");
            value = decay(parser, parse_assignment(parser));
            node = new_node(parser, ND_OP_ASSIGN, offset);
            node->op = operation;
            node->lhs = left;
            node->rhs = value;
            node->type = left->type;
            if (left->type != NULL && left->type->kind == TY_PTR) {
                node->arith_type = left->type;
            } else if (left->type != NULL && value->type != NULL &&
                       type_is_arithmetic(left->type) && type_is_arithmetic(value->type)) {
                node->arith_type = type_usual_arithmetic(left->type, value->type);
            } else {
                node->arith_type = left->type;
            }
            return node;
        }
    }
    return left;
}

static Node *parse_expression(Parser *parser) {
    Node *node = parse_assignment(parser);
    while (at(parser, T_COMMA)) {
        int offset = peek(parser)->offset;
        Node *right;
        advance(parser);
        right = parse_assignment(parser);
        node = new_binary(parser, ND_COMMA, node, right, offset);
        node->type = right->type;
    }
    return node;
}

/* -------------------------------------------------------------- statements */

/* Parses a declaration inside a function body and returns the statement list. */
/* C23 `constexpr` on an integer object makes it a named compile-time constant,
   usable anywhere a constant expression is required. Returns 1 when the
   declaration was consumed here. */
static int parse_constexpr_declaration(Parser *parser, Storage *storage, Type *type,
                                       const char *name, int name_offset) {
    Obj *constant;
    long long value = 0;
    if (!storage->is_constexpr || name == NULL) return 0;
    if (type == NULL || !type_is_integer(type)) return 0;
    if (!accept(parser, T_ASSIGN)) {
        diag_error(parser->diagnostics, "ddc.sema.constexpr-needs-initialiser", name_offset,
                   "'constexpr' requires an initialiser for '%s'", name);
        return 1;
    }
    value = parse_const_expression(parser);
    constant = new_object(parser, OBJ_ENUM_CONST, name, type, name_offset);
    constant->enum_value = value;
    constant->is_constexpr = 1;
    constant->is_definition = 1;
    scope_declare(parser, name)->var = constant;
    return 1;
}

static void check_noreturn_declaration(Parser *parser, Storage *storage, Type *type,
                                       const char *name) {
    if (storage->is_noreturn &&
        (name == NULL || type == NULL || type->kind != TY_FUNC || storage->is_typedef)) {
        diag_error(parser->diagnostics, "ddc.sema.invalid-noreturn", storage->noreturn_offset,
                   "'noreturn' applies only to a function, not an object or typedef");
    }
}

static Obj *declare_function(Parser *parser, const char *name, Type *type, int offset,
                              Storage *storage) {
    Obj *function;
    for (function = parser->globals_head; function != NULL; function = function->next) {
        if (function->kind == OBJ_FUNCTION && strcmp(function->name, name) == 0) break;
    }
    if (function == NULL) {
        function = new_object(parser, OBJ_FUNCTION, name, type, offset);
        append_global(parser, function);
    } else if (type->has_prototype) {
        function->type = type;
    }
    if (storage->is_noreturn) function->is_noreturn = 1;
    scope_declare(parser, name)->var = function;
    return function;
}

static Node *parse_local_declaration(Parser *parser) {
    Storage storage;
    Type *base;
    Node *head = NULL;
    Node *tail = NULL;
    memset(&storage, 0, sizeof(storage));
    base = parse_declspec(parser, &storage);

    if (accept(parser, T_SEMI)) {
        check_noreturn_declaration(parser, &storage, NULL, NULL);
        return NULL;
    }

    for (;;) {
        const char *name = NULL;
        int name_offset = peek(parser)->offset;
        Storage attributes;
        Type *type;
        int declared_align;
        memcpy(&attributes, &storage, sizeof(attributes));
        type = parse_declarator(parser, base, &name, &name_offset, &attributes);
        declared_align = checked_alignment(parser, type, &storage, name_offset);
        check_noreturn_declaration(parser, &attributes, type, name);

        if (parse_constexpr_declaration(parser, &storage, type, name, name_offset)) {
            if (!accept(parser, T_COMMA)) break;
            continue;
        }

        /* C23 `auto x = expr;`. The declared type is whatever the initialiser
           has, after array and function decay. */
        if (base->kind == TY_AUTO) {
            Obj *object;
            Node *declaration;
            Node *value;
            if (name == NULL) {
                diag_error(parser->diagnostics, "ddc.parse.missing-declarator-name", name_offset,
                           "declaration without a name");
                break;
            }
            if (type->kind != TY_AUTO) {
                diag_error(parser->diagnostics, "ddc.sema.auto-declarator", name_offset,
                           "'auto' cannot be combined with a declarator on '%s'", name);
            }
            if (!accept(parser, T_ASSIGN)) {
                diag_error(parser->diagnostics, "ddc.sema.auto-needs-initialiser", name_offset,
                           "'auto' requires an initialiser for '%s'", name);
                if (!accept(parser, T_COMMA)) break;
                continue;
            }
            value = decay(parser, parse_assignment(parser));
            type = value != NULL && value->type != NULL ? value->type : type_int();
            if (type->is_const || type->is_volatile) {
                type = type_clone(parser->arena, type);
                type->is_const = 0;
                type->is_volatile = 0;
            }
            if (scope_lookup_local(parser, name) != NULL) {
                diag_error(parser->diagnostics, "ddc.sema.redeclaration", name_offset,
                           "redeclaration of '%s'", name);
            }
            check_shadowing(parser, name, name_offset);
            object = new_local(parser, name, type, name_offset);
            object->is_definition = 1;
            object->is_maybe_unused = storage.is_maybe_unused;
            object->align = declared_align;
            declaration = new_node(parser, ND_VAR_DECL, name_offset);
            declaration->var = object;
            declaration->has_initializer = 1;
            declaration->init_list = new_init(parser, 0, type, convert_to(parser, value, type));
            /* new_local already declared the name; a second entry would make
               the scope report the same object twice. */
            if (tail == NULL) {
                head = declaration;
            } else {
                tail->next = declaration;
            }
            tail = declaration;
            if (!accept(parser, T_COMMA)) break;
            continue;
        }

        if (storage.is_typedef) {
            if (name != NULL) scope_declare(parser, name)->type_def = type;
            if (!accept(parser, T_COMMA)) break;
            continue;
        }
        if (name == NULL) {
            diag_error(parser->diagnostics, "ddc.parse.missing-declarator-name", name_offset,
                       "declaration without a name");
            if (!accept(parser, T_COMMA)) break;
            continue;
        }
        if (type->kind == TY_FUNC) {
            Obj *object = declare_function(parser, name, type, name_offset, &attributes);
            object->is_extern = 1;
            if (!accept(parser, T_COMMA)) break;
            continue;
        }

        if (storage.is_extern) {
            Obj *object = new_object(parser, OBJ_GLOBAL, name, type, name_offset);
            object->is_extern = 1;
            object->align = declared_align;
            append_global(parser, object);
            scope_declare(parser, name)->var = object;
            if (!accept(parser, T_COMMA)) break;
            continue;
        }

        if (storage.is_static) {
            Obj *object;
            char buffer[128];
            snprintf(buffer, sizeof(buffer), "__ddc_%s_%s_%d",
                     parser->current_function != NULL ? parser->current_function->name : "static",
                     name, parser->anonymous_counter);
            parser->anonymous_counter += 1;
            object = new_object(parser, OBJ_GLOBAL, arena_strdup(parser->arena, buffer), type,
                                name_offset);
            object->is_static = 1;
            object->is_definition = 1;
            object->align = declared_align;
            append_global(parser, object);
            scope_declare(parser, name)->var = object;
            if (accept(parser, T_ASSIGN)) {
                InitElem *elements = NULL;
                InitElem *elements_tail = NULL;
                parse_initializer(parser, type, 0, &elements, &elements_tail);
                build_global_image(parser, object, elements);
            } else {
                object->init_bytes = (char *)arena_alloc(parser->arena,
                                                         (size_t)(type->size > 0 ? type->size : 1));
                object->init_size = type->size > 0 ? type->size : 1;
            }
            if (!accept(parser, T_COMMA)) break;
            continue;
        }

        {
            Obj *object;
            Node *declaration;
            if (scope_lookup_local(parser, name) != NULL) {
                diag_error(parser->diagnostics, "ddc.sema.redeclaration", name_offset,
                           "redeclaration of '%s'", name);
            }
            check_shadowing(parser, name, name_offset);
            object = new_local(parser, name, type, name_offset);
            object->is_definition = 1;
            object->is_maybe_unused = storage.is_maybe_unused;
            object->align = declared_align;
            declaration = new_node(parser, ND_VAR_DECL, name_offset);
            declaration->var = object;
            if (accept(parser, T_ASSIGN)) {
                InitElem *elements_tail = NULL;
                declaration->has_initializer = 1;
                parse_initializer(parser, type, 0, &declaration->init_list, &elements_tail);
            }
            if (type->kind == TY_ARRAY && !type->is_complete) {
                diag_error(parser->diagnostics, "ddc.sema.array-unknown-size", name_offset,
                           "array '%s' has an unknown size", name);
            }
            if (tail == NULL) {
                head = declaration;
            } else {
                tail->next = declaration;
            }
            tail = declaration;
        }
        if (!accept(parser, T_COMMA)) break;
    }
    expect(parser, T_SEMI);
    return head;
}

/* static_assert(expr) or static_assert(expr, "message"). C23 makes the message
   optional; C11's _Static_assert always required it, but accepting both here
   costs nothing and the standard being targeted is checked by the caller. */
static void parse_static_assert(Parser *parser) {
    int offset = peek(parser)->offset;
    long long value = 0;
    const char *message = NULL;
    expect(parser, T_KW_STATIC_ASSERT);
    expect(parser, T_LPAREN);
    value = parse_const_expression(parser);
    if (accept(parser, T_COMMA)) {
        if (at(parser, T_STR_LIT)) {
            message = peek(parser)->string_data;
            advance(parser);
        } else {
            diag_error(parser->diagnostics, "ddc.parse.expected-token", peek(parser)->offset,
                       "expected a string literal in 'static_assert'");
        }
    }
    expect(parser, T_RPAREN);
    expect(parser, T_SEMI);
    if (value == 0) {
        if (message != NULL) {
            diag_error(parser->diagnostics, "ddc.sema.static-assert-failed", offset,
                       "static assertion failed: %s", message);
        } else {
            diag_error(parser->diagnostics, "ddc.sema.static-assert-failed", offset,
                       "static assertion failed");
        }
    }
}

static void collect_control_flow(Node *node, Arena *arena, ControlFlow *flow,
                                 FlowScope *scope, Node *deferred, Node *break_target,
                                 Node *continue_target, Node *switch_target) {
    for (; node != NULL; node = node->next) {
        FlowPoint *point = (FlowPoint *)arena_alloc(arena, sizeof(FlowPoint));
        FlowScope *inner = scope;
        Node *inner_deferred = deferred;
        Node *inner_break = break_target;
        Node *inner_continue = continue_target;
        Node *inner_switch = switch_target;
        InitElem *element;
        if (node->kind == ND_BLOCK) {
            inner = (FlowScope *)arena_alloc(arena, sizeof(FlowScope));
            inner->parent = scope;
            inner->node = node;
            inner->defers = NULL;
        }
        point->node = node;
        point->scope = inner;
        point->deferred = deferred;
        point->jump_target = NULL;
        point->order = flow->point_count++;
        point->next = flow->points;
        flow->points = point;
        if (node->kind == ND_DEFER) {
            FlowDefer *entry = (FlowDefer *)arena_alloc(arena, sizeof(FlowDefer));
            entry->node = node;
            entry->order = point->order;
            entry->index = flow->defer_count++;
            entry->next = inner->defers;
            inner->defers = entry;
            inner_deferred = node;
        }
        if (node->kind == ND_WHILE || node->kind == ND_DO || node->kind == ND_FOR) {
            inner_break = node;
            inner_continue = node;
        }
        if (node->kind == ND_SWITCH) {
            inner_break = node;
            inner_switch = node;
        }
        if (node->kind == ND_BREAK) point->jump_target = break_target;
        if (node->kind == ND_CONTINUE) point->jump_target = continue_target;
        if (node->kind == ND_CASE) point->jump_target = switch_target;
        collect_control_flow(node->lhs, arena, flow, inner, inner_deferred,
                             inner_break, inner_continue, inner_switch);
        collect_control_flow(node->rhs, arena, flow, inner, inner_deferred,
                             inner_break, inner_continue, inner_switch);
        collect_control_flow(node->cond, arena, flow, inner, inner_deferred,
                             inner_break, inner_continue, inner_switch);
        collect_control_flow(node->init, arena, flow, inner, inner_deferred,
                             inner_break, inner_continue, inner_switch);
        collect_control_flow(node->step, arena, flow, inner, inner_deferred,
                             inner_break, inner_continue, inner_switch);
        collect_control_flow(node->then_arm, arena, flow, inner, inner_deferred,
                             inner_break, inner_continue, inner_switch);
        collect_control_flow(node->else_arm, arena, flow, inner, inner_deferred,
                             inner_break, inner_continue, inner_switch);
        collect_control_flow(node->body, arena, flow, inner, inner_deferred,
                             inner_break, inner_continue, inner_switch);
        collect_control_flow(node->args, arena, flow, inner, inner_deferred,
                             inner_break, inner_continue, inner_switch);
        for (element = node->init_list; element != NULL; element = element->next) {
            collect_control_flow(element->expr, arena, flow, inner, inner_deferred,
                                 inner_break, inner_continue, inner_switch);
        }
    }
}

void parse_control_flow(Node *body, Arena *arena, ControlFlow *flow) {
    memset(flow, 0, sizeof(*flow));
    collect_control_flow(body, arena, flow, NULL, NULL, NULL, NULL, NULL);
}

FlowPoint *parse_flow_point(ControlFlow *flow, Node *node) {
    FlowPoint *point;
    for (point = flow->points; point != NULL; point = point->next) {
        if (point->node == node) return point;
    }
    return NULL;
}

FlowPoint *parse_flow_label(ControlFlow *flow, const char *name) {
    FlowPoint *point;
    for (point = flow->points; point != NULL; point = point->next) {
        if (point->node->kind == ND_LABEL && strcmp(point->node->label, name) == 0) return point;
    }
    return NULL;
}

static int flow_scope_contains(FlowScope *outer, FlowScope *inner) {
    for (; inner != NULL; inner = inner->parent) {
        if (inner == outer) return 1;
    }
    return 0;
}

static void check_defer_bypass(Parser *parser, FlowPoint *from, FlowPoint *to) {
    FlowScope *scope;
    for (scope = to->scope; scope != NULL; scope = scope->parent) {
        FlowDefer *entry;
        for (entry = scope->defers; entry != NULL; entry = entry->next) {
            if (entry->order < to->order &&
                (!flow_scope_contains(scope, from->scope) || from->order < entry->order)) {
                diag_error(parser->diagnostics, "ddc.sema.defer-bypass",
                           from->node->kind == ND_SWITCH ? to->node->offset : from->node->offset,
                           "jump bypasses a 'defer' statement in the destination scope");
                return;
            }
        }
    }
}

static void check_function_control_flow(Parser *parser, Node *body) {
    ControlFlow flow;
    FlowPoint *point;
    parse_control_flow(body, parser->arena, &flow);
    for (point = flow.points; point != NULL; point = point->next) {
        Node *node = point->node;
        FlowPoint *target = NULL;
        if (node->kind == ND_LABEL) {
            FlowPoint *other;
            for (other = point->next; other != NULL; other = other->next) {
                if (other->node->kind == ND_LABEL &&
                    strcmp(other->node->label, node->label) == 0) {
                    diag_error(parser->diagnostics, "ddc.sema.duplicate-label", node->offset,
                               "duplicate label '%s'", node->label);
                    break;
                }
            }
        } else if (node->kind == ND_GOTO) {
            target = parse_flow_label(&flow, node->label);
            if (target == NULL) {
                diag_error(parser->diagnostics, "ddc.sema.undefined-label", node->offset,
                           "use of undefined label '%s'", node->label);
            } else if (point->deferred != target->deferred) {
                diag_error(parser->diagnostics, "ddc.sema.defer-jump", node->offset,
                           "'goto' may not enter or leave a deferred body");
            } else {
                check_defer_bypass(parser, point, target);
            }
        } else if (node->kind == ND_CASE) {
            target = parse_flow_point(&flow, point->jump_target);
            if (target != NULL) {
                if (point->deferred != target->deferred) {
                    diag_error(parser->diagnostics, "ddc.sema.defer-jump", node->offset,
                               "switch dispatch may not enter a deferred body");
                } else {
                    check_defer_bypass(parser, target, point);
                }
            }
        } else if (point->deferred != NULL) {
            if (node->kind == ND_RETURN) {
                diag_error(parser->diagnostics, "ddc.sema.defer-jump", node->offset,
                           "'return' may not appear inside a deferred body");
            } else if (node->kind == ND_BREAK || node->kind == ND_CONTINUE) {
                target = parse_flow_point(&flow, point->jump_target);
                if (target == NULL || point->deferred != target->deferred) {
                    diag_error(parser->diagnostics, "ddc.sema.defer-jump", node->offset,
                               "'%s' may not leave a deferred body",
                               node->kind == ND_BREAK ? "break" : "continue");
                }
            }
        }
    }
}

static Node *parse_secondary_block(Parser *parser) {
    Node *statement = parse_statement(parser);
    Node *block;
    if (statement->kind == ND_BLOCK) return statement;
    block = new_node(parser, ND_BLOCK, statement->offset);
    block->body = statement;
    return block;
}

static Node *parse_compound_statement(Parser *parser) {
    Node *node = new_node(parser, ND_BLOCK, peek(parser)->offset);
    Node *tail = NULL;
    expect(parser, T_LBRACE);
    scope_enter(parser);
    while (!at(parser, T_RBRACE) && !at(parser, T_EOF)) {
        Node *statement;
        if (at(parser, T_KW_STATIC_ASSERT)) {
            parse_static_assert(parser);
            continue;
        }
        if (is_typename(parser, 0) && !(at(parser, T_IDENT) && peek_ahead(parser, 1)->kind == T_COLON)) {
            statement = parse_local_declaration(parser);
        } else {
            statement = parse_statement(parser);
        }
        while (statement != NULL) {
            Node *next = statement->next;
            statement->next = NULL;
            if (tail == NULL) {
                node->body = statement;
            } else {
                tail->next = statement;
            }
            tail = statement;
            statement = next;
        }
    }
    scope_leave(parser);
    expect(parser, T_RBRACE);
    return node;
}

static Node *parse_statement(Parser *parser) {
    Token *token = peek(parser);
    int offset = token->offset;

    /* A statement may carry attributes, as in [[fallthrough]];. */
    if (at_attribute_start(parser)) {
        parse_attribute_specifiers(parser, NULL);
        token = peek(parser);
        offset = token->offset;
        if (accept(parser, T_SEMI)) return new_node(parser, ND_BLOCK, offset);
    }

    switch (token->kind) {
    case T_LBRACE: return parse_compound_statement(parser);
    case T_KW_DEFER: {
        Node *node = new_node(parser, ND_DEFER, offset);
        advance(parser);
        node->body = parse_secondary_block(parser);
        return node;
    }
    case T_SEMI: {
        advance(parser);
        return new_node(parser, ND_BLOCK, offset);
    }
    case T_KW_IF: {
        Node *node = new_node(parser, ND_IF, offset);
        advance(parser);
        expect(parser, T_LPAREN);
        node->cond = to_condition(parser, parse_expression(parser));
        expect(parser, T_RPAREN);
        node->then_arm = parse_secondary_block(parser);
        if (accept(parser, T_KW_ELSE)) node->else_arm = parse_secondary_block(parser);
        return node;
    }
    case T_KW_WHILE: {
        Node *node = new_node(parser, ND_WHILE, offset);
        advance(parser);
        expect(parser, T_LPAREN);
        node->cond = to_condition(parser, parse_expression(parser));
        expect(parser, T_RPAREN);
        node->body = parse_secondary_block(parser);
        return node;
    }
    case T_KW_DO: {
        Node *node = new_node(parser, ND_DO, offset);
        advance(parser);
        node->body = parse_secondary_block(parser);
        expect(parser, T_KW_WHILE);
        expect(parser, T_LPAREN);
        node->cond = to_condition(parser, parse_expression(parser));
        expect(parser, T_RPAREN);
        expect(parser, T_SEMI);
        return node;
    }
    case T_KW_FOR: {
        Node *node = new_node(parser, ND_FOR, offset);
        advance(parser);
        expect(parser, T_LPAREN);
        scope_enter(parser);
        if (at(parser, T_SEMI)) {
            advance(parser);
        } else if (is_typename(parser, 0)) {
            node->init = parse_local_declaration(parser);
        } else {
            Node *expression = new_node(parser, ND_EXPR_STMT, peek(parser)->offset);
            expression->lhs = parse_expression(parser);
            expect(parser, T_SEMI);
            node->init = expression;
        }
        if (!at(parser, T_SEMI)) node->cond = to_condition(parser, parse_expression(parser));
        expect(parser, T_SEMI);
        if (!at(parser, T_RPAREN)) node->step = parse_expression(parser);
        expect(parser, T_RPAREN);
        node->body = parse_secondary_block(parser);
        scope_leave(parser);
        return node;
    }
    case T_KW_SWITCH: {
        Node *node = new_node(parser, ND_SWITCH, offset);
        Node *saved = parser->current_switch;
        advance(parser);
        expect(parser, T_LPAREN);
        node->cond = parse_expression(parser);
        if (node->cond->type != NULL && type_is_integer(node->cond->type)) {
            node->cond = convert_to(parser, node->cond, type_promote(node->cond->type));
        } else {
            diag_error(parser->diagnostics, "ddc.type.invalid-switch-condition", offset,
                       "switch requires an integer condition");
        }
        expect(parser, T_RPAREN);
        parser->current_switch = node;
        node->body = parse_secondary_block(parser);
        parser->current_switch = saved;
        return node;
    }
    case T_KW_CASE: {
        Node *node = new_node(parser, ND_CASE, offset);
        advance(parser);
        node->int_value = parse_const_expression(parser);
        node->case_end = node->int_value;
        if (accept(parser, T_ELLIPSIS)) node->case_end = parse_const_expression(parser);
        expect(parser, T_COLON);
        node->label_id = parser->label_counter;
        parser->label_counter += 1;
        node->lhs = parse_statement(parser);
        if (parser->current_switch == NULL) {
            diag_error(parser->diagnostics, "ddc.sema.case-outside-switch", offset,
                       "'case' outside of a switch statement");
        } else {
            node->case_next = parser->current_switch->case_next;
            parser->current_switch->case_next = node;
        }
        return node;
    }
    case T_KW_DEFAULT: {
        Node *node = new_node(parser, ND_CASE, offset);
        advance(parser);
        expect(parser, T_COLON);
        node->is_default = 1;
        node->label_id = parser->label_counter;
        parser->label_counter += 1;
        node->lhs = parse_statement(parser);
        if (parser->current_switch == NULL) {
            diag_error(parser->diagnostics, "ddc.sema.default-outside-switch", offset,
                       "'default' outside of a switch statement");
        } else {
            parser->current_switch->default_case = node;
        }
        return node;
    }
    case T_KW_RETURN: {
        Node *node = new_node(parser, ND_RETURN, offset);
        advance(parser);
        if (!at(parser, T_SEMI)) {
            Node *value = decay(parser, parse_expression(parser));
            if (parser->current_return != NULL && parser->current_return->kind == TY_VOID) {
                diag_error(parser->diagnostics, "ddc.type.return-value-in-void", offset,
                           "returning a value from a void function");
            } else {
                value = convert_to(parser, value, parser->current_return);
            }
            node->lhs = value;
        } else if (parser->current_return != NULL && parser->current_return->kind != TY_VOID) {
            diag_warning(parser->diagnostics, "ddc.sema.missing-return-value", "return-type",
                         offset, "return without a value in a non-void function");
        }
        expect(parser, T_SEMI);
        return node;
    }
    case T_KW_BREAK: {
        Node *node = new_node(parser, ND_BREAK, offset);
        advance(parser);
        expect(parser, T_SEMI);
        return node;
    }
    case T_KW_CONTINUE: {
        Node *node = new_node(parser, ND_CONTINUE, offset);
        advance(parser);
        expect(parser, T_SEMI);
        return node;
    }
    case T_KW_GOTO: {
        Node *node = new_node(parser, ND_GOTO, offset);
        Token *name;
        advance(parser);
        name = expect(parser, T_IDENT);
        node->label = name->text;
        expect(parser, T_SEMI);
        return node;
    }
    default: break;
    }

    if (at(parser, T_IDENT) && peek_ahead(parser, 1)->kind == T_COLON) {
        Node *node = new_node(parser, ND_LABEL, offset);
        node->label = advance(parser)->text;
        advance(parser);
        node->label_id = parser->label_counter;
        parser->label_counter += 1;
        /* C23 allows a label at the end of a compound statement, with no
           statement following it. */
        if (at(parser, T_RBRACE)) {
            node->lhs = new_node(parser, ND_BLOCK, peek(parser)->offset);
        } else {
            node->lhs = parse_statement(parser);
        }
        return node;
    }

    {
        Node *node = new_node(parser, ND_EXPR_STMT, offset);
        node->lhs = parse_expression(parser);
        expect(parser, T_SEMI);
        return node;
    }
}

/* --------------------------------------------------------------- top level */

static void parse_function_definition(Parser *parser, Obj *function, Type *type) {
    Param *param;

    parser->current_function = function;
    parser->current_return = type->base;
    parser->locals_head = NULL;
    parser->locals_tail = NULL;
    parser->local_count = 0;
    parser->label_counter = 0;

    scope_enter(parser);
    for (param = type->params; param != NULL; param = param->next) {
        Obj *object;
        if (param->name == NULL) {
            object = new_local(parser, NULL, param->type, function->offset);
        } else {
            check_shadowing(parser, param->name, param->offset);
            object = new_local(parser, param->name, param->type, param->offset);
        }
        object->is_definition = 1;
        object->is_parameter = 1;
        object->is_maybe_unused = param->is_maybe_unused;
    }
    function->params = parser->locals_head;

    function->body = parse_compound_statement(parser);
    check_function_control_flow(parser, function->body);
    scope_leave(parser);

    function->locals = parser->locals_head;
    function->local_count = parser->local_count;
    function->is_definition = 1;
    function->is_variadic = type->is_variadic;

    parser->current_function = NULL;
    parser->current_return = NULL;
    parser->locals_head = NULL;
    parser->locals_tail = NULL;
}

static void parse_top_level(Parser *parser) {
    Storage storage;
    Type *base;
    if (at(parser, T_KW_STATIC_ASSERT)) {
        parse_static_assert(parser);
        return;
    }
    memset(&storage, 0, sizeof(storage));
    base = parse_declspec(parser, &storage);

    if (accept(parser, T_SEMI)) {
        check_noreturn_declaration(parser, &storage, NULL, NULL);
        return;
    }

    for (;;) {
        const char *name = NULL;
        int name_offset = peek(parser)->offset;
        Storage declaration;
        Type *type;
        int declared_align;
        memcpy(&declaration, &storage, sizeof(declaration));
        type = parse_declarator(parser, base, &name, &name_offset, &declaration);
        declared_align = checked_alignment(parser, type, &storage, name_offset);
        check_noreturn_declaration(parser, &declaration, type, name);

        if (parse_constexpr_declaration(parser, &storage, type, name, name_offset)) {
            if (!accept(parser, T_COMMA)) break;
            continue;
        }

        if (storage.is_typedef) {
            if (name != NULL) scope_declare(parser, name)->type_def = type;
            if (!accept(parser, T_COMMA)) break;
            continue;
        }
        if (name == NULL) {
            diag_error(parser->diagnostics, "ddc.parse.missing-declarator-name", name_offset,
                       "declaration without a name");
            break;
        }

        if (type->kind == TY_FUNC) {
            Obj *function = declare_function(parser, name, type, name_offset, &declaration);
            function->is_static = storage.is_static;
            function->is_inline = storage.is_inline;
            if (at(parser, T_LBRACE)) {
                if (function->is_definition) {
                    diag_error(parser->diagnostics, "ddc.sema.redefinition", name_offset,
                               "redefinition of '%s'", name);
                }
                function->type = type;
                parse_function_definition(parser, function, type);
                return;
            }
            function->is_extern = 1;
            if (!accept(parser, T_COMMA)) break;
            continue;
        }

        {
            VarScope *existing = scope_lookup_local(parser, name);
            Obj *object;
            if (existing != NULL && existing->var != NULL && existing->var->kind == OBJ_GLOBAL) {
                object = existing->var;
                if (!type_equal(object->type, type) && object->type->kind != TY_ARRAY) {
                    diag_error(parser->diagnostics, "ddc.sema.conflicting-declaration", name_offset,
                               "conflicting declaration of '%s'", name);
                }
                if (type->is_complete) object->type = type;
            } else {
                object = new_global(parser, name, type, name_offset);
            }
            /* A later declaration may complete the type, but it cannot weaken
               an alignment an earlier one asked for. */
            if (declared_align > object->align) object->align = declared_align;
            object->is_static = storage.is_static;
            object->is_extern = storage.is_extern;

            if (accept(parser, T_ASSIGN)) {
                InitElem *elements = NULL;
                InitElem *elements_tail = NULL;
                parse_initializer(parser, object->type, 0, &elements, &elements_tail);
                object->is_definition = 1;
                object->is_extern = 0;
                build_global_image(parser, object, elements);
            } else if (!storage.is_extern) {
                object->is_definition = 1;
                object->init_size = object->type->size > 0 ? object->type->size : 1;
                object->init_bytes = (char *)arena_alloc(parser->arena, (size_t)object->init_size);
            }
        }
        if (!accept(parser, T_COMMA)) break;
    }
    expect(parser, T_SEMI);
}

int parse_translation_unit(TokenStream *tokens, Diagnostics *diagnostics, Arena *arena,
                           const LangOptions *options, TranslationUnit *unit) {
    Parser parser;
    memset(&parser, 0, sizeof(parser));
    parser.tokens = tokens;
    parser.diagnostics = diagnostics;
    parser.arena = arena;
    parser.options = *options;
    types_init(arena);
    scope_enter(&parser);

    while (!at(&parser, T_EOF)) {
        int before = parser.pos;
        parse_top_level(&parser);
        if (parser.pos == before) {
            diag_error(diagnostics, "ddc.parse.unexpected-top-level-token", peek(&parser)->offset,
                       "unexpected token at top level");
            advance(&parser);
        }
        if (diagnostics->error_count > diagnostics->max_errors) break;
    }

    scope_leave(&parser);
    unit->globals = parser.globals_head;
    unit->arena = arena;
    return diagnostics->error_count == 0;
}

const char *node_kind_name(NodeKind kind) {
    static const char *names[ND_KIND_COUNT];
    static int ready = 0;
    if (!ready) {
        int index;
        for (index = 0; index < ND_KIND_COUNT; index += 1) names[index] = "?";
        names[ND_NULL] = "null";
        names[ND_NUM] = "num";
        names[ND_FNUM] = "fnum";
        names[ND_VAR] = "var";
        names[ND_MEMBER] = "member";
        names[ND_CALL] = "call";
        names[ND_CAST] = "cast";
        names[ND_ADDR] = "addr";
        names[ND_DEREF] = "deref";
        names[ND_ASSIGN] = "assign";
        names[ND_OP_ASSIGN] = "op-assign";
        names[ND_COND] = "cond";
        names[ND_COMMA] = "comma";
        names[ND_NOT] = "not";
        names[ND_BITNOT] = "bitnot";
        names[ND_NEG] = "neg";
        names[ND_LOGAND] = "logand";
        names[ND_LOGOR] = "logor";
        names[ND_ADD] = "add";
        names[ND_SUB] = "sub";
        names[ND_MUL] = "mul";
        names[ND_DIV] = "div";
        names[ND_MOD] = "mod";
        names[ND_BITAND] = "bitand";
        names[ND_BITOR] = "bitor";
        names[ND_BITXOR] = "bitxor";
        names[ND_SHL] = "shl";
        names[ND_SHR] = "shr";
        names[ND_EQ] = "eq";
        names[ND_NE] = "ne";
        names[ND_LT] = "lt";
        names[ND_LE] = "le";
        names[ND_POSTINC] = "postinc";
        names[ND_POSTDEC] = "postdec";
        names[ND_EXPR_STMT] = "expr-stmt";
        names[ND_BLOCK] = "block";
        names[ND_IF] = "if";
        names[ND_WHILE] = "while";
        names[ND_DO] = "do";
        names[ND_FOR] = "for";
        names[ND_SWITCH] = "switch";
        names[ND_CASE] = "case";
        names[ND_LABEL] = "label";
        names[ND_GOTO] = "goto";
        names[ND_RETURN] = "return";
        names[ND_BREAK] = "break";
        names[ND_CONTINUE] = "continue";
        names[ND_VAR_DECL] = "var-decl";
        ready = 1;
    }
    if (kind < 0 || kind >= ND_KIND_COUNT) return "?";
    return names[kind];
}
