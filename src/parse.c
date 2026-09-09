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
} Parser;

static Node *parse_expression(Parser *parser);
static Node *parse_assignment(Parser *parser);
static Node *parse_conditional(Parser *parser);
static Node *parse_cast_expression(Parser *parser);
static Node *parse_unary(Parser *parser);
static Node *parse_statement(Parser *parser);
static Node *parse_compound_statement(Parser *parser);
static Type *parse_declspec(Parser *parser, Storage *storage);
static Type *parse_declarator(Parser *parser, Type *base, const char **name, int *name_offset);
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

static Token *expect(Parser *parser, TokenKind kind) {
    Token *token = peek(parser);
    if (token->kind == kind) return advance(parser);
    diag_error(parser->diagnostics, token->offset, "expected '%s' but found '%s'",
               token_kind_name(kind), token_kind_name(token->kind));
    return token;
}

/* ------------------------------------------------------------------ scopes */

static void scope_enter(Parser *parser) {
    Scope *scope = (Scope *)arena_alloc(parser->arena, sizeof(Scope));
    scope->parent = parser->scope;
    parser->scope = scope;
}

static void scope_leave(Parser *parser) {
    if (parser->scope != NULL) parser->scope = parser->scope->parent;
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

/* String literals become anonymous read-only globals of array-of-char type. */
static Obj *new_string_literal(Parser *parser, const char *data, int length, int offset) {
    Type *type = type_array_of(parser->arena, type_char(), (long long)length + 1);
    Obj *object = new_object(parser, OBJ_GLOBAL, unique_name(parser, "__ddc_str"), type, offset);
    object->is_static = 1;
    object->is_definition = 1;
    object->is_string_literal = 1;
    object->init_size = length + 1;
    object->init_bytes = (char *)arena_alloc(parser->arena, (size_t)length + 1);
    if (length > 0) memcpy(object->init_bytes, data, (size_t)length);
    object->init_bytes[length] = '\0';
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
        diag_error(parser->diagnostics, node->offset, "value of type '%s' is not a valid condition",
                   describe(parser, node->type));
    }
    return node;
}

static int is_lvalue(Node *node) {
    if (node == NULL) return 0;
    switch (node->kind) {
    case ND_VAR: return node->var == NULL || node->var->kind != OBJ_FUNCTION;
    case ND_DEREF: return 1;
    case ND_MEMBER: return 1;
    default: return 0;
    }
}

static void require_lvalue(Parser *parser, Node *node, const char *what) {
    if (!is_lvalue(node)) {
        diag_error(parser->diagnostics, node != NULL ? node->offset : -1,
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
    diag_error(parser->diagnostics, offset, "invalid operands to '+': '%s' and '%s'",
               describe(parser, left->type), describe(parser, right->type));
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
    diag_error(parser->diagnostics, offset, "invalid operands to '-': '%s' and '%s'",
               describe(parser, left->type), describe(parser, right->type));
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
            diag_error(parser->diagnostics, offset, "invalid operands to arithmetic operator");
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
            diag_error(parser->diagnostics, offset, "operand of integer operator is not an integer");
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
            diag_error(parser->diagnostics, offset, "operand of shift operator is not an integer");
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
            diag_error(parser->diagnostics, offset, "invalid operands to comparison");
            return new_number(parser, 0, type_int(), offset);
        }
        node->arith_type = node->lhs->type;
        node->type = type_int();
        return node;
    }
    default: break;
    }
    diag_error(parser->diagnostics, offset, "unsupported binary operator");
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
        diag_error(parser->diagnostics, offset, "expected a constant expression");
    }
    return value;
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
    case T_KW_RESTRICT: return 1;
    case T_IDENT: {
        VarScope *entry = scope_lookup(parser, token->text);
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
            if (accept(parser, T_SEMI)) continue;
            for (;;) {
                const char *name = NULL;
                int name_offset = peek(parser)->offset;
                Type *member_type = parse_declarator(parser, base, &name, &name_offset);
                Member *member = (Member *)arena_alloc(parser->arena, sizeof(Member));
                if (accept(parser, T_COLON)) {
                    diag_error(parser->diagnostics, name_offset, "bit-fields are not supported yet");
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
        diag_warning(parser->diagnostics, keyword_offset, "empty struct or union");
    }
    return type;
}

static Type *parse_enum(Parser *parser) {
    const char *tag = NULL;
    Type *type;
    advance(parser);
    if (at(parser, T_IDENT)) tag = advance(parser)->text;
    if (tag != NULL && !at(parser, T_LBRACE)) {
        Type *found = scope_lookup_tag(parser, tag, 0);
        if (found != NULL) return found;
    }
    type = type_new_enum(parser->arena, tag);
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
        if (kind == T_KW_TYPEDEF || kind == T_KW_STATIC || kind == T_KW_EXTERN ||
            kind == T_KW_AUTO || kind == T_KW_REGISTER || kind == T_KW_INLINE) {
            if (storage == NULL) {
                diag_error(parser->diagnostics, peek(parser)->offset,
                           "storage class is not allowed here");
            } else if (kind == T_KW_TYPEDEF) {
                storage->is_typedef = 1;
            } else if (kind == T_KW_STATIC) {
                storage->is_static = 1;
            } else if (kind == T_KW_EXTERN) {
                storage->is_extern = 1;
            } else if (kind == T_KW_INLINE) {
                storage->is_inline = 1;
            }
            advance(parser);
            saw_any = 1;
            continue;
        }
        if (kind == T_KW_CONST) { is_const = 1; advance(parser); saw_any = 1; continue; }
        if (kind == T_KW_VOLATILE) { is_volatile = 1; advance(parser); saw_any = 1; continue; }
        if (kind == T_KW_RESTRICT) { advance(parser); saw_any = 1; continue; }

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
        diag_error(parser->diagnostics, start_offset, "expected a type specifier");
        return type_int();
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
        param_type = parse_declarator(parser, base, &name, &name_offset);
        if (param_type->kind == TY_ARRAY) {
            param_type = type_pointer_to(parser->arena, param_type->base);
        } else if (param_type->kind == TY_FUNC) {
            param_type = type_pointer_to(parser->arena, param_type);
        }
        param = (Param *)arena_alloc(parser->arena, sizeof(Param));
        param->type = param_type;
        param->name = name;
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
    if (accept(parser, T_LPAREN)) return parse_function_params(parser, base);
    if (accept(parser, T_LBRACKET)) {
        long long length = -1;
        if (!at(parser, T_RBRACKET)) length = parse_const_expression(parser);
        expect(parser, T_RBRACKET);
        base = parse_type_suffix(parser, base);
        return type_array_of(parser->arena, base, length);
    }
    return base;
}

static Type placeholder_type;

static Type *parse_declarator(Parser *parser, Type *base, const char **name, int *name_offset) {
    base = parse_pointers(parser, base);

    if (at(parser, T_LPAREN)) {
        int start = parser->pos;
        int after_inner;
        advance(parser);
        placeholder_type.kind = TY_INT;
        placeholder_type.size = 4;
        placeholder_type.align = 4;
        parse_declarator(parser, &placeholder_type, name, name_offset);
        expect(parser, T_RPAREN);
        base = parse_type_suffix(parser, base);
        after_inner = parser->pos;
        parser->pos = start + 1;
        base = parse_declarator(parser, base, name, name_offset);
        parser->pos = after_inner;
        return base;
    }

    if (at(parser, T_IDENT)) {
        Token *token = advance(parser);
        *name = token->text;
        *name_offset = token->offset;
    }
    return parse_type_suffix(parser, base);
}

static Type *parse_abstract_declarator(Parser *parser, Type *base) {
    const char *name = NULL;
    int offset = 0;
    return parse_declarator(parser, base, &name, &offset);
}

static Type *parse_type_name(Parser *parser) {
    Storage storage;
    Type *base;
    memset(&storage, 0, sizeof(storage));
    base = parse_declspec(parser, &storage);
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

/* Parses one initialiser and appends flattened stores at absolute byte offsets. */
static void parse_initializer(Parser *parser, Type *type, int base_offset, InitElem **head,
                              InitElem **tail) {
    if (type->kind == TY_ARRAY && type->base != NULL && type->base->size == 1 &&
        (at(parser, T_STR_LIT) ||
         (at(parser, T_LBRACE) && peek_ahead(parser, 1)->kind == T_STR_LIT &&
          peek_ahead(parser, 2)->kind == T_RBRACE))) {
        int braced = at(parser, T_LBRACE);
        Token *token;
        InitElem *element;
        if (braced) advance(parser);
        token = advance(parser);
        if (braced) expect(parser, T_RBRACE);
        element = new_init(parser, base_offset, type, NULL);
        element->raw = token->string_data;
        element->raw_length = token->string_length + 1;
        if (type->length < 0) {
            type->length = token->string_length + 1;
            type->size = (int)type->length;
            type->is_complete = 1;
        }
        if (element->raw_length > type->size) element->raw_length = type->size;
        append_init(head, tail, element);
        return;
    }

    if (at(parser, T_LBRACE)) {
        int index = 0;
        advance(parser);
        if (type->kind == TY_ARRAY) {
            int element_size = type->base != NULL ? type->base->size : 1;
            while (!at(parser, T_RBRACE) && !at(parser, T_EOF)) {
                if (type->length >= 0 && index >= type->length) {
                    diag_error(parser->diagnostics, peek(parser)->offset,
                               "too many initialisers for array");
                    break;
                }
                parse_initializer(parser, type->base, base_offset + index * element_size, head, tail);
                index += 1;
                if (!accept(parser, T_COMMA)) break;
            }
            while (!at(parser, T_RBRACE) && !at(parser, T_EOF)) advance(parser);
            expect(parser, T_RBRACE);
            if (type->length < 0) {
                type->length = index;
                type->size = element_size * index;
                type->is_complete = 1;
            }
        } else if (type_is_record(type)) {
            Member *member = type->members;
            while (member != NULL && !at(parser, T_RBRACE) && !at(parser, T_EOF)) {
                parse_initializer(parser, member->type, base_offset + member->offset, head, tail);
                member = type->kind == TY_UNION ? NULL : member->next;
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
                diag_error(parser->diagnostics, element->expr->offset,
                           "initialiser element is not a constant");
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
                diag_error(parser->diagnostics, element->expr->offset,
                           "initialiser element is not a constant");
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
        return new_number(parser, (long long)token->value, type_int(), token->offset);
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
        int total = 0;
        sb_init(&buffer);
        while (at(parser, T_STR_LIT)) {
            Token *piece = advance(parser);
            sb_addn(&buffer, piece->string_data, (size_t)piece->string_length);
            total += piece->string_length;
        }
        object = new_string_literal(parser, buffer.data != NULL ? buffer.data : "", total,
                                    token->offset);
        sb_free(&buffer);
        node = new_node(parser, ND_VAR, token->offset);
        node->var = object;
        node->type = object->type;
        return node;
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
        advance(parser);
        if (entry == NULL || entry->var == NULL) {
            if (at(parser, T_LPAREN)) {
                /* Implicit declaration: assume `int name()`. */
                Type *function = type_function(parser->arena, type_int());
                Obj *object = new_object(parser, OBJ_FUNCTION, token->text, function, token->offset);
                object->is_extern = 1;
                append_global(parser, object);
                scope_declare(parser, token->text)->var = object;
                diag_warning(parser->diagnostics, token->offset,
                             "implicit declaration of function '%s'", token->text);
                node = new_node(parser, ND_VAR, token->offset);
                node->var = object;
                node->type = function;
                return node;
            }
            diag_error(parser->diagnostics, token->offset, "undeclared identifier '%s'", token->text);
            return new_number(parser, 0, type_int(), token->offset);
        }
        if (entry->var->kind == OBJ_ENUM_CONST) {
            return new_number(parser, entry->var->enum_value, type_int(), token->offset);
        }
        entry->var->is_referenced = 1;
        node = new_node(parser, ND_VAR, token->offset);
        node->var = entry->var;
        node->type = entry->var->type;
        return node;
    }

    diag_error(parser->diagnostics, token->offset, "unexpected '%s' in expression",
               token_kind_name(token->kind));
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
        diag_error(parser->diagnostics, callee->offset, "called object is not a function");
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
        diag_error(parser->diagnostics, node->offset,
                   "function expects %d argument(s) but %d were given",
                   function_type->param_count, index);
    }
    return node;
}

static Node *parse_member_access(Parser *parser, Node *base, int through_pointer) {
    Token *name_token;
    Member *member;
    Node *node;
    int offset = peek(parser)->offset;
    advance(parser); /* '.' or '->' */
    name_token = expect(parser, T_IDENT);

    if (through_pointer) {
        base = decay(parser, base);
        if (base->type == NULL || base->type->kind != TY_PTR) {
            diag_error(parser->diagnostics, offset, "'->' applied to a non-pointer");
            return new_number(parser, 0, type_int(), offset);
        }
        node = new_unary(parser, ND_DEREF, base, offset);
        node->type = base->type->base;
        base = node;
    }
    if (base->type == NULL || !type_is_record(base->type)) {
        diag_error(parser->diagnostics, offset, "member access on non-struct type '%s'",
                   describe(parser, base != NULL ? base->type : NULL));
        return new_number(parser, 0, type_int(), offset);
    }
    member = type_find_member(base->type, name_token->text != NULL ? name_token->text : "");
    if (member == NULL) {
        diag_error(parser->diagnostics, name_token->offset, "no member named '%s' in '%s'",
                   name_token->text != NULL ? name_token->text : "?", describe(parser, base->type));
        return new_number(parser, 0, type_int(), offset);
    }
    node = new_node(parser, ND_MEMBER, offset);
    node->lhs = base;
    node->member = member;
    node->type = member->type;
    return node;
}

static Node *parse_postfix(Parser *parser) {
    Node *node = parse_primary(parser);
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
                diag_error(parser->diagnostics, offset, "subscripted value is not a pointer");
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
            diag_error(parser->diagnostics, offset, "unary '-' requires an arithmetic operand");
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
            diag_error(parser->diagnostics, offset, "'~' requires an integer operand");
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
            diag_error(parser->diagnostics, offset, "cannot take the address of this expression");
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
            diag_error(parser->diagnostics, offset, "cannot dereference a non-pointer");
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
            diag_error(parser->diagnostics, offset, "compound literals are not supported yet");
            return new_number(parser, 0, type_int(), offset);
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
static Node *parse_local_declaration(Parser *parser) {
    Storage storage;
    Type *base;
    Node *head = NULL;
    Node *tail = NULL;
    memset(&storage, 0, sizeof(storage));
    base = parse_declspec(parser, &storage);

    if (accept(parser, T_SEMI)) return NULL;

    for (;;) {
        const char *name = NULL;
        int name_offset = peek(parser)->offset;
        Type *type = parse_declarator(parser, base, &name, &name_offset);

        if (storage.is_typedef) {
            if (name != NULL) scope_declare(parser, name)->type_def = type;
            if (!accept(parser, T_COMMA)) break;
            continue;
        }
        if (name == NULL) {
            diag_error(parser->diagnostics, name_offset, "declaration without a name");
            if (!accept(parser, T_COMMA)) break;
            continue;
        }
        if (type->kind == TY_FUNC) {
            Obj *object = new_object(parser, OBJ_FUNCTION, name, type, name_offset);
            object->is_extern = 1;
            append_global(parser, object);
            scope_declare(parser, name)->var = object;
            if (!accept(parser, T_COMMA)) break;
            continue;
        }

        if (storage.is_extern) {
            Obj *object = new_object(parser, OBJ_GLOBAL, name, type, name_offset);
            object->is_extern = 1;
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
                diag_error(parser->diagnostics, name_offset, "redeclaration of '%s'", name);
            }
            object = new_local(parser, name, type, name_offset);
            object->is_definition = 1;
            declaration = new_node(parser, ND_VAR_DECL, name_offset);
            declaration->var = object;
            if (accept(parser, T_ASSIGN)) {
                InitElem *elements_tail = NULL;
                parse_initializer(parser, type, 0, &declaration->init_list, &elements_tail);
            }
            if (type->kind == TY_ARRAY && !type->is_complete) {
                diag_error(parser->diagnostics, name_offset,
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

static Node *parse_compound_statement(Parser *parser) {
    Node *node = new_node(parser, ND_BLOCK, peek(parser)->offset);
    Node *tail = NULL;
    expect(parser, T_LBRACE);
    scope_enter(parser);
    while (!at(parser, T_RBRACE) && !at(parser, T_EOF)) {
        Node *statement;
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

    switch (token->kind) {
    case T_LBRACE: return parse_compound_statement(parser);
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
        node->then_arm = parse_statement(parser);
        if (accept(parser, T_KW_ELSE)) node->else_arm = parse_statement(parser);
        return node;
    }
    case T_KW_WHILE: {
        Node *node = new_node(parser, ND_WHILE, offset);
        advance(parser);
        expect(parser, T_LPAREN);
        node->cond = to_condition(parser, parse_expression(parser));
        expect(parser, T_RPAREN);
        node->body = parse_statement(parser);
        return node;
    }
    case T_KW_DO: {
        Node *node = new_node(parser, ND_DO, offset);
        advance(parser);
        node->body = parse_statement(parser);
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
        node->body = parse_statement(parser);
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
            diag_error(parser->diagnostics, offset, "switch requires an integer condition");
        }
        expect(parser, T_RPAREN);
        parser->current_switch = node;
        node->body = parse_statement(parser);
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
            diag_error(parser->diagnostics, offset, "'case' outside of a switch statement");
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
            diag_error(parser->diagnostics, offset, "'default' outside of a switch statement");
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
                diag_error(parser->diagnostics, offset, "returning a value from a void function");
            } else {
                value = convert_to(parser, value, parser->current_return);
            }
            node->lhs = value;
        } else if (parser->current_return != NULL && parser->current_return->kind != TY_VOID) {
            diag_warning(parser->diagnostics, offset, "return without a value in a non-void function");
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
        node->lhs = parse_statement(parser);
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
            object = new_local(parser, param->name, param->type, function->offset);
        }
        object->is_definition = 1;
    }
    function->params = parser->locals_head;

    function->body = parse_compound_statement(parser);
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
    memset(&storage, 0, sizeof(storage));
    base = parse_declspec(parser, &storage);

    if (accept(parser, T_SEMI)) return;

    for (;;) {
        const char *name = NULL;
        int name_offset = peek(parser)->offset;
        Type *type = parse_declarator(parser, base, &name, &name_offset);

        if (storage.is_typedef) {
            if (name != NULL) scope_declare(parser, name)->type_def = type;
            if (!accept(parser, T_COMMA)) break;
            continue;
        }
        if (name == NULL) {
            diag_error(parser->diagnostics, name_offset, "declaration without a name");
            break;
        }

        if (type->kind == TY_FUNC) {
            VarScope *existing = scope_lookup(parser, name);
            Obj *function;
            if (existing != NULL && existing->var != NULL && existing->var->kind == OBJ_FUNCTION) {
                function = existing->var;
                if (function->type != NULL && type->has_prototype) function->type = type;
            } else {
                function = new_object(parser, OBJ_FUNCTION, name, type, name_offset);
                append_global(parser, function);
                scope_declare(parser, name)->var = function;
            }
            function->is_static = storage.is_static;
            function->is_inline = storage.is_inline;
            if (at(parser, T_LBRACE)) {
                if (function->is_definition) {
                    diag_error(parser->diagnostics, name_offset, "redefinition of '%s'", name);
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
                    diag_error(parser->diagnostics, name_offset,
                               "conflicting declaration of '%s'", name);
                }
                if (type->is_complete) object->type = type;
            } else {
                object = new_global(parser, name, type, name_offset);
            }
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
                           TranslationUnit *unit) {
    Parser parser;
    memset(&parser, 0, sizeof(parser));
    parser.tokens = tokens;
    parser.diagnostics = diagnostics;
    parser.arena = arena;
    types_init(arena);
    scope_enter(&parser);

    while (!at(&parser, T_EOF)) {
        int before = parser.pos;
        parse_top_level(&parser);
        if (parser.pos == before) {
            diag_error(diagnostics, peek(&parser)->offset, "unexpected token at top level");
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
