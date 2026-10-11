#include "parse.h"

#include "constant.h"
#include "target.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct VarScope VarScope;
typedef struct TagScope TagScope;
typedef struct Scope Scope;

struct VarScope
{
	VarScope* next;
	const char* name;
	Obj* var;
	Type* type_def;
	Type* enum_type;
	long long enum_value;
	unsigned char is_enum_const;
};

struct TagScope
{
	TagScope* next;
	const char* name;
	Type* type;
};

struct Scope
{
	Scope* parent;
	VarScope* vars;
	TagScope* tags;
};

typedef struct
{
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

typedef struct
{
	TokenStream* tokens;
	int pos;
	Diagnostics* diagnostics;
	Arena* arena;
	Scope* scope;
	Obj* globals_head;
	Obj* globals_tail;
	Obj* locals_head;
	Obj* locals_tail;
	int local_count;
	Obj* current_function;
	Obj* function_name;            /* the string `__func__` names in it, once used */
	unsigned char in_block;        /* the next statement is an item of a compound statement */
	unsigned char extern_in_block; /* a global was declared inside a function */
	Type* current_return;
	Node* current_switch;
	int anonymous_counter;
	int label_counter;
	/* Set by parse_declspec when a type specifier followed a struct, union or
	   enum definition: the ';' after the definition was missing, has been
	   reported, and the declaration ends there. */
	int declaration_ended;
	/* How deeply the source nests at the cursor, held to DDC_MAX_NESTING. */
	int nesting;
	/* Set when the source nested past the limit: the parser has moved to the
	   end of the input, and nothing may move it back. */
	int stopped;
	LangOptions options;
} Parser;

static Node* parse_expression(Parser* parser);
static Node* parse_assignment(Parser* parser);
static Node* parse_conditional(Parser* parser);
static Node* parse_cast_expression(Parser* parser);
static Node* parse_unary(Parser* parser);
static Node* parse_statement(Parser* parser);
static Node* parse_compound_statement(Parser* parser);
static Type* parse_declspec(Parser* parser, Storage* storage);
static int at_attribute_start(Parser* parser);
static void parse_attribute_specifiers(Parser* parser, Storage* storage);
static Type* parse_declarator(Parser* parser, Type* base, const char** name, int* name_offset, Storage* attributes);
static Type* parse_abstract_declarator(Parser* parser, Type* base);
static Type* parse_type_name(Parser* parser);
static int is_typename(Parser* parser, int lookahead);
static void parse_initializer(Parser* parser, Type* type, int base_offset, InitElem** head, InitElem** tail);
static Node* convert_to(Parser* parser, Node* node, Type* target);
static Node* decay(Parser* parser, Node* node);

/* What evaluating a constant expression needs beyond its tree: where a fault is
   reported, and whether one was found. A query has no report sink, so it reports
   nothing and learns only whether the expression is constant. A faulted operation
   evaluates to 0, so evaluation goes on and the fault is reported once. */
typedef struct
{
	Diagnostics* report;
	int faulted;
} ConstEval;

static int eval_const(ConstEval* ce, Node* node, long long* out);
static int query_constant(Node* node, long long* out);

/* ------------------------------------------------------------------ tokens */

static Token* peek(Parser* parser)
{
	return &parser->tokens->tokens[parser->pos];
}

static Token* peek_ahead(Parser* parser, int ahead)
{
	int index = parser->pos + ahead;
	if (index >= parser->tokens->count) index = parser->tokens->count - 1;
	return &parser->tokens->tokens[index];
}

static TokenKind current_kind(Parser* parser)
{
	return peek(parser)->kind;
}

static int at(Parser* parser, TokenKind kind)
{
	return current_kind(parser) == kind;
}

static Token* advance(Parser* parser)
{
	Token* token = peek(parser);
	if (token->kind != T_EOF) parser->pos += 1;
	return token;
}

static int accept(Parser* parser, TokenKind kind)
{
	if (!at(parser, kind)) return 0;
	advance(parser);
	return 1;
}

/* A fix may only edit text the user wrote, in a place where inserting it means
   what it says. A token from a macro's replacement list is reported at the
   invocation, and a token inside an invocation is surrounded by the call
   itself, so neither offers a position an edit may use. */
static int token_is_editable(const Token* token)
{
	return token->offset >= 0 && token->length > 0 && token->expansion == NULL && !token->in_macro_use;
}

static Token* expect_with_fix(Parser* parser, TokenKind kind, int offer_fix)
{
	Token* token = peek(parser);
	Diagnostic* diagnostic;
	const char* spelling;
	if (token->kind == kind) return advance(parser);
	diagnostic = diag_report(parser->diagnostics, DIAG_ERROR, "ddc.parse.expected-token", NULL,
	                         diag_point(token->offset), "expected '%s' but found '%s'", token_kind_name(kind),
	                         token_kind_name(token->kind));
	spelling = token_kind_spelling(kind);
	if (offer_fix && spelling != NULL && parser->pos > 0)
	{
		/* The token belongs after what was already accepted, not in front of
		   whatever turned up instead. When that is the same token, a second
		   one cannot be what was meant. */
		Token* previous = &parser->tokens->tokens[parser->pos - 1];
		if (token_is_editable(previous) && previous->kind != kind)
		{
			DiagFix* fix = diag_fix(parser->diagnostics, diagnostic, "insert the missing '%s'", spelling);
			diag_fix_insert(parser->diagnostics, fix, previous->offset + previous->length, spelling);
		}
	}
	return token;
}

static Token* expect(Parser* parser, TokenKind kind)
{
	return expect_with_fix(parser, kind, 1);
}

/* The ';' that ends a declaration or statement. Inserting it is only offered
   when nothing else in that construct was wrong: after an earlier error the
   missing ';' is a guess, not the program the author meant. */
static Token* expect_terminator(Parser* parser, int errors_before)
{
	return expect_with_fix(parser, T_SEMI, parser->diagnostics->error_count == errors_before);
}

/* Takes the end of a declaration: its ';', or the point at which parse_declspec
   found the ';' after a struct, union or enum definition missing and reported it. */
static int accept_declaration_end(Parser* parser)
{
	if (parser->declaration_ended)
	{
		parser->declaration_ended = 0;
		return 1;
	}
	return accept(parser, T_SEMI);
}

/* Leave the cursor at EOF so all the open constructs unwind. */
static void stop_at_nesting_limit(Parser* parser, int offset)
{
	if (!parser->stopped)
	{
		diag_fatal(parser->diagnostics, "ddc.limit.nesting-depth", offset,
		           "this nests more than %d levels deep, which is ddc's limit", DDC_MAX_NESTING);
		parser->stopped = 1;
	}
	parser->pos = parser->tokens->count - 1;
}

/* Each call is paired with nest_leave, including on a stopped parser. */
static void nest_enter(Parser* parser, int offset)
{
	parser->nesting += 1;
	if (parser->nesting > DDC_MAX_NESTING) stop_at_nesting_limit(parser, offset);
}

static void nest_leave(Parser* parser)
{
	parser->nesting -= 1;
}

/* ------------------------------------------------------------------ scopes */

static void scope_enter(Parser* parser)
{
	Scope* scope = (Scope*)arena_alloc(parser->arena, sizeof(Scope));
	scope->parent = parser->scope;
	parser->scope = scope;
}

/* Reports the locals of a scope that were declared and never read. A scope
   closing is the first point at which "never referenced" is settled, so the
   check belongs here rather than at the end of the function. */
static void report_unused(Parser* parser, Scope* scope)
{
	VarScope* entry;
	for (entry = scope->vars; entry != NULL; entry = entry->next)
	{
		Obj* var = entry->var;
		if (var == NULL || var->kind != OBJ_LOCAL) continue;
		if (var->name == NULL || var->is_referenced || var->is_maybe_unused) continue;
		if (var->is_parameter)
		{
			diag_warning(parser->diagnostics, "ddc.sema.unused-parameter", "unused-parameter", var->offset,
			             "unused parameter '%s'", var->name);
		}
		else
		{
			diag_warning(parser->diagnostics, "ddc.sema.unused-variable", "unused", var->offset, "unused variable '%s'",
			             var->name);
		}
	}
}

static void scope_leave(Parser* parser)
{
	if (parser->scope == NULL) return;
	report_unused(parser, parser->scope);
	parser->scope = parser->scope->parent;
}

static VarScope* scope_declare(Parser* parser, const char* name)
{
	VarScope* entry = (VarScope*)arena_alloc(parser->arena, sizeof(VarScope));
	entry->name = name;
	entry->next = parser->scope->vars;
	parser->scope->vars = entry;
	return entry;
}

static VarScope* scope_lookup(Parser* parser, const char* name)
{
	Scope* scope;
	for (scope = parser->scope; scope != NULL; scope = scope->parent)
	{
		VarScope* entry;
		for (entry = scope->vars; entry != NULL; entry = entry->next)
		{
			if (strcmp(entry->name, name) == 0) return entry;
		}
	}
	return NULL;
}

static VarScope* scope_lookup_local(Parser* parser, const char* name)
{
	VarScope* entry;
	for (entry = parser->scope->vars; entry != NULL; entry = entry->next)
	{
		if (strcmp(entry->name, name) == 0) return entry;
	}
	return NULL;
}

/* Warns when a declaration hides one from an enclosing scope. Shadowing is
   legal and often deliberate, so the group is off unless asked for. */
static void check_shadowing(Parser* parser, const char* name, int offset)
{
	VarScope* outer;
	Diagnostic* diagnostic;
	if (name == NULL || parser->scope == NULL) return;
	/* A name already declared in this scope is a redeclaration, reported by
	   the caller; it hides nothing. */
	if (scope_lookup_local(parser, name) != NULL) return;
	outer = scope_lookup(parser, name);
	if (outer == NULL || outer->var == NULL) return;
	diagnostic = diag_report(parser->diagnostics, DIAG_WARNING, "ddc.sema.shadowed-declaration", "shadow",
	                         diag_point(offset), "declaration of '%s' hides an outer one", name);
	diag_attach_note(parser->diagnostics, diagnostic, diag_point(outer->var->offset),
	                 "the declaration it hides is here");
}

static void scope_declare_tag(Parser* parser, const char* name, Type* type)
{
	TagScope* entry = (TagScope*)arena_alloc(parser->arena, sizeof(TagScope));
	entry->name = name;
	entry->type = type;
	entry->next = parser->scope->tags;
	parser->scope->tags = entry;
}

static Type* scope_lookup_tag(Parser* parser, const char* name, int current_scope_only)
{
	Scope* scope;
	for (scope = parser->scope; scope != NULL; scope = scope->parent)
	{
		TagScope* entry;
		for (entry = scope->tags; entry != NULL; entry = entry->next)
		{
			if (strcmp(entry->name, name) == 0) return entry->type;
		}
		if (current_scope_only) break;
	}
	return NULL;
}

/* ------------------------------------------------------------------- nodes */

static Node* new_node(Parser* parser, NodeKind kind, int offset)
{
	Node* node = (Node*)arena_alloc(parser->arena, sizeof(Node));
	node->kind = kind;
	node->offset = offset;
	return node;
}

static Node* new_number(Parser* parser, long long value, Type* type, int offset)
{
	Node* node = new_node(parser, ND_NUM, offset);
	node->int_value = value;
	node->type = type;
	return node;
}

/* The value of an expression that has just been reported as an error. It keeps
   the parse going without a second complaint derived from the first. */
static Node* new_error_node(Parser* parser, int offset)
{
	Node* node = new_number(parser, 0, type_int(), offset);
	node->is_error = 1;
	return node;
}

/* Parsing a flat chain need not recurse, but evaluating or lowering its tree
   does. Check the constructed tree independently of the syntax nesting. */
static void note_expression_child(Parser* parser, Node* node, const Node* child)
{
	if (child == NULL || child->expression_depth < node->expression_depth) return;
	node->expression_depth = child->expression_depth + 1;
	if (node->expression_depth > DDC_MAX_NESTING) stop_at_nesting_limit(parser, node->offset);
}

static Node* new_unary(Parser* parser, NodeKind kind, Node* operand, int offset)
{
	Node* node = new_node(parser, kind, offset);
	node->lhs = operand;
	note_expression_child(parser, node, operand);
	return node;
}

static Node* new_binary(Parser* parser, NodeKind kind, Node* left, Node* right, int offset)
{
	Node* node = new_node(parser, kind, offset);
	node->lhs = left;
	node->rhs = right;
	note_expression_child(parser, node, left);
	note_expression_child(parser, node, right);
	return node;
}

/* Without floating point at run time, a floating constant expression that
   becomes an integer is folded where it is converted, so
   (int32_t)(1.02 * FRACUNIT) means the same wherever it is written. */
static Node* fold_floating_cast(Parser* parser, Node* cast)
{
	long long value;
	if (target_model()->has_floating || cast->lhs == NULL || cast->lhs->type == NULL) return cast;
	if (!type_is_integer(cast->type) || !type_is_float(cast->lhs->type)) return cast;
	if (!query_constant(cast, &value)) return cast;
	return new_number(parser, value, cast->type, cast->offset);
}

static Node* new_cast(Parser* parser, Node* operand, Type* target)
{
	Node* node;
	if (operand == NULL || operand->type == NULL) return operand;
	node = new_unary(parser, ND_CAST, operand, operand->offset);
	node->type = target;
	return fold_floating_cast(parser, node);
}

/* ----------------------------------------------------------------- symbols */

static Obj* new_object(Parser* parser, ObjKind kind, const char* name, Type* type, int offset)
{
	Obj* object = (Obj*)arena_alloc(parser->arena, sizeof(Obj));
	object->kind = kind;
	object->name = name;
	object->type = type;
	object->offset = offset;
	object->slot = -1;
	return object;
}

static void append_global(Parser* parser, Obj* object)
{
	if (parser->globals_tail == NULL)
	{
		parser->globals_head = object;
	}
	else
	{
		parser->globals_tail->next = object;
	}
	parser->globals_tail = object;
}

static Obj* new_local(Parser* parser, const char* name, Type* type, int offset)
{
	Obj* object = new_object(parser, OBJ_LOCAL, name, type, offset);
	object->slot = parser->local_count;
	parser->local_count += 1;
	if (parser->locals_tail == NULL)
	{
		parser->locals_head = object;
	}
	else
	{
		parser->locals_tail->next = object;
	}
	parser->locals_tail = object;
	if (name != NULL) scope_declare(parser, name)->var = object;
	return object;
}

static Obj* new_global(Parser* parser, const char* name, Type* type, int offset)
{
	Obj* object = new_object(parser, OBJ_GLOBAL, name, type, offset);
	append_global(parser, object);
	if (name != NULL) scope_declare(parser, name)->var = object;
	return object;
}

static const char* unique_name(Parser* parser, const char* prefix)
{
	char buffer[64];
	snprintf(buffer, sizeof(buffer), "%s%d", prefix, parser->anonymous_counter);
	parser->anonymous_counter += 1;
	return arena_strdup(parser->arena, buffer);
}

/* The type one code unit of a prefixed literal has. C23 gives u8 literals
   char8_t and the others char16_t/char32_t/wchar_t, which are these unsigned
   integer types. */
static Type* literal_unit_type(int prefix)
{
	switch (prefix)
	{
	case LIT_PREFIX_U8: return type_uchar();
	case LIT_PREFIX_U16: return type_ushort();
	case LIT_PREFIX_U32: return type_char32();
	case LIT_PREFIX_WIDE: return type_ushort(); /* wchar_t is 16-bit, as on Windows */
	default: return type_char();
	}
}

/* String literals become anonymous read-only globals of array-of-unit type. */
static Obj* new_string_literal(Parser* parser, const char* data, int length, int prefix, int offset)
{
	int unit = lex_prefix_width(prefix);
	Type* type = type_array_of(parser->arena, literal_unit_type(prefix), (long long)(length / unit) + 1);
	Obj* object = new_object(parser, OBJ_GLOBAL, unique_name(parser, "__ddc_str"), type, offset);
	object->is_static = 1;
	object->is_definition = 1;
	object->is_string_literal = 1;
	/* One more unit of zeroes for the terminator. */
	object->init_size = length + unit;
	object->init_bytes = (char*)arena_alloc(parser->arena, (size_t)length + (size_t)unit);
	if (length > 0) memcpy(object->init_bytes, data, (size_t)length);
	append_global(parser, object);
	return object;
}

/* --------------------------------------------------------------- utilities */

static const char* describe(Parser* parser, Type* type)
{
	return type_to_string(parser->arena, type);
}

static Node* decay(Parser* parser, Node* node)
{
	if (node == NULL || node->type == NULL) return node;
	/* `*function` is the function again, so its address is what was dereferenced. */
	if (node->kind == ND_DEREF && node->type->kind == TY_FUNC) return node->lhs;
	if (node->type->kind == TY_ARRAY)
	{
		Node* address = new_unary(parser, ND_ADDR, node, node->offset);
		address->type = type_pointer_to(parser->arena, node->type->base);
		return address;
	}
	if (node->type->kind == TY_FUNC)
	{
		Node* address = new_unary(parser, ND_ADDR, node, node->offset);
		address->type = type_pointer_to(parser->arena, node->type);
		return address;
	}
	return node;
}

/* Whether a value can be converted to `target` at all, reporting it when not.
   Anything converts to void; otherwise both types are scalar, and a floating
   type and a pointer have no conversion between them (C 6.5.4p4). */
static int check_conversion(Parser* parser, Node* node, Type* target)
{
	Type* source = node->type;
	if (node->is_error || target->kind == TY_VOID) return 1;
	if (type_is_scalar(source) && type_is_scalar(target) && !(type_is_float(source) && target->kind == TY_PTR) &&
	    !(source->kind == TY_PTR && type_is_float(target)))
	{
		return 1;
	}
	diag_error(parser->diagnostics, "ddc.type.invalid-conversion", node->offset, "cannot convert '%s' to '%s'",
	           describe(parser, source), describe(parser, target));
	return 0;
}

/* Reports a use that needs the size of an incomplete type. */
static void require_complete(Parser* parser, Type* type, int offset)
{
	if (type == NULL || type->is_complete || type->kind == TY_VOID || type->kind == TY_FUNC) return;
	/* A type with neither tag nor members was reported where it was written. */
	if ((type_is_record(type) || type->kind == TY_ENUM) && type->tag == NULL) return;
	diag_error(parser->diagnostics, "ddc.sema.incomplete-type", offset, "'%s' is incomplete here, so it has no size",
	           describe(parser, type));
}

static Node* convert_to(Parser* parser, Node* node, Type* target)
{
	if (node == NULL || node->type == NULL || target == NULL) return node;
	if (node->type == target) return node;
	if (type_equal(node->type, target)) return node;
	if (!check_conversion(parser, node, target)) return new_error_node(parser, node->offset);
	return new_cast(parser, node, target);
}

/* Converts a scalar to the boolean value used by control flow. */
static Node* to_condition(Parser* parser, Node* node)
{
	node = decay(parser, node);
	if (node != NULL && node->type != NULL && !type_is_scalar(node->type))
	{
		diag_error(parser->diagnostics, "ddc.type.invalid-condition", node->offset,
		           "value of type '%s' is not a valid condition", describe(parser, node->type));
	}
	return node;
}

static Type* qualify(Parser* parser, Type* type, int is_const, int is_volatile)
{
	Type* element = type->base;
	if (type->kind == TY_ARRAY) element = qualify(parser, element, is_const, is_volatile);
	if ((!is_const || type->is_const) && (!is_volatile || type->is_volatile) && element == type->base) return type;
	type = type_clone(parser->arena, type);
	if (is_const) type->is_const = 1;
	if (is_volatile) type->is_volatile = 1;
	type->base = element;
	return type;
}

static int is_lvalue(Node* node)
{
	if (node == NULL) return 0;
	switch (node->kind)
	{
	case ND_VAR: return node->var == NULL || node->var->kind != OBJ_FUNCTION;
	case ND_DEREF: return 1;
	case ND_MEMBER: return is_lvalue(node->lhs);
	case ND_COMPOUND_LITERAL: return 1;
	default: return 0;
	}
}

static int contains_const(const Type* type)
{
	const Member* member;
	if (type->is_const) return 1;
	if (type->kind == TY_ARRAY) return contains_const(type->base);
	if (!type_is_record(type)) return 0;
	for (member = type->members; member != NULL; member = member->next)
	{
		if (contains_const(member->type)) return 1;
	}
	return 0;
}

static void require_lvalue(Parser* parser, Node* node, const char* what)
{
	if (node != NULL && node->is_error) return;
	if (node == NULL || !is_lvalue(node) || node->type == NULL || !node->type->is_complete ||
	    node->type->kind == TY_VOID || node->type->kind == TY_ARRAY || node->type->kind == TY_FUNC ||
	    contains_const(node->type))
	{
		diag_error(parser->diagnostics, "ddc.type.not-assignable", node != NULL ? node->offset : -1,
		           "%s requires a modifiable lvalue", what);
	}
}

/* ------------------------------------------------- arithmetic node building */

/* Builds `left + right` applying pointer scaling and the usual conversions. */
static Node* build_add(Parser* parser, Node* left, Node* right, int offset)
{
	Node* node;
	left = decay(parser, left);
	right = decay(parser, right);
	if (left->type == NULL || right->type == NULL) return left;

	if (type_is_arithmetic(left->type) && type_is_arithmetic(right->type))
	{
		Type* common = type_usual_arithmetic(left->type, right->type);
		node = new_binary(parser, ND_ADD, convert_to(parser, left, common), convert_to(parser, right, common), offset);
		node->type = common;
		return node;
	}
	if (left->type->kind == TY_PTR && type_is_integer(right->type))
	{
		int scale = left->type->base != NULL ? left->type->base->size : 1;
		Node* scaled = convert_to(parser, right, type_ptrdiff_t());
		require_complete(parser, left->type->base, offset);
		if (scale != 1)
		{
			Node* factor = new_number(parser, scale, type_ptrdiff_t(), offset);
			scaled = new_binary(parser, ND_MUL, scaled, factor, offset);
			scaled->type = type_ptrdiff_t();
		}
		node = new_binary(parser, ND_ADD, left, scaled, offset);
		node->type = left->type;
		return node;
	}
	if (type_is_integer(left->type) && right->type->kind == TY_PTR)
	{
		return build_add(parser, right, left, offset);
	}
	diag_error(parser->diagnostics, "ddc.type.invalid-addition", offset, "invalid operands to '+': '%s' and '%s'",
	           describe(parser, left->type), describe(parser, right->type));
	return new_error_node(parser, offset);
}

static Node* build_sub(Parser* parser, Node* left, Node* right, int offset)
{
	Node* node;
	left = decay(parser, left);
	right = decay(parser, right);
	if (left->type == NULL || right->type == NULL) return left;

	if (type_is_arithmetic(left->type) && type_is_arithmetic(right->type))
	{
		Type* common = type_usual_arithmetic(left->type, right->type);
		node = new_binary(parser, ND_SUB, convert_to(parser, left, common), convert_to(parser, right, common), offset);
		node->type = common;
		return node;
	}
	if (left->type->kind == TY_PTR && type_is_integer(right->type))
	{
		int scale = left->type->base != NULL ? left->type->base->size : 1;
		Node* scaled = convert_to(parser, right, type_ptrdiff_t());
		require_complete(parser, left->type->base, offset);
		if (scale != 1)
		{
			Node* factor = new_number(parser, scale, type_ptrdiff_t(), offset);
			scaled = new_binary(parser, ND_MUL, scaled, factor, offset);
			scaled->type = type_ptrdiff_t();
		}
		node = new_binary(parser, ND_SUB, left, scaled, offset);
		node->type = left->type;
		return node;
	}
	if (left->type->kind == TY_PTR && right->type->kind == TY_PTR)
	{
		int scale = left->type->base != NULL && left->type->base->size > 0 ? left->type->base->size : 1;
		Node* difference = new_binary(parser, ND_SUB, left, right, offset);
		difference->type = type_ptrdiff_t();
		if (scale != 1)
		{
			Node* divisor = new_number(parser, scale, type_ptrdiff_t(), offset);
			difference = new_binary(parser, ND_DIV, difference, divisor, offset);
			difference->type = type_ptrdiff_t();
		}
		return difference;
	}
	diag_error(parser->diagnostics, "ddc.type.invalid-subtraction", offset, "invalid operands to '-': '%s' and '%s'",
	           describe(parser, left->type), describe(parser, right->type));
	return new_error_node(parser, offset);
}

/* Builds an arithmetic, bitwise, shift or relational node with C semantics. */
static Node* build_binary(Parser* parser, NodeKind kind, Node* left, Node* right, int offset)
{
	Node* node;
	if (kind == ND_ADD) return build_add(parser, left, right, offset);
	if (kind == ND_SUB) return build_sub(parser, left, right, offset);

	left = decay(parser, left);
	right = decay(parser, right);
	if (left->type == NULL || right->type == NULL) return left;

	switch (kind)
	{
	case ND_MUL:
	case ND_DIV:
	{
		Type* common;
		if (!type_is_arithmetic(left->type) || !type_is_arithmetic(right->type))
		{
			diag_error(parser->diagnostics, "ddc.type.invalid-arithmetic", offset,
			           "invalid operands to arithmetic operator");
			return new_error_node(parser, offset);
		}
		common = type_usual_arithmetic(left->type, right->type);
		node = new_binary(parser, kind, convert_to(parser, left, common), convert_to(parser, right, common), offset);
		node->type = common;
		return node;
	}
	case ND_MOD:
	case ND_BITAND:
	case ND_BITOR:
	case ND_BITXOR:
	{
		Type* common;
		if (!type_is_integer(left->type) || !type_is_integer(right->type))
		{
			diag_error(parser->diagnostics, "ddc.type.expected-integer", offset,
			           "operand of integer operator is not an integer");
			return new_error_node(parser, offset);
		}
		common = type_usual_arithmetic(left->type, right->type);
		node = new_binary(parser, kind, convert_to(parser, left, common), convert_to(parser, right, common), offset);
		node->type = common;
		return node;
	}
	case ND_SHL:
	case ND_SHR:
	{
		Type* result;
		if (!type_is_integer(left->type) || !type_is_integer(right->type))
		{
			diag_error(parser->diagnostics, "ddc.type.invalid-shift-operand", offset,
			           "operand of shift operator is not an integer");
			return new_error_node(parser, offset);
		}
		result = type_promote(left->type);
		/* The count keeps its own promoted type, as C does: converting it to int
		   could change a constant count before it is checked. Lowering converts
		   it to int, which is what the IR takes. */
		node = new_binary(parser, kind, convert_to(parser, left, result),
		                  convert_to(parser, right, type_promote(right->type)), offset);
		node->type = result;
		return node;
	}
	case ND_EQ:
	case ND_NE:
	case ND_LT:
	case ND_LE:
	{
		if (type_is_arithmetic(left->type) && type_is_arithmetic(right->type))
		{
			Type* common = type_usual_arithmetic(left->type, right->type);
			node = new_binary(parser, kind, convert_to(parser, left, common), convert_to(parser, right, common),
			                  offset);
		}
		else if (left->type->kind == TY_PTR || right->type->kind == TY_PTR)
		{
			Type* pointer = left->type->kind == TY_PTR ? left->type : right->type;
			node = new_binary(parser, kind, convert_to(parser, left, pointer), convert_to(parser, right, pointer),
			                  offset);
		}
		else
		{
			diag_error(parser->diagnostics, "ddc.type.invalid-comparison", offset, "invalid operands to comparison");
			return new_error_node(parser, offset);
		}
		node->arith_type = node->lhs->type;
		node->type = type_int();
		return node;
	}
	default: break;
	}
	diag_error(parser->diagnostics, "ddc.internal.unsupported-binary-operator", offset, "unsupported binary operator");
	return new_error_node(parser, offset);
}

/* --------------------------------------------------- constant  expressions */

static int eval_const_addr(ConstEval* ce, Node* node, const char** symbol, long long* addend);
static int eval_const_real(ConstEval* ce, Node* node, double* out);

static int is_real_operand(const Node* node)
{
	return node != NULL && node->type != NULL && type_is_float(node->type);
}

/* Evaluates a constant used as a truth value, which may be floating. */
static int eval_const_truth(ConstEval* ce, Node* node, int* truth)
{
	if (is_real_operand(node))
	{
		double real;
		if (!eval_const_real(ce, node, &real)) return 0;
		*truth = real != 0.0;
	}
	else if (node != NULL && node->type != NULL && node->type->kind == TY_PTR)
	{
		/* The address of an object or function is never null. */
		const char* symbol;
		long long address;
		if (!eval_const_addr(ce, node, &symbol, &address)) return 0;
		*truth = symbol != NULL || address != 0;
	}
	else
	{
		long long value;
		if (!eval_const(ce, node, &value)) return 0;
		*truth = value != 0;
	}
	return 1;
}

/* Converts a floating constant to an integer the way cvttsd2si does: out of
   range values, which C leaves undefined, become the integer indefinite. */
static long long real_to_integer(double real, const Type* type)
{
	if (type != NULL && type->kind == TY_BOOL) return real != 0.0;
	if (type != NULL && type->is_unsigned && real >= 9223372036854775808.0 && real < 18446744073709551616.0)
	{
		return (long long)(unsigned long long)real;
	}
	if (!(real > -9223372036854775809.0 && real < 9223372036854775808.0))
	{
		return -9223372036854775807LL - 1;
	}
	return (long long)real;
}

static int eval_const_raw(ConstEval* ce, Node* node, long long* out);

/* The result's width and signedness, which an operator's arithmetic is done at:
   the type its operands were converted to, as build_binary arranges. */
static int node_bits(const Node* node)
{
	return node->type != NULL ? node->type->size * 8 : 64;
}

static int node_is_unsigned(const Node* node)
{
	return node->type != NULL && node->type->is_unsigned;
}

/* Settles a shift or division. A fault is reported to the evaluation's sink,
   if it has one, and the operation evaluates to 0 so the rest can go on. */
static int constant_result(ConstEval* ce, const Node* node, ConstFault fault, long long* out)
{
	if (fault != CONST_OK)
	{
		if (ce->report != NULL) const_report(ce->report, fault, node->kind == ND_MOD, node_bits(node), node->offset);
		ce->faulted = 1;
		*out = 0;
	}
	return 1;
}

/* Evaluates an integer constant expression. Each step is computed in 64 bits
   and then reduced to the node's own type, as the arithmetic is in C: ~0u is
   0xFFFFFFFF rather than -1, so (~0u >> 1) is INT_MAX. */
static int eval_const(ConstEval* ce, Node* node, long long* out)
{
	if (!eval_const_raw(ce, node, out)) return 0;
	if (node->type != NULL && node->type->kind == TY_BOOL)
	{
		*out = *out != 0;
	}
	else if (node->type != NULL && type_is_integer(node->type))
	{
		*out = const_reduce((unsigned long long)*out, node->type->size * 8, node->type->is_unsigned);
	}
	return 1;
}

/* A faulted expression is not a constant for a query. Its operation stays in the
   tree, so lowering reports it instead of a folded value hiding the fault. */
static int query_constant(Node* node, long long* out)
{
	ConstEval query = {NULL, 0};
	return eval_const(&query, node, out) && !query.faulted;
}

static int eval_const_raw(ConstEval* ce, Node* node, long long* out)
{
	long long left = 0;
	long long right = 0;
	int truth = 0;
	const char* symbol;
	if (node == NULL) return 0;
	switch (node->kind)
	{
	case ND_ADDR:
		/* An integer only when no object is involved: `&((struct S*)0)->m`. */
		if (!eval_const_addr(ce, node, &symbol, &left) || symbol != NULL) return 0;
		*out = left;
		return 1;
	case ND_NUM: *out = node->int_value; return 1;
	case ND_FNUM: *out = (long long)node->float_value; return 1;
	case ND_VAR:
		if (node->var != NULL && node->var->kind == OBJ_ENUM_CONST)
		{
			*out = node->var->enum_value;
			return 1;
		}
		return 0;
	case ND_CAST:
	{
		long long value;
		if (is_real_operand(node->lhs))
		{
			double real;
			if (!eval_const_real(ce, node->lhs, &real)) return 0;
			value = real_to_integer(real, node->type);
		}
		else if (node->type != NULL && node->type->kind == TY_BOOL)
		{
			if (!eval_const_truth(ce, node->lhs, &truth)) return 0;
			value = truth;
		}
		else if (!eval_const(ce, node->lhs, &value))
		{
			return 0;
		}
		if (node->type != NULL && node->type->kind == TY_BOOL)
		{
			value = value != 0;
		}
		else if (node->type != NULL && type_is_integer(node->type))
		{
			value = const_reduce((unsigned long long)value, node->type->size * 8, node->type->is_unsigned);
		}
		*out = value;
		return 1;
	}
	case ND_NEG:
		if (!eval_const(ce, node->lhs, &left)) return 0;
		*out = (long long)(0ull - (unsigned long long)left);
		return 1;
	case ND_BITNOT:
		if (!eval_const(ce, node->lhs, &left)) return 0;
		*out = ~left;
		return 1;
	case ND_NOT:
		if (!eval_const_truth(ce, node->lhs, &truth)) return 0;
		*out = truth ? 0 : 1;
		return 1;
	case ND_COND:
		if (!eval_const_truth(ce, node->cond, &truth)) return 0;
		return eval_const(ce, truth ? node->then_arm : node->else_arm, out);
	case ND_LOGAND:
	case ND_LOGOR:
	{
		int other = 0;
		if (!eval_const_truth(ce, node->lhs, &truth)) return 0;
		if (node->kind == ND_LOGAND && !truth)
		{
			*out = 0;
			return 1;
		}
		if (node->kind == ND_LOGOR && truth)
		{
			*out = 1;
			return 1;
		}
		if (!eval_const_truth(ce, node->rhs, &other)) return 0;
		*out = other ? 1 : 0;
		return 1;
	}
	default: break;
	}

	if (node->lhs == NULL || node->rhs == NULL) return 0;
	if (node->kind != ND_COMMA && (is_real_operand(node->lhs) || is_real_operand(node->rhs)))
	{
		double a;
		double b;
		if (!eval_const_real(ce, node->lhs, &a) || !eval_const_real(ce, node->rhs, &b))
		{
			return 0;
		}
		/* Only a comparison of floating operands has an integer value; other
		   floating arithmetic reaches an integer only through a cast. */
		switch (node->kind)
		{
		case ND_EQ: *out = a == b; return 1;
		case ND_NE: *out = a != b; return 1;
		case ND_LT: *out = a < b; return 1;
		case ND_LE: *out = a <= b; return 1;
		default: return 0;
		}
	}
	if (node->kind != ND_COMMA && node->lhs->type != NULL && node->lhs->type->kind == TY_PTR &&
	    node->rhs->type != NULL && node->rhs->type->kind == TY_PTR)
	{
		/* Two addresses compare or subtract as constants when they lie in the
		   same object; different objects are only known to be unequal. */
		const char* other;
		if (!eval_const_addr(ce, node->lhs, &symbol, &left) || !eval_const_addr(ce, node->rhs, &other, &right))
			return 0;
		if ((symbol == NULL) != (other == NULL) || (symbol != NULL && strcmp(symbol, other) != 0))
		{
			if ((node->kind != ND_EQ && node->kind != ND_NE) || (symbol != NULL && other != NULL)) return 0;
			if ((symbol == NULL ? left : right) != 0) return 0;
			*out = node->kind == ND_NE;
			return 1;
		}
	}
	else
	{
		if (!eval_const(ce, node->lhs, &left)) return 0;
		if (!eval_const(ce, node->rhs, &right)) return 0;
	}
	{
		int is_unsigned = node->lhs->type != NULL && node->lhs->type->is_unsigned;
		switch (node->kind)
		{
		case ND_ADD: *out = (long long)((unsigned long long)left + (unsigned long long)right); return 1;
		case ND_SUB: *out = (long long)((unsigned long long)left - (unsigned long long)right); return 1;
		case ND_MUL: *out = (long long)((unsigned long long)left * (unsigned long long)right); return 1;
		case ND_DIV:
		case ND_MOD:
			return constant_result(ce, node,
			                       const_divide(left, right, node_bits(node), node_is_unsigned(node),
			                                    node->kind == ND_MOD, out),
			                       out);
		case ND_BITAND: *out = left & right; return 1;
		case ND_BITOR: *out = left | right; return 1;
		case ND_BITXOR: *out = left ^ right; return 1;
		case ND_SHL:
		case ND_SHR:
			return constant_result(ce, node,
			                       const_shift(left, right, node_bits(node), node_is_unsigned(node),
			                                   node->kind == ND_SHL, out),
			                       out);
		case ND_EQ: *out = left == right; return 1;
		case ND_NE: *out = left != right; return 1;
		case ND_LT:
			*out = is_unsigned ? ((unsigned long long)left < (unsigned long long)right) : (left < right);
			return 1;
		case ND_LE:
			*out = is_unsigned ? ((unsigned long long)left <= (unsigned long long)right) : (left <= right);
			return 1;
		case ND_COMMA: *out = right; return 1;
		default: return 0;
		}
	}
}

/* Evaluates an arithmetic constant expression in floating point. A float-typed
   step is rounded to float, which matches evaluating it in float itself: double
   has more than twice float's precision, so the double rounding is exact. */
static int eval_const_real(ConstEval* ce, Node* node, double* out)
{
	double left = 0.0;
	double right = 0.0;
	int truth = 0;
	if (node == NULL || node->type == NULL) return 0;
	if (!type_is_float(node->type))
	{
		long long value;
		if (!eval_const(ce, node, &value)) return 0;
		*out = node->type->is_unsigned ? (double)(unsigned long long)value : (double)value;
		return 1;
	}
	switch (node->kind)
	{
	case ND_FNUM: left = node->float_value; break;
	case ND_CAST:
		if (!eval_const_real(ce, node->lhs, &left)) return 0;
		break;
	case ND_NEG:
		if (!eval_const_real(ce, node->lhs, &left)) return 0;
		left = -left;
		break;
	case ND_ADD:
	case ND_SUB:
	case ND_MUL:
	case ND_DIV:
		if (!eval_const_real(ce, node->lhs, &left) || !eval_const_real(ce, node->rhs, &right))
		{
			return 0;
		}
		if (node->kind == ND_ADD)
		{
			left = left + right;
		}
		else if (node->kind == ND_SUB)
		{
			left = left - right;
		}
		else if (node->kind == ND_MUL)
		{
			left = left * right;
		}
		else
		{
			left = left / right;
		}
		break;
	case ND_COND:
		if (!eval_const_truth(ce, node->cond, &truth)) return 0;
		return eval_const_real(ce, truth ? node->then_arm : node->else_arm, out);
	case ND_COMMA: return eval_const_real(ce, node->rhs, out);
	default: return 0;
	}
	if (node->type->kind == TY_FLOAT) left = (double)(float)left;
	*out = left;
	return 1;
}

/* The address of an lvalue: a global object, or an element or member reached from
   one. A local has no link-time address. */
static int eval_const_lvalue(ConstEval* ce, Node* lvalue, const char** symbol, long long* addend)
{
	if (lvalue == NULL) return 0;
	if (lvalue->kind == ND_VAR && lvalue->var != NULL && lvalue->var->kind != OBJ_LOCAL)
	{
		*symbol = lvalue->var->name;
		*addend = 0;
		return 1;
	}
	/* `&array[2]` is `&*(array + 2)`: the address operand itself. */
	if (lvalue->kind == ND_DEREF) return eval_const_addr(ce, lvalue->lhs, symbol, addend);
	if (lvalue->kind == ND_MEMBER)
	{
		const char* base_symbol;
		long long base_addend;
		if (!eval_const_lvalue(ce, lvalue->lhs, &base_symbol, &base_addend)) return 0;
		*symbol = base_symbol;
		*addend = base_addend + lvalue->member->offset;
		return 1;
	}
	return 0;
}

/* Recognises `&global`, `array`, `function` and offsets thereof, and an address
   given as a number, for which the symbol is NULL. */
static int eval_const_addr(ConstEval* ce, Node* node, const char** symbol, long long* addend)
{
	int truth;
	if (node == NULL) return 0;
	switch (node->kind)
	{
	case ND_ADDR: return eval_const_lvalue(ce, node->lhs, symbol, addend);
	case ND_VAR:
		if (node->var != NULL && node->var->kind != OBJ_LOCAL &&
		    (node->type->kind == TY_ARRAY || node->type->kind == TY_FUNC))
		{
			*symbol = node->var->name;
			*addend = 0;
			return 1;
		}
		return 0;
	case ND_CAST:
		if (node->type->kind == TY_BOOL || is_real_operand(node->lhs)) break;
		if (!eval_const_addr(ce, node->lhs, symbol, addend)) return 0;
		if (*symbol == NULL && type_is_integer(node->type))
		{
			*addend = const_reduce((unsigned long long)*addend, node->type->size * 8, node->type->is_unsigned);
		}
		return 1;
	case ND_COND:
		if (!eval_const_truth(ce, node->cond, &truth)) return 0;
		return eval_const_addr(ce, truth ? node->then_arm : node->else_arm, symbol, addend);
	case ND_ADD:
	case ND_SUB:
	{
		long long value;
		if (is_real_operand(node)) return 0;
		if (eval_const_addr(ce, node->lhs, symbol, addend) && eval_const(ce, node->rhs, &value))
		{
			*addend += node->kind == ND_ADD ? value : -value;
			return 1;
		}
		if (node->kind == ND_ADD && eval_const_addr(ce, node->rhs, symbol, addend) && eval_const(ce, node->lhs, &value))
		{
			*addend += value;
			return 1;
		}
		return 0;
	}
	default: break;
	}
	*symbol = NULL;
	return eval_const(ce, node, addend);
}

/* Parses a constant expression. One that faults has been reported already, so it
   gets no second error: it is recovered as 0. */
static long long parse_const_expression(Parser* parser)
{
	int offset = peek(parser)->offset;
	Node* node = parse_conditional(parser);
	long long value = 0;
	ConstEval ce = {parser->diagnostics, 0};
	if (!node->is_error && node->type != NULL && !type_is_integer(node->type))
	{
		diag_error(parser->diagnostics, "ddc.sema.expected-constant", offset,
		           "expected an integer constant expression");
		return 0;
	}
	if (!eval_const(&ce, node, &value) && !ce.faulted)
	{
		diag_error(parser->diagnostics, "ddc.sema.expected-constant", offset, "expected a constant expression");
	}
	return value;
}

/* For the code generator: whether node is an integer constant expression, and
   whether it holds an operation C leaves undefined, which the caller reports or
   has reported. Nothing is reported here. */
int parse_constant_integer(Node* node, long long* value, int* faulted)
{
	ConstEval ce = {NULL, 0};
	int constant = eval_const(&ce, node, value);
	*faulted = ce.faulted;
	return constant;
}

/* As parse_constant_integer, for a truth value, which may be floating. */
int parse_constant_truth(Node* node, int* truth, int* faulted)
{
	ConstEval ce = {NULL, 0};
	int constant = eval_const_truth(&ce, node, truth);
	*faulted = ce.faulted;
	return constant;
}

/* alignas(constant-expression) or alignas(type-name), C23 6.7.5. The strictest
   request on one declaration wins, up to the target's limit: on Windows the
   stack frame is kept 16-byte aligned and both backends align data sections to
   16, and on DOS the stack is aligned to a word. */
static void parse_alignment_specifier(Parser* parser, Storage* storage)
{
	int offset = peek(parser)->offset;
	int limit = target_model()->max_align;
	long long requested = 0;
	advance(parser);
	if (!at(parser, T_LPAREN))
	{
		diag_error(parser->diagnostics, "ddc.parse.expected-token", peek(parser)->offset,
		           "expected '(' after 'alignas'");
		return;
	}
	nest_enter(parser, peek(parser)->offset);
	advance(parser);
	if (is_typename(parser, 0))
	{
		Type* type = parse_type_name(parser);
		requested = type != NULL && type->align > 0 ? type->align : 1;
	}
	else
	{
		requested = parse_const_expression(parser);
	}
	expect(parser, T_RPAREN);
	nest_leave(parser);
	/* alignas(0) is required to have no effect at all. */
	if (requested == 0) return;
	if (requested < 0 || (requested & (requested - 1)) != 0)
	{
		diag_error(parser->diagnostics, "ddc.sema.invalid-alignment", offset,
		           "alignment %lld is not a positive power of two", requested);
		return;
	}
	if (requested > limit)
	{
		diag_error(parser->diagnostics, "ddc.limit.over-alignment", offset,
		           "alignment %lld is stricter than the %d bytes ddc can guarantee", requested, limit);
		return;
	}
	if (storage == NULL)
	{
		diag_error(parser->diagnostics, "ddc.sema.unexpected-alignas", offset, "'alignas' is not permitted here");
		return;
	}
	if ((int)requested > storage->alignment) storage->alignment = (int)requested;
}

/* Checks an alignas request against the declared type and reports the value to
   use. Alignment belongs to the declaration rather than the type — a shared
   struct type must stay the one its tag names — so the caller records it on the
   object or member it declares. Returns 0 when nothing was requested. */
static int checked_alignment(Parser* parser, Type* type, const Storage* storage, int offset)
{
	if (storage->alignment == 0 || type == NULL) return 0;
	if (type->kind == TY_FUNC)
	{
		diag_error(parser->diagnostics, "ddc.sema.unexpected-alignas", offset,
		           "'alignas' cannot be applied to a function");
		return 0;
	}
	if (storage->is_typedef)
	{
		diag_error(parser->diagnostics, "ddc.sema.unexpected-alignas", offset,
		           "'alignas' cannot be applied to a typedef");
		return 0;
	}
	if (storage->alignment < type->align)
	{
		diag_error(parser->diagnostics, "ddc.sema.alignment-too-weak", offset,
		           "alignment %d is weaker than the %d bytes '%s' requires", storage->alignment, type->align,
		           describe(parser, type));
		return 0;
	}
	return storage->alignment;
}

/* -------------------------------------------------------------- type names */

static int is_typename(Parser* parser, int lookahead)
{
	Token* token = peek_ahead(parser, lookahead);
	switch (token->kind)
	{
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
	case T_LBRACKET: return peek_ahead(parser, lookahead + 1)->kind == T_LBRACKET;
	case T_IDENT:
	{
		VarScope* entry = scope_lookup(parser, token->text);
		if (strcmp(token->text, "_Noreturn") == 0) return 1;
		return entry != NULL && entry->type_def != NULL;
	}
	default: return 0;
	}
}

static void report_tag_conflict(Parser* parser, const char* tag, int offset)
{
	diag_error(parser->diagnostics, "ddc.sema.conflicting-declaration", offset,
	           "'%s' is already the tag of a different kind of type", tag);
}

/* Whether two definitions of a record have the same members. A tagged record
   inside them is known by its tag, which is what lets a member point back to
   the record being compared. */
static int same_member_type(const Type* left, const Type* right);

static int same_members(const Type* left, const Type* right)
{
	const Member* a = left->members;
	const Member* b = right->members;
	if (left->size != right->size || left->member_count != right->member_count) return 0;
	for (; a != NULL && b != NULL; a = a->next, b = b->next)
	{
		if ((a->name == NULL) != (b->name == NULL) || (a->name != NULL && strcmp(a->name, b->name) != 0)) return 0;
		if (a->offset != b->offset || !same_member_type(a->type, b->type)) return 0;
	}
	return a == NULL && b == NULL;
}

static int same_member_type(const Type* left, const Type* right)
{
	if (type_equal(left, right)) return 1;
	if (left->kind != right->kind || left->is_const != right->is_const || left->is_volatile != right->is_volatile)
	{
		return 0;
	}
	if (left->kind == TY_PTR) return same_member_type(left->base, right->base);
	if (left->kind == TY_ARRAY) return left->length == right->length && same_member_type(left->base, right->base);
	if (!type_is_record(left)) return 0;
	if (left->tag != NULL && right->tag != NULL) return strcmp(left->tag, right->tag) == 0;
	return left->tag == NULL && right->tag == NULL && same_members(left, right);
}

static Type* parse_struct_or_union(Parser* parser, TypeKind kind)
{
	int keyword_offset = peek(parser)->offset;
	int pack = peek(parser)->pack;
	const char* tag = NULL;
	Type* type = NULL;
	Type* previous = NULL;
	advance(parser);
	/* C23 6.7.2.1: `struct [[attributes]] tag { ... }`. */
	if (at_attribute_start(parser)) parse_attribute_specifiers(parser, NULL);
	if (at(parser, T_IDENT)) tag = advance(parser)->text;

	if (tag != NULL && !at(parser, T_LBRACE))
	{
		/* `struct S;` declares the tag in this scope, hiding an outer one. */
		Type* found = scope_lookup_tag(parser, tag, at(parser, T_SEMI));
		if (found != NULL && found->kind == kind) return found;
		if (found != NULL) report_tag_conflict(parser, tag, keyword_offset);
		type = type_new_record(parser->arena, kind, tag);
		scope_declare_tag(parser, tag, type);
		return type;
	}

	if (tag != NULL)
	{
		Type* found = scope_lookup_tag(parser, tag, 1);
		if (found != NULL && found->kind != kind)
		{
			report_tag_conflict(parser, tag, keyword_offset);
		}
		else if (found != NULL && !found->is_complete)
		{
			type = found;
		}
		else
		{
			previous = found;
		}
	}
	if (type == NULL)
	{
		type = type_new_record(parser->arena, kind, tag);
		if (tag != NULL) scope_declare_tag(parser, tag, type);
	}

	if (!at(parser, T_LBRACE))
	{
		/* Neither a tag nor a member list: report it once and leave the
		   incomplete record, since no member list follows to recover in. */
		diag_error(parser->diagnostics, "ddc.parse.expected-token", peek(parser)->offset,
		           "expected a tag or '{' after '%s'", kind == TY_STRUCT ? "struct" : "union");
		return type;
	}
	nest_enter(parser, peek(parser)->offset);
	expect(parser, T_LBRACE);
	{
		Member* tail = NULL;
		int index = 0;
		while (!at(parser, T_RBRACE) && !at(parser, T_EOF))
		{
			Storage storage;
			Type* base;
			int before = parser->pos;
			int errors = parser->diagnostics->error_count;
			memset(&storage, 0, sizeof(storage));
			base = parse_declspec(parser, &storage);
			if (accept_declaration_end(parser))
			{
				int specifier = before;
				TokenKind first;
				while (parser->tokens->tokens[specifier].kind == T_KW_CONST ||
				       parser->tokens->tokens[specifier].kind == T_KW_VOLATILE)
				{
					specifier += 1;
				}
				first = parser->tokens->tokens[specifier].kind;
				if (storage.is_noreturn)
				{
					diag_error(parser->diagnostics, "ddc.sema.invalid-noreturn", storage.noreturn_offset,
					           "'noreturn' applies only to functions");
				}
				/* C11 anonymous struct or union: an untagged record specified
				   here without a declarator is a member whose own members are
				   reached as if they were this record's. */
				if (base != NULL && type_is_record(base) && base->tag == NULL &&
				    (first == T_KW_STRUCT || first == T_KW_UNION))
				{
					Member* member = (Member*)arena_alloc(parser->arena, sizeof(Member));
					member->type = base;
					member->index = index;
					index += 1;
					if (tail == NULL)
					{
						type->members = member;
					}
					else
					{
						tail->next = member;
					}
					tail = member;
					type->member_count += 1;
				}
				continue;
			}
			for (;;)
			{
				const char* name = NULL;
				int name_offset = peek(parser)->offset;
				Type* member_type = parse_declarator(parser, base, &name, &name_offset, &storage);
				Member* member = (Member*)arena_alloc(parser->arena, sizeof(Member));
				const Type* element = member_type != NULL && member_type->kind == TY_ARRAY ? member_type->base
				                                                                           : member_type;
				/* A member's type must be complete (C 6.7.2.1p3), above all not
				   the record being defined: brace elision would descend into
				   it for ever. An array of unknown size may end the list. */
				if (element != NULL && name != NULL &&
				    (!element->is_complete || element->kind == TY_FUNC || element->kind == TY_VOID))
				{
					diag_error(parser->diagnostics, "ddc.sema.incomplete-member", name_offset,
					           "member '%s' has incomplete type '%s'", name, describe(parser, member_type));
					member_type = type_int();
				}
				if (storage.is_noreturn)
				{
					diag_error(parser->diagnostics, "ddc.sema.invalid-noreturn", storage.noreturn_offset,
					           "'noreturn' applies only to functions");
				}
				member->align = checked_alignment(parser, member_type, &storage, name_offset);
				if (accept(parser, T_COLON))
				{
					diag_error(parser->diagnostics, "ddc.limit.bit-fields", name_offset,
					           "bit-fields are not supported");
					parse_const_expression(parser);
				}
				member->type = member_type;
				member->name = name;
				member->index = index;
				index += 1;
				if (tail == NULL)
				{
					type->members = member;
				}
				else
				{
					tail->next = member;
				}
				tail = member;
				type->member_count += 1;
				if (!accept(parser, T_COMMA)) break;
			}
			if (parser->diagnostics->error_count != errors && !at(parser, T_SEMI))
			{
				/* The member has been reported; skip to its ';' or the end of
				   the list rather than also reporting the ';' as missing. */
				while (!at(parser, T_SEMI) && !at(parser, T_RBRACE) && !at(parser, T_EOF))
				{
					advance(parser);
				}
				accept(parser, T_SEMI);
			}
			else
			{
				expect_terminator(parser, errors);
			}
			/* A member that could not be parsed at all has been reported;
			   step past it so the list always makes progress. */
			if (parser->pos == before) advance(parser);
		}
		expect(parser, T_RBRACE);
	}
	nest_leave(parser);
	if (!type_finish_record(type, pack))
	{
		diag_error(parser->diagnostics, "ddc.limit.object-size", keyword_offset,
		           "'%s' is larger than %d bytes, which is ddc's limit", describe(parser, type), INT_MAX);
	}
	if (previous != NULL)
	{
		/* C23 6.7.3.4 lets a scope define a record again with the same members,
		   and it is then the same type. */
		if (same_members(previous, type))
		{
			scope_declare_tag(parser, tag, previous);
			return previous;
		}
		diag_error(parser->diagnostics, "ddc.sema.redefinition", keyword_offset, "redefinition of '%s'",
		           describe(parser, type));
	}
	if (type->member_count == 0)
	{
		diag_warning(parser->diagnostics, "ddc.sema.empty-record", "empty-record", keyword_offset,
		             "empty struct or union");
	}
	return type;
}

/* Whether an enumerator's value is representable in the enumeration's type: its
   fixed underlying type, or else int. C23 lets such an enumeration widen; ddc
   keeps it at int and, as before, reads a value above INT_MAX by its bit
   pattern. `is_big` marks a value of 2^63 or more, held in `value` as its
   64-bit pattern. */
static int enum_value_fits(const Type* fixed, long long value, int is_big)
{
	int bits;
	if (fixed == NULL)
	{
		bits = type_int()->size * 8;
		return !is_big && value >= -(1LL << (bits - 1)) && value <= (long long)((1ull << bits) - 1ull);
	}
	if (fixed->kind == TY_BOOL) return !is_big && (value == 0 || value == 1);
	bits = fixed->size * 8;
	if (fixed->is_unsigned)
	{
		if (bits >= 64) return is_big || value >= 0;
		return !is_big && value >= 0 && value <= (long long)((1ull << bits) - 1ull);
	}
	if (is_big) return 0;
	if (bits >= 64) return 1;
	return value >= -(1LL << (bits - 1)) && value <= (1LL << (bits - 1)) - 1;
}

static Type* parse_enum(Parser* parser)
{
	const char* tag = NULL;
	Type* type;
	Type* fixed = NULL;
	int keyword_offset = peek(parser)->offset;
	advance(parser);
	/* C23 6.7.2.2: `enum [[attributes]] tag : type { ... }`. */
	if (at_attribute_start(parser)) parse_attribute_specifiers(parser, NULL);
	if (at(parser, T_IDENT)) tag = advance(parser)->text;
	/* C23 allows a fixed underlying type: `enum E : unsigned char { ... }`. A
	   ':' before anything but a type is a bit-field's. */
	if (at(parser, T_COLON) && is_typename(parser, 1))
	{
		nest_enter(parser, peek(parser)->offset);
		advance(parser);
		fixed = parse_type_name(parser);
		nest_leave(parser);
		if (fixed != NULL && !type_is_integer(fixed))
		{
			diag_error(parser->diagnostics, "ddc.sema.enum-underlying-type", peek(parser)->offset,
			           "the underlying type of an enumeration must be an integer type");
			fixed = NULL;
		}
	}
	if (tag != NULL && !at(parser, T_LBRACE))
	{
		Type* found = scope_lookup_tag(parser, tag, 0);
		if (found != NULL && found->kind == TY_ENUM) return found;
		if (found != NULL) report_tag_conflict(parser, tag, keyword_offset);
	}
	type = NULL;
	if (tag != NULL && fixed != NULL)
	{
		/* The list completing an earlier `enum E : T;` belongs to that type,
		   so objects declared in between keep the same type. */
		Type* found = scope_lookup_tag(parser, tag, 1);
		if (found != NULL && found->kind == TY_ENUM && found->awaits_enumerators && found->size == fixed->size &&
		    found->is_unsigned == fixed->is_unsigned)
		{
			type = found;
			type->awaits_enumerators = 0;
		}
	}
	if (type == NULL)
	{
		type = type_new_enum(parser->arena, tag);
		if (fixed != NULL)
		{
			type->size = fixed->size;
			type->align = fixed->align;
			type->is_unsigned = fixed->is_unsigned;
			type->has_fixed_underlying = 1;
			type->underlying = fixed;
		}
		if (tag != NULL) scope_declare_tag(parser, tag, type);
	}

	if (fixed != NULL && tag != NULL && at(parser, T_SEMI))
	{
		/* C23 `enum E : T;` declares the enumeration without its list; with
		   the underlying type known it is already complete. */
		type->is_complete = 1;
		type->awaits_enumerators = 1;
		type_complete_copies(type);
		return type;
	}
	if (!at(parser, T_LBRACE))
	{
		/* Without a list there is nothing to recover in: report it once and
		   leave the enumeration incomplete. */
		expect_with_fix(parser, T_LBRACE, 0);
		return type;
	}
	nest_enter(parser, peek(parser)->offset);
	expect(parser, T_LBRACE);
	{
		long long next_value = 0;
		int is_big = 0;  /* next_value holds a value of 2^63 or more as its bit pattern */
		int wrapped = 0; /* the implicit value went past 2^64 - 1 */
		int malformed = 0;
		while (!at(parser, T_RBRACE) && !at(parser, T_EOF))
		{
			Token* name_token = expect(parser, T_IDENT);
			Obj* constant;
			if (name_token->kind != T_IDENT)
			{
				/* Reported already; resume after the list. */
				while (!at(parser, T_RBRACE) && !at(parser, T_SEMI) && !at(parser, T_EOF))
				{
					advance(parser);
				}
				malformed = 1;
				break;
			}
			if (accept(parser, T_ASSIGN))
			{
				int value_offset = peek(parser)->offset;
				Node* value = parse_conditional(parser);
				wrapped = 0;
				if (value->is_error)
				{
					next_value = 0;
				}
				else if (value->type != NULL && !type_is_integer(value->type))
				{
					/* eval_const would truncate 1.5 to 1 without a word. */
					diag_error(parser->diagnostics, "ddc.sema.expected-constant", value_offset,
					           "an enumerator's value must be an integer constant expression");
				}
				else
				{
					ConstEval ce = {parser->diagnostics, 0};
					if (!eval_const(&ce, value, &next_value) && !ce.faulted)
					{
						diag_error(parser->diagnostics, "ddc.sema.expected-constant", value_offset,
						           "expected a constant expression");
					}
				}
				is_big = !value->is_error && value->type != NULL && value->type->is_unsigned &&
				         value->type->size == 8 && next_value < 0;
			}
			if (wrapped || !enum_value_fits(fixed, next_value, is_big))
			{
				if (fixed != NULL)
				{
					diag_error(parser->diagnostics, "ddc.sema.enum-value-range", name_token->offset,
					           "the value of enumerator '%s' is outside the range of '%s'", name_token->text,
					           describe(parser, fixed));
				}
				else
				{
					diag_error(parser->diagnostics, "ddc.sema.enum-value-range", name_token->offset,
					           "the value of enumerator '%s' does not fit in %d bits; give the "
					           "enumeration a fixed underlying type such as 'long long'",
					           name_token->text, type_int()->size * 8);
				}
			}
			if (scope_lookup_local(parser, name_token->text) != NULL)
			{
				diag_error(parser->diagnostics, "ddc.sema.redeclaration", name_token->offset, "redeclaration of '%s'",
				           name_token->text);
			}
			constant = new_object(parser, OBJ_ENUM_CONST, name_token->text, type, name_token->offset);
			constant->enum_value = next_value;
			scope_declare(parser, name_token->text)->var = constant;
			/* The next implicit value, counted without signed overflow: past
			   LLONG_MAX it is 2^63 and up, and past 2^64 - 1 nothing holds it. */
			next_value = (long long)((unsigned long long)next_value + 1ull);
			if (!is_big && next_value == -9223372036854775807LL - 1)
			{
				is_big = 1;
			}
			else if (is_big && next_value == 0)
			{
				is_big = 0;
				wrapped = 1;
			}
			if (accept(parser, T_COMMA)) continue;
			if (at(parser, T_RBRACE)) break;
			if (at(parser, T_IDENT))
			{
				/* `A B`: the ',' between two enumerators is missing. */
				expect(parser, T_COMMA);
				continue;
			}
			diag_error(parser->diagnostics, "ddc.parse.expected-token", peek(parser)->offset,
			           "expected ',' or '}' in an enumerator list but found '%s'",
			           token_kind_name(current_kind(parser)));
			while (!at(parser, T_RBRACE) && !at(parser, T_SEMI) && !at(parser, T_EOF))
			{
				advance(parser);
			}
			malformed = 1;
			break;
		}
		if (malformed)
		{
			accept(parser, T_RBRACE);
		}
		else
		{
			expect(parser, T_RBRACE);
		}
	}
	nest_leave(parser);
	type->is_complete = 1;
	type_complete_copies(type);
	return type;
}

/* C23 attribute sequences. Unknown attributes must be ignored rather than
   rejected, so they are reported under an opt-out warning group instead. */
static int at_attribute_start(Parser* parser)
{
	return at(parser, T_LBRACKET) && peek_ahead(parser, 1)->kind == T_LBRACKET;
}

static void parse_attribute_specifiers(Parser* parser, Storage* storage)
{
	while (at_attribute_start(parser))
	{
		int depth = 0;
		int parens = 0;
		advance(parser);
		advance(parser);
		depth = 2;
		while (depth > 0 && !at(parser, T_EOF))
		{
			if (at(parser, T_LBRACKET))
			{
				depth += 1;
			}
			else if (at(parser, T_RBRACKET))
			{
				depth -= 1;
			}
			else if (at(parser, T_LPAREN))
			{
				parens += 1;
			}
			else if (at(parser, T_RPAREN) && parens > 0)
			{
				parens -= 1;
			}
			else if (depth == 2 && parens == 0 && at(parser, T_IDENT))
			{
				const char* name = peek(parser)->text;
				int offset = peek(parser)->offset;
				/* A `vendor::name` attribute is entirely vendor-specific, so
				   consume both halves without complaining about the name. */
				if (peek_ahead(parser, 1)->kind == T_COLON && peek_ahead(parser, 2)->kind == T_COLON)
				{
					advance(parser);
					advance(parser);
					advance(parser);
					if (at(parser, T_IDENT)) advance(parser);
					continue;
				}
				if (strcmp(name, "noreturn") == 0 || strcmp(name, "__noreturn__") == 0 ||
				    strcmp(name, "_Noreturn") == 0 || strcmp(name, "___Noreturn__") == 0)
				{
					if (storage != NULL)
					{
						storage->is_noreturn = 1;
						storage->noreturn_offset = offset;
					}
					else
					{
						diag_error(parser->diagnostics, "ddc.sema.invalid-noreturn", offset,
						           "'noreturn' applies only to a function declaration");
					}
					if (peek_ahead(parser, 1)->kind == T_LPAREN)
					{
						diag_error(parser->diagnostics, "ddc.sema.invalid-noreturn", offset,
						           "'noreturn' does not accept attribute arguments");
					}
				}
				else if (strcmp(name, "maybe_unused") == 0)
				{
					if (storage != NULL) storage->is_maybe_unused = 1;
				}
				else if (strcmp(name, "deprecated") != 0 && strcmp(name, "fallthrough") != 0 &&
				         strcmp(name, "nodiscard") != 0 && strcmp(name, "unsequenced") != 0 &&
				         strcmp(name, "reproducible") != 0)
				{
					diag_warning(parser->diagnostics, "ddc.sema.unknown-attribute", "attributes", offset,
					             "unknown attribute '%s' ignored", name);
				}
			}
			advance(parser);
		}
	}
}

/* Whether a multiset of basic type specifiers names a type (C17 6.7.2p2).
   `long double` is accepted and read as double, as MSVC does. */
static int basic_specifiers_valid(int void_count, int bool_count, int char_count, int short_count, int int_count,
                                  int long_count, int float_count, int double_count, int signed_count,
                                  int unsigned_count)
{
	int sign = signed_count + unsigned_count;
	int others = char_count + short_count + int_count + long_count + float_count + double_count;
	if (sign > 1) return 0;
	if (void_count) return void_count == 1 && bool_count + others + sign == 0;
	if (bool_count) return bool_count == 1 && others + sign == 0;
	if (float_count) return float_count == 1 && others == 1 && sign == 0;
	if (double_count)
	{
		return double_count == 1 && sign == 0 && others == 1 + long_count && long_count <= 1;
	}
	if (char_count) return char_count == 1 && others == 1;
	if (short_count) return short_count == 1 && int_count <= 1 && long_count == 0;
	if (long_count) return long_count <= 2 && int_count <= 1;
	return int_count <= 1;
}

static Type* parse_declspec(Parser* parser, Storage* storage)
{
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
	Type* named = NULL;
	const char* named_spelling = NULL; /* the typedef name that gave `named`, if any */
	int start_offset = peek(parser)->offset;
	int errors_at_start = parser->diagnostics->error_count;
	int saw_any = 0;
	StrBuf basic_spelled; /* the basic type specifiers as written, for diagnostics */
	int last_basic_offset = start_offset;

	sb_init(&basic_spelled);
	parser->declaration_ended = 0;
	for (;;)
	{
		TokenKind kind = current_kind(parser);
		if (at_attribute_start(parser))
		{
			parse_attribute_specifiers(parser, saw_any ? NULL : storage);
			saw_any = 1;
			continue;
		}
		if (kind == T_IDENT && strcmp(peek(parser)->text, "_Noreturn") == 0)
		{
			if (storage != NULL)
			{
				storage->is_noreturn = 1;
				storage->noreturn_offset = peek(parser)->offset;
			}
			else
			{
				diag_error(parser->diagnostics, "ddc.sema.invalid-noreturn", peek(parser)->offset,
				           "'_Noreturn' applies only to a function declaration");
			}
			advance(parser);
			saw_any = 1;
			continue;
		}
		if (kind == T_KW_TYPEDEF || kind == T_KW_STATIC || kind == T_KW_EXTERN || kind == T_KW_AUTO ||
		    kind == T_KW_REGISTER || kind == T_KW_INLINE || kind == T_KW_CONSTEXPR)
		{
			if (storage == NULL)
			{
				diag_error(parser->diagnostics, "ddc.sema.unexpected-storage-class", peek(parser)->offset,
				           "storage class is not allowed here");
			}
			else if (kind == T_KW_TYPEDEF)
			{
				storage->is_typedef = 1;
			}
			else if (kind == T_KW_STATIC)
			{
				storage->is_static = 1;
			}
			else if (kind == T_KW_EXTERN)
			{
				storage->is_extern = 1;
			}
			else if (kind == T_KW_INLINE)
			{
				storage->is_inline = 1;
			}
			else if (kind == T_KW_CONSTEXPR)
			{
				/* A constexpr object is a named constant: const, and required
				   to have a constant initialiser. */
				storage->is_constexpr = 1;
				is_const = 1;
			}
			else if (kind == T_KW_AUTO)
			{
				storage->is_auto = 1;
			}
			advance(parser);
			saw_any = 1;
			continue;
		}
		if (kind == T_KW_CONST)
		{
			is_const = 1;
			advance(parser);
			saw_any = 1;
			continue;
		}
		if (kind == T_KW_VOLATILE)
		{
			is_volatile = 1;
			advance(parser);
			saw_any = 1;
			continue;
		}
		if (kind == T_KW_RESTRICT)
		{
			advance(parser);
			saw_any = 1;
			continue;
		}
		if (kind == T_KW_THREAD_LOCAL)
		{
			diag_error(parser->diagnostics, "ddc.limit.thread-local", peek(parser)->offset,
			           "thread-local storage is not supported");
			advance(parser);
			saw_any = 1;
			continue;
		}
		if (kind == T_KW_ALIGNAS)
		{
			parse_alignment_specifier(parser, storage);
			saw_any = 1;
			continue;
		}

		if (kind == T_KW_TYPEOF || kind == T_KW_TYPEOF_UNQUAL)
		{
			int unqualified = kind == T_KW_TYPEOF_UNQUAL;
			Type* result;
			if (named != NULL) break;
			advance(parser);
			nest_enter(parser, peek(parser)->offset);
			expect(parser, T_LPAREN);
			if (is_typename(parser, 0))
			{
				result = parse_type_name(parser);
			}
			else
			{
				/* The operand is unevaluated: the AST is built to resolve its
				   type and then discarded, so no code is generated for it. */
				Node* operand = parse_expression(parser);
				result = operand != NULL ? operand->type : type_int();
			}
			expect(parser, T_RPAREN);
			nest_leave(parser);
			if (result == NULL) result = type_int();
			if (unqualified && (result->is_const || result->is_volatile))
			{
				result = type_clone(parser->arena, result);
				result->is_const = 0;
				result->is_volatile = 0;
			}
			named = result;
			saw_any = 1;
			continue;
		}
		if (kind == T_KW_STRUCT || kind == T_KW_UNION)
		{
			if (named != NULL) break;
			named = parse_struct_or_union(parser, kind == T_KW_STRUCT ? TY_STRUCT : TY_UNION);
			saw_any = 1;
			continue;
		}
		if (kind == T_KW_ENUM)
		{
			if (named != NULL) break;
			named = parse_enum(parser);
			saw_any = 1;
			continue;
		}
		if (kind == T_IDENT)
		{
			VarScope* entry;
			if (named != NULL || void_count || bool_count || char_count || short_count || int_count || long_count ||
			    float_count || double_count || signed_count || unsigned_count)
			{
				break;
			}
			entry = scope_lookup(parser, peek(parser)->text);
			if (entry == NULL && peek_ahead(parser, 1)->kind == T_IDENT)
			{
				/* `itn x`: two names in a row can only be a type and a
				   declarator, so the first is a misspelt or missing type.
				   Reading it as int keeps `x` declared and quiet. */
				diag_error(parser->diagnostics, "ddc.parse.unknown-type-name", peek(parser)->offset,
				           "unknown type name '%s'", peek(parser)->text);
				named = type_int();
				advance(parser);
				saw_any = 1;
				continue;
			}
			if (entry == NULL || entry->type_def == NULL) break;
			named = entry->type_def;
			named_spelling = peek(parser)->text;
			advance(parser);
			saw_any = 1;
			continue;
		}

		switch (kind)
		{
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
			if (named != NULL)
			{
				Token* previous = &parser->tokens->tokens[parser->pos - 1];
				if (previous->kind == T_RBRACE &&
				    (named->kind == TY_STRUCT || named->kind == TY_UNION || named->kind == TY_ENUM))
				{
					/* `struct S { ... }` and then `int main(void)`: the ';'
					   ending the definition is missing, and the next
					   declaration starts here. */
					Diagnostic* diagnostic = diag_report(parser->diagnostics, DIAG_ERROR, "ddc.parse.expected-token",
					                                     NULL, diag_point(peek(parser)->offset),
					                                     "expected ';' after the definition of '%s'",
					                                     describe(parser, named));
					if (token_is_editable(previous))
					{
						DiagFix* fix = diag_fix(parser->diagnostics, diagnostic, "insert the missing ';'");
						diag_fix_insert(parser->diagnostics, fix, previous->offset + previous->length, ";");
					}
					parser->declaration_ended = 1;
					goto done;
				}
				/* After the struct, union or enum itself went wrong, this is
				   no news. */
				if (parser->diagnostics->error_count == errors_at_start)
				{
					diag_error(parser->diagnostics, "ddc.parse.invalid-type-specifiers", peek(parser)->offset,
					           "'%s' cannot be combined with '%s'",
					           peek(parser)->text != NULL ? peek(parser)->text : token_kind_name(kind),
					           named_spelling != NULL ? named_spelling : describe(parser, named));
				}
				advance(parser);
				continue;
			}
			if (basic_spelled.count > 0) sb_add(&basic_spelled, " ");
			sb_add(&basic_spelled, peek(parser)->text != NULL ? peek(parser)->text : token_kind_name(kind));
			last_basic_offset = peek(parser)->offset;
			break;
		default: break;
		}
		switch (kind)
		{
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
	if (named == NULL && basic_spelled.count > 0 &&
	    !basic_specifiers_valid(void_count, bool_count, char_count, short_count, int_count, long_count, float_count,
	                            double_count, signed_count, unsigned_count))
	{
		diag_error(parser->diagnostics, "ddc.parse.invalid-type-specifiers", last_basic_offset,
		           "'%s' is not a valid type", basic_spelled.data);
	}
	sb_free(&basic_spelled);
	if (!saw_any)
	{
		diag_error(parser->diagnostics, "ddc.parse.expected-type-specifier", start_offset, "expected a type specifier");
		return type_int();
	}

	/* C23 `auto x = expr;`. Reported as a distinct type so the declaration
	   parser knows to take the type from the initialiser instead. */
	if (storage != NULL && storage->is_auto && named == NULL && parser->options.standard >= LANG_C23 && !void_count &&
	    !bool_count && !char_count && !short_count && !int_count && !long_count && !float_count && !double_count &&
	    !signed_count && !unsigned_count)
	{
		return type_auto();
	}

	if (named != NULL)
	{
		return qualify(parser, named, is_const, is_volatile);
	}

	{
		Type* result = NULL;
		if (void_count)
		{
			result = type_void();
		}
		else if (bool_count)
		{
			result = type_bool();
		}
		else if (float_count)
		{
			result = type_float();
		}
		else if (double_count)
		{
			result = type_double();
		}
		else if (char_count)
		{
			result = unsigned_count ? type_uchar() : (signed_count ? type_schar() : type_char());
		}
		else if (short_count)
		{
			result = unsigned_count ? type_ushort() : type_short();
		}
		else if (long_count >= 2)
		{
			result = unsigned_count ? type_ullong() : type_llong();
		}
		else if (long_count == 1)
		{
			result = unsigned_count ? type_ulong() : type_long();
		}
		else
		{
			result = unsigned_count ? type_uint() : type_int();
		}
		return qualify(parser, result, is_const, is_volatile);
	}
}

static Type* parse_pointers(Parser* parser, Type* base)
{
	while (accept(parser, T_STAR))
	{
		base = type_pointer_to(parser->arena, base);
		while (at(parser, T_KW_CONST) || at(parser, T_KW_VOLATILE) || at(parser, T_KW_RESTRICT))
		{
			if (at(parser, T_KW_CONST)) base->is_const = 1;
			if (at(parser, T_KW_VOLATILE)) base->is_volatile = 1;
			advance(parser);
		}
		if (at_attribute_start(parser)) parse_attribute_specifiers(parser, NULL);
	}
	return base;
}

static Type* parse_function_params(Parser* parser, Type* return_type)
{
	Type* function = type_function(parser->arena, return_type);
	Param* tail = NULL;

	if (at(parser, T_KW_VOID) && peek_ahead(parser, 1)->kind == T_RPAREN)
	{
		advance(parser);
		advance(parser);
		function->has_prototype = 1;
		return function;
	}
	if (accept(parser, T_RPAREN))
	{
		function->has_prototype = 0;
		return function;
	}

	function->has_prototype = 1;
	for (;;)
	{
		Storage storage;
		Type* base;
		const char* name = NULL;
		int name_offset = peek(parser)->offset;
		Type* param_type;
		Param* param;

		if (accept(parser, T_ELLIPSIS))
		{
			function->is_variadic = 1;
			break;
		}
		memset(&storage, 0, sizeof(storage));
		base = parse_declspec(parser, &storage);
		parser->declaration_ended = 0;
		param_type = parse_declarator(parser, base, &name, &name_offset, &storage);
		if (storage.is_noreturn)
		{
			diag_error(parser->diagnostics, "ddc.sema.invalid-noreturn", storage.noreturn_offset,
			           "'noreturn' cannot be applied to a parameter");
		}
		if (storage.alignment != 0)
		{
			diag_error(parser->diagnostics, "ddc.sema.unexpected-alignas", name_offset,
			           "'alignas' cannot be applied to a parameter");
		}
		if (param_type->kind == TY_ARRAY)
		{
			param_type = type_pointer_to(parser->arena, param_type->base);
		}
		else if (param_type->kind == TY_FUNC)
		{
			param_type = type_pointer_to(parser->arena, param_type);
		}
		param = (Param*)arena_alloc(parser->arena, sizeof(Param));
		param->type = param_type;
		param->name = name;
		param->offset = name_offset;
		param->is_maybe_unused = storage.is_maybe_unused;
		if (tail == NULL)
		{
			function->params = param;
		}
		else
		{
			tail->next = param;
		}
		tail = param;
		function->param_count += 1;
		if (!accept(parser, T_COMMA)) break;
	}
	expect(parser, T_RPAREN);
	return function;
}

/* One array dimension of a declarator, linked from the last one read to the
   first, so that the type can be built from the innermost outwards. */
typedef struct ArrayDimension
{
	long long length;
	int offset;
	struct ArrayDimension* outer;
} ArrayDimension;

static Type* parse_type_suffix(Parser* parser, Type* base)
{
	if (at(parser, T_LPAREN))
	{
		Type* function;
		nest_enter(parser, peek(parser)->offset);
		advance(parser);
		function = parse_function_params(parser, base);
		if (at_attribute_start(parser)) parse_attribute_specifiers(parser, NULL);
		nest_leave(parser);
		return function;
	}
	if (at(parser, T_LBRACKET))
	{
		/* Each dimension's element is the array the later ones make, so the
		   dimensions are read in a loop and the type is built from the last. */
		ArrayDimension* inner = NULL;
		while (at(parser, T_LBRACKET))
		{
			ArrayDimension* dimension = (ArrayDimension*)arena_alloc(parser->arena, sizeof(ArrayDimension));
			dimension->length = -1;
			dimension->outer = inner;
			advance(parser);
			dimension->offset = peek(parser)->offset;
			/* `int a[static 4]` and `int a[const]` say things about a parameter
			   that change nothing in the pointer it becomes. */
			while (at(parser, T_KW_STATIC) || at(parser, T_KW_CONST) || at(parser, T_KW_VOLATILE) ||
			       at(parser, T_KW_RESTRICT))
			{
				advance(parser);
			}
			/* `int a[*]`, in a prototype, is an array of unstated length. */
			if (at(parser, T_STAR) && peek_ahead(parser, 1)->kind == T_RBRACKET) advance(parser);
			if (!at(parser, T_RBRACKET))
			{
				dimension->length = parse_const_expression(parser);
				if (dimension->length < 0)
				{
					diag_error(parser->diagnostics, "ddc.sema.negative-array-size", dimension->offset,
					           "array size is negative");
					dimension->length = 0;
				}
			}
			expect(parser, T_RBRACKET);
			if (at_attribute_start(parser)) parse_attribute_specifiers(parser, NULL);
			inner = dimension;
		}
		base = parse_type_suffix(parser, base);
		for (; inner != NULL; inner = inner->outer)
		{
			Type* element = base;
			base = type_array_of(parser->arena, element, inner->length);
			if (inner->length >= 0 && element->is_complete && !base->is_complete)
			{
				diag_error(parser->diagnostics, "ddc.limit.object-size", inner->offset,
				           "an array of %lld '%s' is larger than %d bytes, which is ddc's limit", inner->length,
				           describe(parser, element), INT_MAX);
			}
		}
		return base;
	}
	return base;
}

/* The index after the ')' that closes the '(' at `open`, or -1 when the
   declaration ends first: at a ';' or an unmatched '}' outside braces, or at
   the end of the input. */
static int find_closing_paren(Parser* parser, int open)
{
	int parens = 0;
	int braces = 0;
	int index;
	for (index = open; index < parser->tokens->count; ++index)
	{
		switch (parser->tokens->tokens[index].kind)
		{
		case T_LPAREN: parens += 1; break;
		case T_RPAREN:
			parens -= 1;
			if (parens == 0) return index + 1;
			break;
		case T_LBRACE: braces += 1; break;
		case T_RBRACE:
			if (braces == 0) return -1;
			braces -= 1;
			break;
		case T_SEMI:
			if (braces == 0) return -1;
			break;
		case T_EOF: return -1;
		default: break;
		}
	}
	return -1;
}

static Type* parse_declarator(Parser* parser, Type* base, const char** name, int* name_offset, Storage* attributes)
{
	base = parse_pointers(parser, base);

	/* A '(' before a type or a ')' opens the parameter list of a declarator
	   that has no name (C 6.7.6.3p11): `int (int)`, `void (*(void))(int)`. */
	if (at(parser, T_LPAREN) && peek_ahead(parser, 1)->kind != T_RPAREN && !is_typename(parser, 1))
	{
		/* In `( inner ) suffix` the suffix applies to the base first, so it is
		   parsed before the inner declarator, which is then parsed once. Once
		   the parser has stopped it stays at the end of the input. */
		int open = parser->pos;
		int close;
		nest_enter(parser, peek(parser)->offset);
		close = parser->stopped ? -1 : find_closing_paren(parser, open);
		if (close >= 0)
		{
			int after_suffix;
			parser->pos = close;
			base = parse_type_suffix(parser, base);
			after_suffix = parser->pos;
			if (!parser->stopped)
			{
				parser->pos = open + 1;
				base = parse_declarator(parser, base, name, name_offset, attributes);
				expect(parser, T_RPAREN);
				if (!parser->stopped) parser->pos = after_suffix;
			}
		}
		else
		{
			advance(parser);
			base = parse_declarator(parser, base, name, name_offset, attributes);
			expect(parser, T_RPAREN);
			base = parse_type_suffix(parser, base);
		}
		nest_leave(parser);
		return base;
	}

	if (at(parser, T_IDENT))
	{
		Token* token = advance(parser);
		*name = token->text;
		*name_offset = token->offset;
		if (at_attribute_start(parser)) parse_attribute_specifiers(parser, attributes);
	}
	return parse_type_suffix(parser, base);
}

static Type* parse_abstract_declarator(Parser* parser, Type* base)
{
	const char* name = NULL;
	int offset = 0;
	return parse_declarator(parser, base, &name, &offset, NULL);
}

static Type* parse_type_name(Parser* parser)
{
	Storage storage;
	Type* base;
	memset(&storage, 0, sizeof(storage));
	base = parse_declspec(parser, &storage);
	parser->declaration_ended = 0;
	if (storage.is_noreturn)
	{
		diag_error(parser->diagnostics, "ddc.sema.invalid-noreturn", storage.noreturn_offset,
		           "'noreturn' is not a type property");
	}
	return parse_abstract_declarator(parser, base);
}

/* -------------------------------------------------------- binary operators */

typedef struct
{
	TokenKind token;
	NodeKind node;
	int precedence;
	unsigned char swap_operands;
} BinaryRule;

static const BinaryRule binary_rules[] =
	{{T_STAR, ND_MUL, 10, 0},     {T_SLASH, ND_DIV, 10, 0}, {T_PERCENT, ND_MOD, 10, 0}, {T_PLUS, ND_ADD, 9, 0},
     {T_MINUS, ND_SUB, 9, 0},     {T_SHL, ND_SHL, 8, 0},    {T_SHR, ND_SHR, 8, 0},      {T_LT, ND_LT, 7, 0},
     {T_LE, ND_LE, 7, 0},         {T_GT, ND_LT, 7, 1},      {T_GE, ND_LE, 7, 1},        {T_EQ, ND_EQ, 6, 0},
     {T_NE, ND_NE, 6, 0},         {T_AMP, ND_BITAND, 5, 0}, {T_CARET, ND_BITXOR, 4, 0}, {T_PIPE, ND_BITOR, 3, 0},
     {T_ANDAND, ND_LOGAND, 2, 0}, {T_OROR, ND_LOGOR, 1, 0}, {T_EOF, ND_NULL, 0, 0}};

static const BinaryRule* find_binary_rule(TokenKind kind)
{
	int index;
	for (index = 0; binary_rules[index].token != T_EOF; index += 1)
	{
		if (binary_rules[index].token == kind) return &binary_rules[index];
	}
	return NULL;
}

/* ------------------------------------------------------------ initialisers */

static void note_reach(InitElem* head, const InitElem* element)
{
	int size = element->raw != NULL ? element->raw_length : element->type->size;
	int end = size > INT_MAX - element->offset ? INT_MAX : element->offset + size;
	if (end > head->reach) head->reach = end;
}

static void append_init(InitElem** head, InitElem** tail, InitElem* element)
{
	if (*tail == NULL)
	{
		*head = element;
	}
	else
	{
		(*tail)->next = element;
	}
	*tail = element;
	note_reach(*head, element);
}

/* A later initialiser of a subobject replaces an earlier one of any part of it
   (C 6.7.10p20). Removes what the list already holds for the `size` bytes at
   `offset`; almost always that is nothing, which `reach` shows at once. */
static void drop_overridden(InitElem** head, InitElem** tail, int offset, int size)
{
	InitElem* element = *head;
	InitElem* kept = NULL;
	InitElem* last = NULL;
	if (element == NULL || offset >= element->reach) return;
	while (element != NULL)
	{
		InitElem* next = element->next;
		if (element->offset < offset || element->offset - offset >= size)
		{
			element->next = NULL;
			if (kept == NULL)
			{
				kept = element;
				kept->reach = 0;
			}
			else
			{
				last->next = element;
			}
			last = element;
			note_reach(kept, element);
		}
		element = next;
	}
	*head = kept;
	*tail = last;
}

static InitElem* new_init(Parser* parser, int offset, Type* type, Node* expr)
{
	InitElem* element = (InitElem*)arena_alloc(parser->arena, sizeof(InitElem));
	element->offset = offset;
	element->type = type;
	element->expr = expr;
	return element;
}

/* An aggregate inside the one being initialised that a designator chain went
   through, and the position in it after the one designated. */
typedef struct DesignatorLevel
{
	struct DesignatorLevel* outer;
	Type* type;
	int offset;
	int index;
	Member* member;
} DesignatorLevel;

static DesignatorLevel* new_level(Parser* parser, DesignatorLevel* outer, Type* type, int offset)
{
	DesignatorLevel* level = (DesignatorLevel*)arena_alloc(parser->arena, sizeof(DesignatorLevel));
	level->outer = outer;
	level->type = type;
	level->offset = offset;
	return level;
}

/* Resolves a designator chain such as `.member`, `[3]`, `.a.b` or `[2].x`.
   `type`/`base_offset` describe the aggregate being initialised. On success the
   innermost target is written to `out_type`/`out_offset`, and the position
   consumed at this level to `out_index` or `out_member`, so the caller can
   continue with the element after it. Returns 0 when no designator is present
   and -1 after reporting an error. The aggregates between this level and the
   target are linked from the innermost to `out_levels`: the elements after the
   designated one continue there first. */
static int parse_designator_chain(Parser* parser, Type* type, int base_offset, Type** out_type, int* out_offset,
                                  int* out_index, Member** out_member, DesignatorLevel** out_levels)
{
	Type* current = type;
	int offset = base_offset;
	int first = 1;
	DesignatorLevel* levels = NULL;

	if (!at(parser, T_DOT) && !at(parser, T_LBRACKET)) return 0;

	while (at(parser, T_DOT) || at(parser, T_LBRACKET))
	{
		int designator_offset = peek(parser)->offset;
		if (at(parser, T_DOT))
		{
			Token* name_token;
			Member* member;
			advance(parser);
			if (!at(parser, T_IDENT))
			{
				diag_error(parser->diagnostics, "ddc.parse.expected-token", designator_offset,
				           "expected a member name after '.' in an initialiser");
				return -1;
			}
			name_token = advance(parser);
			if (current == NULL || !type_is_record(current))
			{
				diag_error(parser->diagnostics, "ddc.sema.designator-kind", designator_offset,
				           "member designator '.%s' requires a struct or union",
				           name_token->text != NULL ? name_token->text : "?");
				return -1;
			}
			member = type_find_member(current, name_token->text);
			if (member == NULL)
			{
				diag_error(parser->diagnostics, "ddc.type.unknown-member", designator_offset,
				           "no member named '%s' in '%s'", name_token->text != NULL ? name_token->text : "?",
				           describe(parser, current));
				return -1;
			}
			if (first) *out_member = member;
			/* Through any anonymous struct or union on the way to the name. */
			for (;;)
			{
				if (!first)
				{
					levels = new_level(parser, levels, current, offset);
					levels->member = current->kind == TY_UNION ? NULL : member->next;
				}
				first = 0;
				offset += member->offset;
				current = member->type;
				if (member->name != NULL) break;
				member = type_find_member(current, name_token->text);
			}
		}
		else
		{
			long long value;
			advance(parser);
			value = parse_const_expression(parser);
			expect(parser, T_RBRACKET);
			if (current == NULL || current->kind != TY_ARRAY)
			{
				diag_error(parser->diagnostics, "ddc.sema.designator-kind", designator_offset,
				           "array designator requires an array type");
				return -1;
			}
			if (value < 0)
			{
				diag_error(parser->diagnostics, "ddc.sema.designator-range", designator_offset,
				           "array designator is negative");
				return -1;
			}
			if (current->length >= 0 && value >= current->length)
			{
				diag_error(parser->diagnostics, "ddc.sema.designator-range", designator_offset,
				           "array designator %lld is past the end of the array", value);
				return -1;
			}
			{
				long long element_size = current->base != NULL ? current->base->size : 1;
				long long reached = (long long)offset + value * element_size;
				if (value > INT_MAX || reached > INT_MAX)
				{
					diag_error(parser->diagnostics, "ddc.limit.object-size", designator_offset,
					           "array designator %lld lies past %d bytes, which is ddc's limit", value, INT_MAX);
					return -1;
				}
				if (!first)
				{
					levels = new_level(parser, levels, current, offset);
					levels->index = value == INT_MAX ? INT_MAX : (int)value + 1;
				}
				offset = (int)reached;
			}
			current = current->base;
			if (first) *out_index = (int)value;
		}
		first = 0;
	}

	*out_type = current;
	*out_offset = offset;
	*out_levels = levels;
	return 1;
}

static int is_aggregate(const Type* type)
{
	return type != NULL && (type_is_record(type) || type->kind == TY_ARRAY);
}

/* The encoding of the adjacent string literals from `scan` on. They concatenate,
   and an unprefixed piece takes on the encoding of its neighbours (C23
   6.4.5p2). */
static int string_run_prefix(Parser* parser, int scan, int report)
{
	int prefix = LIT_PREFIX_NONE;
	for (; parser->tokens->tokens[scan].kind == T_STR_LIT; scan += 1)
	{
		Token* piece = &parser->tokens->tokens[scan];
		if (piece->prefix == LIT_PREFIX_NONE) continue;
		if (prefix == LIT_PREFIX_NONE)
		{
			prefix = piece->prefix;
		}
		else if (prefix != piece->prefix && report)
		{
			diag_error(parser->diagnostics, "ddc.sema.mismatched-string-prefix", piece->offset,
			           "concatenating string literals of different kinds");
		}
	}
	return prefix;
}

/* Reads adjacent string literals as one. The bytes returned end with a zero
   unit that `length` does not count. */
static const char* parse_string_run(Parser* parser, int* length, int* prefix)
{
	StrBuf buffer;
	char* data;
	int width;
	*prefix = string_run_prefix(parser, parser->pos, 1);
	width = lex_prefix_width(*prefix);
	sb_init(&buffer);
	while (at(parser, T_STR_LIT))
	{
		Token* piece = advance(parser);
		if (lex_prefix_width(piece->prefix) == width)
		{
			sb_addn(&buffer, piece->string_data, (size_t)piece->string_length);
		}
		else if (!lex_widen_literal(piece->string_data, piece->string_length, width, &buffer))
		{
			diag_error(parser->diagnostics, "ddc.lex.invalid-utf8", piece->offset,
			           "this literal is not valid UTF-8, so it has no wide form");
		}
	}
	*length = (int)buffer.count;
	data = (char*)arena_alloc(parser->arena, buffer.count + (size_t)width);
	if (buffer.count > 0) memcpy(data, buffer.data, buffer.count);
	sb_free(&buffer);
	return data;
}

/* Whether the next tokens are a string literal, braced or not, that
   initialises the array `type`. The array takes the literal's bytes only when
   its elements are the literal's code units: `char[]` from "..." or
   `unsigned short[]` from u"...". A literal that only begins an expression,
   as in `{"abc"[1], 0}`, is not one. */
static int starts_string_initializer(Parser* parser, const Type* type)
{
	int braced = at(parser, T_LBRACE);
	int ahead = braced;
	int prefix;
	TokenKind next;
	if (type == NULL || type->kind != TY_ARRAY || type->base == NULL || !type_is_integer(type->base)) return 0;
	if (peek_ahead(parser, ahead)->kind != T_STR_LIT) return 0;
	prefix = string_run_prefix(parser, parser->pos + ahead, 0);
	while (peek_ahead(parser, ahead)->kind == T_STR_LIT) ahead += 1;
	next = peek_ahead(parser, ahead)->kind;
	if (braced)
	{
		if (next == T_COMMA) next = peek_ahead(parser, ahead + 1)->kind;
		if (next != T_RBRACE) return 0;
	}
	else if (next == T_LBRACKET || next == T_QUESTION || find_binary_rule(next) != NULL)
	{
		return 0;
	}
	return type->base->size == lex_prefix_width(prefix);
}

/* Brace elision: initialises the aggregate `type` at `offset` from the
   enclosing list, one subobject per element. The first subobject takes
   `first` when it was already read, and otherwise the element at the cursor.
   Stops when the aggregate is full, or at the end of the list or a designator,
   which belong to the enclosing list. An expression of the record's own type
   initialises the record whole. */
static void fill_from(Parser* parser, Type* type, int offset, long long index, Member* member, Node* value, int started,
                      InitElem** head, InitElem** tail);

static void fill_elided(Parser* parser, Type* type, int offset, Node* first, InitElem** head, InitElem** tail)
{
	if (first != NULL && type_is_record(type) && first->type != NULL && type_equal(first->type, type))
	{
		append_init(head, tail, new_init(parser, offset, type, first));
		return;
	}
	fill_from(parser, type, offset, 0, type->kind == TY_ARRAY ? NULL : type->members, first, 0, head, tail);
}

/* fill_elided from the element at `index`, or the member `member`, on.
   `started` says that an element of the aggregate has been read already, so a
   ',' comes before the next. */
static void fill_from(Parser* parser, Type* type, int offset, long long index, Member* member, Node* value, int started,
                      InitElem** head, InitElem** tail)
{
	nest_enter(parser, value != NULL ? value->offset : peek(parser)->offset);
	while (!parser->stopped)
	{
		Type* sub_type;
		int sub_offset;
		if (type->kind == TY_ARRAY)
		{
			if (type->base == NULL || index >= type->length) break;
			sub_type = type->base;
			sub_offset = offset + (int)index * type->base->size;
			index += 1;
		}
		else
		{
			if (member == NULL) break;
			sub_type = member->type;
			sub_offset = offset + member->offset;
			member = type->kind == TY_UNION ? NULL : member->next;
		}
		if (value == NULL)
		{
			if (started)
			{
				TokenKind next = peek_ahead(parser, 1)->kind;
				if (!at(parser, T_COMMA) || next == T_RBRACE || next == T_DOT || next == T_LBRACKET)
				{
					goto done;
				}
				advance(parser);
			}
			started = 1;
			if (!is_aggregate(sub_type) || at(parser, T_LBRACE) || starts_string_initializer(parser, sub_type))
			{
				parse_initializer(parser, sub_type, sub_offset, head, tail);
				continue;
			}
			if (at(parser, T_STR_LIT))
			{
				/* A string is never a whole aggregate: it belongs to the first
				   array or pointer it can initialise. */
				fill_elided(parser, sub_type, sub_offset, NULL, head, tail);
				continue;
			}
			value = decay(parser, parse_assignment(parser));
		}
		started = 1;
		if (is_aggregate(sub_type))
		{
			fill_elided(parser, sub_type, sub_offset, value, head, tail);
		}
		else
		{
			append_init(head, tail, new_init(parser, sub_offset, sub_type, convert_to(parser, value, sub_type)));
		}
		value = NULL;
	}
	if (!parser->stopped && (value != NULL || !started))
	{
		diag_error(parser->diagnostics, "ddc.sema.excess-initialisers",
		           value != NULL ? value->offset : peek(parser)->offset, "'%s' has no element for this initialiser",
		           describe(parser, type));
		if (value == NULL) parse_assignment(parser);
	}
done:
	nest_leave(parser);
}

/* Ends a braced initialiser list at its '}'. Anything else left before it is
   reported, unless the list already reported why it stopped, and skipped along
   with any nested braces. */
static void finish_initializer_list(Parser* parser, int reported)
{
	int depth = 0;
	if (!reported && !at(parser, T_RBRACE) && !at(parser, T_EOF))
	{
		diag_error(parser->diagnostics, "ddc.parse.expected-token", peek(parser)->offset,
		           "expected ',' or '}' in an initialiser list but found '%s'", token_kind_name(current_kind(parser)));
	}
	while (!at(parser, T_EOF))
	{
		if (at(parser, T_RBRACE))
		{
			if (depth == 0) break;
			depth -= 1;
		}
		else if (at(parser, T_LBRACE))
		{
			depth += 1;
		}
		advance(parser);
	}
	expect(parser, T_RBRACE);
}

/* One element of a braced initialiser list. An aggregate element written
   without braces of its own takes as many of the following elements as it
   holds. */
static void parse_list_element(Parser* parser, Type* type, int offset, InitElem** head, InitElem** tail)
{
	Node* value;
	if (type->kind == TY_ARRAY && type->length < 0)
	{
		/* Only the array that ends a record has no length here. */
		diag_error(parser->diagnostics, "ddc.limit.flexible-array-initialiser", peek(parser)->offset,
		           "initialising a flexible array member is not supported");
		type = type_clone(parser->arena, type);
	}
	if (!is_aggregate(type) || at(parser, T_LBRACE) || starts_string_initializer(parser, type))
	{
		parse_initializer(parser, type, offset, head, tail);
		return;
	}
	if (at(parser, T_STR_LIT))
	{
		fill_elided(parser, type, offset, NULL, head, tail);
		return;
	}
	value = decay(parser, parse_assignment(parser));
	fill_elided(parser, type, offset, value, head, tail);
}

/* The designated element at the cursor, then what follows it in the aggregates
   its designator went through. */
static void parse_designated_element(Parser* parser, Type* type, int offset, DesignatorLevel* levels, InitElem** head,
                                     InitElem** tail)
{
	expect(parser, T_ASSIGN);
	if (type->size > 0) drop_overridden(head, tail, offset, type->size);
	parse_list_element(parser, type, offset, head, tail);
	for (; levels != NULL; levels = levels->outer)
	{
		fill_from(parser, levels->type, levels->offset, levels->index, levels->member, NULL, 1, head, tail);
	}
}

/* Parses one initialiser and appends flattened stores at absolute byte offsets.
   An array type of unknown length is completed in place, so the caller passes
   one that belongs to the object. */
static void parse_initializer(Parser* parser, Type* type, int base_offset, InitElem** head, InitElem** tail)
{
	if (type->size > 0) drop_overridden(head, tail, base_offset, type->size);
	if (starts_string_initializer(parser, type))
	{
		int braced = accept(parser, T_LBRACE);
		InitElem* element;
		int prefix;
		int length;
		int unit;
		const char* data = parse_string_run(parser, &length, &prefix);
		unit = lex_prefix_width(prefix);
		if (braced)
		{
			accept(parser, T_COMMA);
			expect(parser, T_RBRACE);
		}
		element = new_init(parser, base_offset, type, NULL);
		element->raw = data;
		element->raw_length = length + unit;
		if (type->length < 0)
		{
			type->length = length / unit + 1;
			type->size = (int)type->length * unit;
			type->is_complete = 1;
		}
		if (element->raw_length > type->size) element->raw_length = type->size;
		append_init(head, tail, element);
		return;
	}

	if (at(parser, T_LBRACE))
	{
		int index = 0;
		int open_offset = peek(parser)->offset;
		nest_enter(parser, open_offset);
		advance(parser);
		/* C23 empty initializer. Aggregates are already zeroed (memset for
		   memory locals, a zeroed arena image for globals), but a scalar kept
		   in a register has no store unless one is made here. */
		if (at(parser, T_RBRACE))
		{
			advance(parser);
			if (!type_is_record(type) && type->kind != TY_ARRAY)
			{
				Node* zero = new_number(parser, 0, type_int(), base_offset);
				append_init(head, tail, new_init(parser, base_offset, type, convert_to(parser, zero, type)));
			}
			if (type->kind == TY_ARRAY && type->length < 0)
			{
				type->length = 0;
				type->size = 0;
				type->is_complete = 1;
			}
			nest_leave(parser);
			return;
		}
		if (type->kind == TY_ARRAY)
		{
			int element_size = type->base != NULL ? type->base->size : 1;
			long long highest = 0;
			int reported = 0;
			while (!at(parser, T_RBRACE) && !at(parser, T_EOF))
			{
				Type* target = NULL;
				int target_offset = 0;
				Member* ignored = NULL;
				DesignatorLevel* levels = NULL;
				int designated = parse_designator_chain(parser, type, base_offset, &target, &target_offset, &index,
				                                        &ignored, &levels);
				if (designated < 0)
				{
					reported = 1;
					break;
				}
				if (designated > 0)
				{
					parse_designated_element(parser, target, target_offset, levels, head, tail);
				}
				else
				{
					long long element_offset = (long long)base_offset + (long long)index * element_size;
					if (type->length >= 0 && index >= type->length)
					{
						diag_error(parser->diagnostics, "ddc.sema.excess-initialisers", peek(parser)->offset,
						           "too many initialisers for array");
						reported = 1;
						break;
					}
					if (element_offset > INT_MAX)
					{
						diag_error(parser->diagnostics, "ddc.limit.object-size", peek(parser)->offset,
						           "this initialiser lies past %d bytes, which is ddc's limit", INT_MAX);
						reported = 1;
						break;
					}
					parse_list_element(parser, type->base, (int)element_offset, head, tail);
				}
				if (index == INT_MAX)
				{
					diag_error(parser->diagnostics, "ddc.limit.object-size", peek(parser)->offset,
					           "this array has more than %d elements, which is ddc's limit", INT_MAX);
					reported = 1;
					break;
				}
				index += 1;
				if (index > highest) highest = index;
				if (!accept(parser, T_COMMA)) break;
			}
			finish_initializer_list(parser, reported);
			if (type->length < 0)
			{
				/* A designator may set an index beyond the last one written in
				   order, so the length is the highest position reached. */
				type->length = highest;
				if (highest * element_size > INT_MAX)
				{
					diag_error(parser->diagnostics, "ddc.limit.object-size", open_offset,
					           "this array is larger than %d bytes, which is ddc's limit", INT_MAX);
				}
				else
				{
					type->size = (int)(highest * element_size);
					type->is_complete = 1;
				}
			}
		}
		else if (type_is_record(type))
		{
			Member* member = type->members;
			int reported = 0;
			while (!at(parser, T_RBRACE) && !at(parser, T_EOF))
			{
				Type* target = NULL;
				int target_offset = 0;
				int ignored_index = 0;
				Member* designated_member = NULL;
				DesignatorLevel* levels = NULL;
				int designated = parse_designator_chain(parser, type, base_offset, &target, &target_offset,
				                                        &ignored_index, &designated_member, &levels);
				if (designated < 0)
				{
					reported = 1;
					break;
				}
				if (designated > 0)
				{
					parse_designated_element(parser, target, target_offset, levels, head, tail);
					member = designated_member != NULL && type->kind != TY_UNION ? designated_member->next : NULL;
				}
				else
				{
					if (member == NULL)
					{
						diag_error(parser->diagnostics, "ddc.sema.excess-initialisers", peek(parser)->offset,
						           "too many initialisers for '%s'", describe(parser, type));
						reported = 1;
						break;
					}
					parse_list_element(parser, member->type, base_offset + member->offset, head, tail);
					member = type->kind == TY_UNION ? NULL : member->next;
				}
				if (!accept(parser, T_COMMA)) break;
			}
			finish_initializer_list(parser, reported);
		}
		else
		{
			/* A scalar wrapped in braces, as in `int x = {1};`. */
			parse_initializer(parser, type, base_offset, head, tail);
			accept(parser, T_COMMA);
			if (!at(parser, T_RBRACE) && !at(parser, T_EOF))
			{
				/* `int x = {1, 2};` gives a scalar more than one value. */
				diag_error(parser->diagnostics, "ddc.sema.excess-initialisers", peek(parser)->offset,
				           "too many initialisers for '%s'", describe(parser, type));
				finish_initializer_list(parser, 1);
			}
			else
			{
				expect(parser, T_RBRACE);
			}
		}
		nest_leave(parser);
		return;
	}

	{
		Node* value = parse_assignment(parser);
		InitElem* element;
		value = decay(parser, value);
		value = convert_to(parser, value, type);
		element = new_init(parser, base_offset, type, value);
		append_init(head, tail, element);
	}
}

static void store_bytes(char* destination, int size, unsigned long long value)
{
	int index;
	for (index = 0; index < size; index += 1)
	{
		destination[index] = (char)((value >> (index * 8)) & 0xff);
	}
}

/* Forgets the addresses stored in the `size` bytes at `offset`, which another
   element is about to initialise. Elements mostly arrive in order, past every
   address so far. */
static void drop_relocations(Obj* object, int offset, int size)
{
	Relocation* relocation = object->last_relocation;
	Relocation* last = NULL;
	Relocation** link = &object->relocations;
	if (relocation == NULL || (!object->relocations_unordered && offset >= relocation->offset + relocation->size))
		return;
	while (*link != NULL)
	{
		relocation = *link;
		if (relocation->offset < offset + size && offset < relocation->offset + relocation->size)
		{
			*link = relocation->next;
			continue;
		}
		if (relocation->offset > offset) object->relocations_unordered = 1;
		last = relocation;
		link = &relocation->next;
	}
	object->last_relocation = last;
}

/* Materialises the constant image of a global from its flattened initialiser. */
static void build_global_image(Parser* parser, Obj* object, InitElem* elements)
{
	InitElem* element;
	int size = object->type->size;
	if (size <= 0) size = 1;
	object->init_bytes = (char*)arena_alloc(parser->arena, (size_t)size);
	object->init_size = size;

	for (element = elements; element != NULL; element = element->next)
	{
		int width = element->type != NULL ? element->type->size : 0;
		if (element->offset < 0 || element->offset >= size) continue;
		if (element->raw != NULL)
		{
			int length = element->raw_length;
			if (element->offset + length > size) length = size - element->offset;
			if (length > 0)
			{
				drop_relocations(object, element->offset, length);
				memcpy(object->init_bytes + element->offset, element->raw, (size_t)length);
			}
			continue;
		}
		if (element->expr == NULL) continue;
		/* Only an object that has already been reported, one too large or of
		   incomplete type, can hold an element that runs past its image. */
		if (width > size - element->offset) continue;
		drop_relocations(object, element->offset, width);
		if (type_is_float(element->type))
		{
			double value = 0.0;
			ConstEval ce = {parser->diagnostics, 0};
			if (!eval_const_real(&ce, element->expr, &value))
			{
				if (!ce.faulted)
				{
					diag_error(parser->diagnostics, "ddc.sema.non-constant-initialiser", element->expr->offset,
					           "initialiser element is not a constant");
				}
				continue;
			}
			if (element->type->kind == TY_FLOAT)
			{
				float narrowed = (float)value;
				unsigned int bits;
				memcpy(&bits, &narrowed, sizeof(bits));
				store_bytes(object->init_bytes + element->offset, 4, bits);
			}
			else
			{
				unsigned long long bits;
				memcpy(&bits, &value, sizeof(bits));
				store_bytes(object->init_bytes + element->offset, 8, bits);
			}
			continue;
		}
		{
			long long value;
			const char* symbol = NULL;
			long long addend = 0;
			ConstEval ce = {parser->diagnostics, 0};
			if (eval_const(&ce, element->expr, &value))
			{
				store_bytes(object->init_bytes + element->offset, element->type->size, (unsigned long long)value);
			}
			else if (!ce.faulted && eval_const_addr(&ce, element->expr, &symbol, &addend) && symbol != NULL)
			{
				Relocation* relocation = (Relocation*)arena_alloc(parser->arena, sizeof(Relocation));
				relocation->offset = element->offset;
				relocation->size = element->type->size;
				relocation->symbol = symbol;
				relocation->addend = addend;
				store_bytes(object->init_bytes + element->offset, element->type->size, 0);
				if (object->last_relocation == NULL)
				{
					object->relocations = relocation;
				}
				else
				{
					object->last_relocation->next = relocation;
				}
				object->last_relocation = relocation;
			}
			else if (!ce.faulted)
			{
				diag_error(parser->diagnostics, "ddc.sema.non-constant-initialiser", element->expr->offset,
				           "initialiser element is not a constant");
			}
		}
	}
}

/* ------------------------------------------------------------- expressions */

/* The integer type an enumerated type is compatible with (C 6.7.2.2): its fixed
   underlying type, or int, which ddc chooses for every other enumeration. */
static const Type* enum_compatible_integer(const Type* type)
{
	if (type == NULL || type->kind != TY_ENUM) return type;
	return type->underlying != NULL ? type->underlying : type_int();
}

/* Whether a _Generic association names the controlling type. Compatibility
   includes the qualifiers at every level, so `char *` and `const char *` are
   different associations (C23 6.5.2.1); type_equal alone ignores them. */
static int generic_types_match(const Type* left, const Type* right)
{
	if (left == NULL || right == NULL) return left == right;
	if (left->is_const != right->is_const || left->is_volatile != right->is_volatile) return 0;
	if ((left->kind == TY_ENUM) != (right->kind == TY_ENUM))
	{
		/* An enumeration against an integer type: compare the integer type it
		   is compatible with, whatever qualifiers that was written with. */
		const Type* l = enum_compatible_integer(left);
		const Type* r = enum_compatible_integer(right);
		return l->kind == r->kind && l->size == r->size && l->is_unsigned == r->is_unsigned;
	}
	/* Pointers and arrays compare their element types by these same rules, so
	   an enumeration is matched under them too. */
	if (left->kind == TY_PTR && right->kind == TY_PTR)
	{
		return generic_types_match(left->base, right->base);
	}
	if (left->kind == TY_ARRAY && right->kind == TY_ARRAY)
	{
		return left->length == right->length && generic_types_match(left->base, right->base);
	}
	return type_equal(left, right);
}

/* The type of an integer constant: the first type in its list (C23 6.4.4.1)
   that can represent the value, at the widths the data model gives int, long
   and long long. A decimal constant stays signed unless a 'u' suffix says
   otherwise, while an octal, hexadecimal or binary one may also take the
   unsigned type of each rank. */
static int literal_fits(unsigned long long value, const Type* type)
{
	int bits = type->size * 8 - (type->is_unsigned ? 0 : 1);
	return bits >= 64 || value <= (1ull << bits) - 1ull;
}

static Type* integer_literal_type(const Token* token)
{
	unsigned long long value = token->value;
	int decimal = token->text == NULL || token->text[0] != '0';
	Type* signed_types[3];
	Type* unsigned_types[3];
	int rank;
	signed_types[0] = type_int();
	signed_types[1] = type_long();
	signed_types[2] = type_llong();
	unsigned_types[0] = type_uint();
	unsigned_types[1] = type_ulong();
	unsigned_types[2] = type_ullong();
	for (rank = token->width == LIT_LLONG ? 2 : token->width == LIT_LONG ? 1 : 0; rank < 3; rank += 1)
	{
		if (!token->is_unsigned && literal_fits(value, signed_types[rank])) return signed_types[rank];
		if ((token->is_unsigned || !decimal) && literal_fits(value, unsigned_types[rank])) return unsigned_types[rank];
	}
	return type_ullong();
}

/* `__args(parameter)`: the address of the arguments after that parameter on the
   stack, through which <stdarg.h> reaches variadic arguments. The x64
   convention passes four in registers, and only a variadic function stores
   them where this address leads. */
static Node* parse_args_builtin(Parser* parser)
{
	Token* keyword = advance(parser);
	Token* name;
	VarScope* entry;
	Node* node;
	expect(parser, T_LPAREN);
	name = expect(parser, T_IDENT);
	expect(parser, T_RPAREN);
	entry = name->kind == T_IDENT ? scope_lookup(parser, name->text) : NULL;
	if (parser->current_function == NULL || entry == NULL || entry->var == NULL || !entry->var->is_parameter)
	{
		diag_error(parser->diagnostics, "ddc.sema.invalid-args-builtin", name->offset,
		           "'__args' needs a parameter of the enclosing function");
		return new_error_node(parser, keyword->offset);
	}
	if (target_kind() != TARGET_DOS && !parser->current_function->type->is_variadic)
	{
		diag_error(parser->diagnostics, "ddc.sema.invalid-args-builtin", keyword->offset,
		           "'__args' needs a function that takes variable arguments");
		return new_error_node(parser, keyword->offset);
	}
	entry->var->is_referenced = 1;
	node = new_node(parser, ND_ARGS_ADDR, keyword->offset);
	node->var = entry->var;
	node->type = type_pointer_to(parser->arena, type_char());
	return node;
}

static Node* parse_primary(Parser* parser)
{
	Token* token = peek(parser);

	if (accept(parser, T_LPAREN))
	{
		Node* inner;
		nest_enter(parser, token->offset);
		inner = parse_expression(parser);
		expect(parser, T_RPAREN);
		nest_leave(parser);
		return inner;
	}
	if (at(parser, T_INT_LIT))
	{
		advance(parser);
		return new_number(parser, (long long)token->value, integer_literal_type(token), token->offset);
	}
	if (at(parser, T_CHAR_LIT))
	{
		advance(parser);
		if (token->prefix != LIT_PREFIX_NONE)
		{
			/* A prefixed constant has the type of its code unit. */
			return new_number(parser, (long long)token->value, literal_unit_type(token->prefix), token->offset);
		}
		/* An ordinary constant has type int. Several characters make one int-sized
		   value, which keeps the last of them that fit (C23 6.4.4.4p10). */
		if (token->char_units > 1)
		{
			int bits = type_int()->size * 8;
			const_report_character(parser->diagnostics, token->char_units, bits, token->offset);
			return new_number(parser, const_reduce(token->value, bits, 0), type_int(), token->offset);
		}
		return new_number(parser, (long long)token->value, type_int(), token->offset);
	}
	if (at(parser, T_FLOAT_LIT))
	{
		Node* node;
		advance(parser);
		node = new_node(parser, ND_FNUM, token->offset);
		node->float_value = token->real;
		node->type = token->is_float32 ? type_float() : type_double();
		return node;
	}
	if (at(parser, T_STR_LIT))
	{
		Obj* object;
		Node* node;
		int prefix;
		int length;
		const char* data = parse_string_run(parser, &length, &prefix);
		object = new_string_literal(parser, data, length, prefix, token->offset);
		node = new_node(parser, ND_VAR, token->offset);
		node->var = object;
		node->type = object->type;
		return node;
	}
	if (at(parser, T_KW_GENERIC))
	{
		/* _Generic selects one association at compile time. Only the selected
		   expression contributes to the result; the others are parsed to keep
		   the token stream aligned and then discarded. */
		int offset = token->offset;
		Type* controlling;
		Node* selected = NULL;
		Node* fallback = NULL;
		int matched = 0;
		int saw_default = 0;
		advance(parser);
		nest_enter(parser, peek(parser)->offset);
		expect(parser, T_LPAREN);
		{
			Node* controlling_expr = decay(parser, parse_assignment(parser));
			controlling = controlling_expr != NULL && controlling_expr->type != NULL ? controlling_expr->type
			                                                                         : type_int();
			/* The controlling expression is unevaluated, and its type is used
			   after lvalue conversion, which drops qualifiers. */
			if (controlling->is_const || controlling->is_volatile)
			{
				controlling = type_clone(parser->arena, controlling);
				controlling->is_const = 0;
				controlling->is_volatile = 0;
			}
		}
		expect(parser, T_COMMA);
		while (!at(parser, T_RPAREN) && !at(parser, T_EOF))
		{
			if (at(parser, T_KW_DEFAULT))
			{
				advance(parser);
				expect(parser, T_COLON);
				if (saw_default)
				{
					diag_error(parser->diagnostics, "ddc.sema.generic-duplicate-default", offset,
					           "'_Generic' has more than one default association");
				}
				saw_default = 1;
				fallback = parse_assignment(parser);
			}
			else
			{
				Type* association = parse_type_name(parser);
				Node* value;
				expect(parser, T_COLON);
				value = parse_assignment(parser);
				if (association != NULL && generic_types_match(association, controlling))
				{
					if (matched)
					{
						diag_error(parser->diagnostics, "ddc.sema.generic-duplicate-type", offset,
						           "'_Generic' has more than one association for '%s'", describe(parser, controlling));
					}
					matched = 1;
					selected = value;
				}
			}
			if (!accept(parser, T_COMMA)) break;
		}
		expect(parser, T_RPAREN);
		nest_leave(parser);
		if (selected == NULL) selected = fallback;
		if (selected == NULL)
		{
			diag_error(parser->diagnostics, "ddc.sema.generic-no-match", offset,
			           "no '_Generic' association matches type '%s'", describe(parser, controlling));
			return new_error_node(parser, offset);
		}
		return selected;
	}
	if (at(parser, T_KW_NULLPTR))
	{
		/* ddc represents nullptr as a void-pointer constant, not a distinct nullptr_t. */
		Node* node = new_number(parser, 0, type_pointer_to(parser->arena, type_void()), token->offset);
		advance(parser);
		return node;
	}
	if (at(parser, T_KW_TRUE) || at(parser, T_KW_FALSE))
	{
		long long value = at(parser, T_KW_TRUE) ? 1 : 0;
		advance(parser);
		return new_number(parser, value, type_bool(), token->offset);
	}
	if (at(parser, T_KW_ALIGNOF))
	{
		int offset = token->offset;
		Type* type;
		advance(parser);
		nest_enter(parser, peek(parser)->offset);
		expect(parser, T_LPAREN);
		type = parse_type_name(parser);
		expect(parser, T_RPAREN);
		nest_leave(parser);
		return new_number(parser, type != NULL ? type->align : 1, type_size_t(), offset);
	}
	if (at(parser, T_KW_SIZEOF))
	{
		int offset = token->offset;
		advance(parser);
		nest_enter(parser, offset);
		if (at(parser, T_LPAREN) && is_typename(parser, 1))
		{
			Type* type;
			int open = parser->pos;
			advance(parser);
			type = parse_type_name(parser);
			expect(parser, T_RPAREN);
			if (!at(parser, T_LBRACE))
			{
				nest_leave(parser);
				require_complete(parser, type, offset);
				return new_number(parser, type->size, type_size_t(), offset);
			}
			/* `sizeof (T){...}` measures a compound literal. */
			parser->pos = open;
		}
		{
			Node* operand = at(parser, T_LPAREN) && is_typename(parser, 1) ? parse_cast_expression(parser)
			                                                               : parse_unary(parser);
			long long size = operand != NULL && operand->type != NULL ? operand->type->size : 0;
			nest_leave(parser);
			if (operand != NULL && !operand->is_error) require_complete(parser, operand->type, offset);
			return new_number(parser, size, type_size_t(), offset);
		}
	}
	if (at(parser, T_IDENT))
	{
		VarScope* entry = scope_lookup(parser, token->text);
		Node* node;
		if (strcmp(token->text, "__args") == 0 && peek_ahead(parser, 1)->kind == T_LPAREN)
		{
			return parse_args_builtin(parser);
		}
		/* C23 unreachable(). A macro from <stddef.h> elsewhere, but the
		   headers ddc compiles against do not define it, so it is recognised
		   directly when no declaration shadows it. */
		if (entry == NULL && parser->options.standard >= LANG_C23 && strcmp(token->text, "unreachable") == 0 &&
		    peek_ahead(parser, 1)->kind == T_LPAREN && peek_ahead(parser, 2)->kind == T_RPAREN)
		{
			advance(parser);
			advance(parser);
			advance(parser);
			node = new_node(parser, ND_UNREACHABLE, token->offset);
			node->type = type_void();
			return node;
		}
		advance(parser);
		if (entry == NULL || entry->var == NULL)
		{
			if (at(parser, T_LPAREN))
			{
				/* Implicit declaration: assume `int name()`. */
				Type* function = type_function(parser->arena, type_int());
				Obj* object = new_object(parser, OBJ_FUNCTION, token->text, function, token->offset);
				object->is_extern = 1;
				append_global(parser, object);
				scope_declare(parser, token->text)->var = object;
				diag_warning(parser->diagnostics, "ddc.sema.implicit-function-declaration",
				             "implicit-function-declaration", token->offset, "implicit declaration of function '%s'",
				             token->text);
				node = new_node(parser, ND_VAR, token->offset);
				node->var = object;
				node->type = function;
				return node;
			}
			if (parser->current_function != NULL &&
			    (strcmp(token->text, "__func__") == 0 || strcmp(token->text, "__FUNCTION__") == 0))
			{
				const char* name = parser->current_function->name;
				if (parser->function_name == NULL)
				{
					parser->function_name = new_string_literal(parser, name, (int)strlen(name), LIT_PREFIX_NONE,
					                                           token->offset);
				}
				node = new_node(parser, ND_VAR, token->offset);
				node->var = parser->function_name;
				node->type = node->var->type;
				return node;
			}
			diag_error(parser->diagnostics, "ddc.sema.undeclared-identifier", token->offset,
			           "undeclared identifier '%s'", token->text);
			return new_error_node(parser, token->offset);
		}
		if (entry->var->kind == OBJ_ENUM_CONST)
		{
			/* An enumeration constant has type int, unless the enumeration has
			   a C23 fixed underlying type, in which case it has the enumerated
			   type. A constexpr object keeps its declared type. */
			Type* constant_type = type_int();
			if (entry->var->is_constexpr)
			{
				constant_type = entry->var->type;
			}
			else if (entry->var->type != NULL && entry->var->type->has_fixed_underlying)
			{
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
	/* A ',' or ';' where an operand was missing still separates or ends what
	   encloses the expression, so it is left for that to take; any other
	   token is skipped so that parsing always moves on. */
	if (token->kind != T_COMMA && token->kind != T_SEMI) advance(parser);
	return new_error_node(parser, token->offset);
}

static Node* parse_call(Parser* parser, Node* callee)
{
	Node* node = new_node(parser, ND_CALL, callee->offset);
	Type* function_type = NULL;
	Node* args_tail = NULL;
	Param* param = NULL;
	int index = 0;

	callee = decay(parser, callee);
	if (callee->type != NULL && callee->type->kind == TY_PTR && callee->type->base != NULL &&
	    callee->type->base->kind == TY_FUNC)
	{
		function_type = callee->type->base;
	}
	else
	{
		if (!callee->is_error)
		{
			diag_error(parser->diagnostics, "ddc.type.not-callable", callee->offset, "called object is not a function");
		}
		function_type = type_function(parser->arena, type_int());
	}
	param = function_type->params;
	node->lhs = callee;
	node->type = function_type->base != NULL ? function_type->base : type_int();
	note_expression_child(parser, node, callee);

	nest_enter(parser, peek(parser)->offset);
	expect(parser, T_LPAREN);
	while (!at(parser, T_RPAREN) && !at(parser, T_EOF))
	{
		Node* argument = parse_assignment(parser);
		argument = decay(parser, argument);
		if (param != NULL)
		{
			argument = convert_to(parser, argument, param->type);
			param = param->next;
		}
		else if (argument->type != NULL)
		{
			/* Default argument promotions for variadic and unprototyped calls. */
			if (argument->type->kind == TY_FLOAT)
			{
				argument = convert_to(parser, argument, type_double());
			}
			else if (type_is_integer(argument->type) &&
			         (argument->type->size < type_int()->size || type_rank(argument->type) < type_rank(type_int())))
			{
				argument = convert_to(parser, argument, type_promote(argument->type));
			}
		}
		argument->next = NULL;
		if (args_tail == NULL)
		{
			node->args = argument;
		}
		else
		{
			args_tail->next = argument;
		}
		args_tail = argument;
		note_expression_child(parser, node, argument);
		index += 1;
		if (!accept(parser, T_COMMA)) break;
	}
	expect(parser, T_RPAREN);
	nest_leave(parser);
	node->arg_count = index;
	if (function_type->has_prototype && !function_type->is_variadic && index != function_type->param_count)
	{
		diag_error(parser->diagnostics, "ddc.type.argument-count", node->offset,
		           "function expects %d argument(s) but %d were given", function_type->param_count, index);
	}
	return node;
}

/* Offers the other member operator, but only when the swap would resolve: a
   suggestion that does not compile is worse than no suggestion at all. */
static void suggest_member_operator(Parser* parser, Diagnostic* diagnostic, Type* record, const Token* operator_token,
                                    const Token* name_token, const char* replacement)
{
	DiagFix* fix;
	if (diagnostic == NULL || record == NULL || !type_is_record(record)) return;
	if (name_token->text == NULL || !token_is_editable(operator_token)) return;
	if (type_find_member(record, name_token->text) == NULL) return;
	fix = diag_fix(parser->diagnostics, diagnostic, "use '%s' to reach the member", replacement);
	diag_fix_replace(parser->diagnostics, fix,
	                 diag_span(operator_token->offset, operator_token->offset + operator_token->length), replacement);
}

static Node* parse_member_access(Parser* parser, Node* base, int through_pointer)
{
	Token* name_token;
	Token* operator_token = peek(parser);
	Member* member;
	Node* node;
	Diagnostic* diagnostic;
	int offset = operator_token->offset;
	advance(parser); /* '.' or '->' */
	name_token = expect(parser, T_IDENT);
	/* Either failure has been reported already; a member of it is no news. */
	if (base->is_error) return base;
	if (name_token->kind != T_IDENT) return new_error_node(parser, offset);

	if (through_pointer)
	{
		base = decay(parser, base);
		if (base->type == NULL || base->type->kind != TY_PTR)
		{
			diagnostic = diag_report(parser->diagnostics, DIAG_ERROR, "ddc.type.arrow-on-non-pointer", NULL,
			                         diag_point(offset), "'->' applied to a non-pointer");
			suggest_member_operator(parser, diagnostic, base->type, operator_token, name_token, ".");
			return new_error_node(parser, offset);
		}
		node = new_unary(parser, ND_DEREF, base, offset);
		node->type = base->type->base;
		base = node;
	}
	if (base->type == NULL || !type_is_record(base->type))
	{
		diagnostic = diag_report(parser->diagnostics, DIAG_ERROR, "ddc.type.member-on-non-record", NULL,
		                         diag_point(offset), "member access on non-struct type '%s'",
		                         describe(parser, base != NULL ? base->type : NULL));
		if (!through_pointer && base->type != NULL && base->type->kind == TY_PTR)
		{
			suggest_member_operator(parser, diagnostic, base->type->base, operator_token, name_token, "->");
		}
		return new_error_node(parser, offset);
	}
	member = type_find_member(base->type, name_token->text != NULL ? name_token->text : "");
	if (member == NULL)
	{
		diag_error(parser->diagnostics, "ddc.type.unknown-member", name_token->offset, "no member named '%s' in '%s'",
		           name_token->text != NULL ? name_token->text : "?", describe(parser, base->type));
		return new_error_node(parser, offset);
	}
	/* A member of an anonymous struct or union is reached through it, one
	   access per level, so each level adds its own offset. */
	for (;;)
	{
		node = new_unary(parser, ND_MEMBER, base, offset);
		node->member = member;
		node->type = qualify(parser, member->type, base->type->is_const, base->type->is_volatile);
		if (member->name != NULL || parser->stopped) return node;
		base = node;
		member = type_find_member(member->type, name_token->text);
	}
}

/* Applies postfix suffixes to an already-parsed primary expression. Compound
   literals reuse this so that `(struct P){1, 2}.x` works. */
static Node* parse_postfix_suffixes(Parser* parser, Node* node)
{
	for (;;)
	{
		int offset = peek(parser)->offset;
		if (at(parser, T_LBRACKET))
		{
			Node* index;
			Node* sum;
			nest_enter(parser, offset);
			advance(parser);
			index = parse_expression(parser);
			expect(parser, T_RBRACKET);
			nest_leave(parser);
			sum = build_add(parser, node, index, offset);
			if (sum->type == NULL || sum->type->kind != TY_PTR)
			{
				if (!node->is_error && !index->is_error && !sum->is_error)
				{
					diag_error(parser->diagnostics, "ddc.type.not-subscriptable", offset,
					           "subscripted value is not a pointer");
				}
				node = new_error_node(parser, offset);
				continue;
			}
			node = new_unary(parser, ND_DEREF, sum, offset);
			node->type = sum->type->base;
			continue;
		}
		if (at(parser, T_LPAREN))
		{
			node = parse_call(parser, node);
			continue;
		}
		if (at(parser, T_DOT))
		{
			node = parse_member_access(parser, node, 0);
			continue;
		}
		if (at(parser, T_ARROW))
		{
			node = parse_member_access(parser, node, 1);
			continue;
		}
		if (at(parser, T_INC) || at(parser, T_DEC))
		{
			NodeKind kind = at(parser, T_INC) ? ND_POSTINC : ND_POSTDEC;
			Node* result;
			advance(parser);
			require_lvalue(parser, node, "'++'/'--'");
			result = new_unary(parser, kind, node, offset);
			result->type = node->type;
			result->int_value = 1;
			if (node->type != NULL && node->type->kind == TY_PTR && node->type->base != NULL)
			{
				result->int_value = node->type->base->size;
			}
			node = result;
			continue;
		}
		return node;
	}
}

static Node* parse_postfix(Parser* parser)
{
	return parse_postfix_suffixes(parser, parse_primary(parser));
}

/* The operand of a unary operator or a cast at `offset`, one level deeper. */
static Node* parse_operand(Parser* parser, int offset)
{
	Node* operand;
	nest_enter(parser, offset);
	operand = parse_cast_expression(parser);
	nest_leave(parser);
	return operand;
}

static Node* parse_unary(Parser* parser)
{
	Token* token = peek(parser);
	int offset = token->offset;

	switch (token->kind)
	{
	case T_PLUS:
	{
		Node* operand;
		advance(parser);
		operand = decay(parser, parse_operand(parser, offset));
		if (operand->type != NULL && type_is_integer(operand->type))
		{
			operand = convert_to(parser, operand, type_promote(operand->type));
		}
		return operand;
	}
	case T_MINUS:
	{
		Node* operand;
		Node* node;
		advance(parser);
		operand = decay(parser, parse_operand(parser, offset));
		if (operand->type == NULL || !type_is_arithmetic(operand->type))
		{
			diag_error(parser->diagnostics, "ddc.type.invalid-negation", offset,
			           "unary '-' requires an arithmetic operand");
			return new_error_node(parser, offset);
		}
		operand = convert_to(parser, operand, type_promote(operand->type));
		node = new_unary(parser, ND_NEG, operand, offset);
		node->type = operand->type;
		return node;
	}
	case T_TILDE:
	{
		Node* operand;
		Node* node;
		advance(parser);
		operand = decay(parser, parse_operand(parser, offset));
		if (operand->type == NULL || !type_is_integer(operand->type))
		{
			diag_error(parser->diagnostics, "ddc.type.invalid-bitnot", offset, "'~' requires an integer operand");
			return new_error_node(parser, offset);
		}
		operand = convert_to(parser, operand, type_promote(operand->type));
		node = new_unary(parser, ND_BITNOT, operand, offset);
		node->type = operand->type;
		return node;
	}
	case T_BANG:
	{
		Node* node;
		advance(parser);
		node = new_unary(parser, ND_NOT, to_condition(parser, parse_operand(parser, offset)), offset);
		node->type = type_int();
		return node;
	}
	case T_AMP:
	{
		Node* operand;
		Node* node;
		advance(parser);
		operand = parse_operand(parser, offset);
		if (operand->type != NULL && operand->type->kind == TY_FUNC) return decay(parser, operand);
		if (operand->is_error) return operand;
		if (!is_lvalue(operand))
		{
			diag_error(parser->diagnostics, "ddc.type.not-addressable", offset,
			           "cannot take the address of this expression");
			return new_error_node(parser, offset);
		}
		node = new_unary(parser, ND_ADDR, operand, offset);
		node->type = type_pointer_to(parser->arena, operand->type);
		return node;
	}
	case T_STAR:
	{
		Node* operand;
		Node* node;
		advance(parser);
		operand = decay(parser, parse_operand(parser, offset));
		if (operand->is_error) return operand;
		if (operand->type == NULL || operand->type->kind != TY_PTR)
		{
			diag_error(parser->diagnostics, "ddc.type.not-dereferenceable", offset, "cannot dereference a non-pointer");
			return new_error_node(parser, offset);
		}
		node = new_unary(parser, ND_DEREF, operand, offset);
		node->type = operand->type->base;
		return node;
	}
	case T_INC:
	case T_DEC:
	{
		NodeKind operation = token->kind == T_INC ? ND_ADD : ND_SUB;
		Node* target;
		Node* node;
		advance(parser);
		nest_enter(parser, offset);
		target = parse_unary(parser);
		nest_leave(parser);
		require_lvalue(parser, target, "'++'/'--'");
		/* `++x` is `x += 1`: compound assignment scales a pointer operand by
		   the element size itself, so the delta stays one element. An
		   arithmetic operand is incremented in the promoted type and converted
		   back, which keeps a _Bool at 0 or 1. */
		node = new_unary(parser, ND_OP_ASSIGN, target, offset);
		node->op = operation;
		node->rhs = new_number(parser, 1, type_ptrdiff_t(), offset);
		node->type = target->type;
		node->arith_type = target->type;
		if (target->type != NULL && type_is_arithmetic(target->type))
		{
			node->arith_type = type_usual_arithmetic(target->type, type_int());
		}
		return node;
	}
	default: break;
	}
	return parse_postfix(parser);
}

static Node* parse_cast_expression(Parser* parser)
{
	if (at(parser, T_LPAREN) && is_typename(parser, 1))
	{
		/* One level for the cast or compound literal: its type name, and its
		   operand or initialiser list. */
		int offset = peek(parser)->offset;
		Type* target;
		Node* operand;
		Node* node;
		nest_enter(parser, offset);
		advance(parser);
		target = parse_type_name(parser);
		expect(parser, T_RPAREN);
		if (at(parser, T_LBRACE))
		{
			/* C99 compound literal: an unnamed object of the given type. At
			   block scope it has automatic storage and is re-initialised each
			   time it is evaluated; at file scope it is static. */
			InitElem* elements = NULL;
			InitElem* elements_tail = NULL;
			if (target->kind == TY_ARRAY && target->length < 0)
			{
				target = type_clone(parser->arena, target);
			}
			else
			{
				require_complete(parser, target, offset);
			}

			if (parser->current_function == NULL)
			{
				Obj* object = new_object(parser, OBJ_GLOBAL, unique_name(parser, "__ddc_compound"), target, offset);
				object->is_static = 1;
				object->is_definition = 1;
				append_global(parser, object);
				parse_initializer(parser, target, 0, &elements, &elements_tail);
				build_global_image(parser, object, elements);
				node = new_node(parser, ND_VAR, offset);
				node->var = object;
				node->type = object->type;
				nest_leave(parser);
				return parse_postfix_suffixes(parser, node);
			}

			{
				Obj* object = new_local(parser, NULL, target, offset);
				InitElem* element;
				object->is_definition = 1;
				object->is_compound_literal = 1;
				parse_initializer(parser, target, 0, &elements, &elements_tail);
				node = new_node(parser, ND_COMPOUND_LITERAL, offset);
				node->var = object;
				node->type = object->type;
				node->init_list = elements;
				node->has_initializer = 1;
				for (element = elements; element != NULL; element = element->next)
				{
					note_expression_child(parser, node, element->expr);
				}
				nest_leave(parser);
				return parse_postfix_suffixes(parser, node);
			}
		}
		operand = decay(parser, parse_cast_expression(parser));
		nest_leave(parser);
		if (operand->type != NULL && !check_conversion(parser, operand, target)) return new_error_node(parser, offset);
		node = new_unary(parser, ND_CAST, operand, offset);
		node->type = target;
		return fold_floating_cast(parser, node);
	}
	return parse_unary(parser);
}

static Node* parse_binary_expression(Parser* parser, int minimum_precedence)
{
	Node* left = parse_cast_expression(parser);
	for (;;)
	{
		const BinaryRule* rule = find_binary_rule(current_kind(parser));
		int offset;
		Node* right;
		if (rule == NULL || rule->precedence < minimum_precedence) return left;
		offset = peek(parser)->offset;
		advance(parser);
		right = parse_binary_expression(parser, rule->precedence + 1);
		if (rule->node == ND_LOGAND || rule->node == ND_LOGOR)
		{
			Node* node = new_binary(parser, rule->node, to_condition(parser, left), to_condition(parser, right),
			                        offset);
			node->type = type_int();
			left = node;
			continue;
		}
		if (rule->swap_operands)
		{
			left = build_binary(parser, rule->node, right, left, offset);
		}
		else
		{
			left = build_binary(parser, rule->node, left, right, offset);
		}
	}
}

static int is_void_null_constant(Node* node)
{
	const Type* base = node->type->base;
	long long value;
	if (base->kind != TY_VOID || base->is_const || base->is_volatile) return 0;
	/* nullptr is represented as a number of type void*. A cast must be from
	   an integer expression, not another pointer or a floating expression. */
	return (node->kind == ND_NUM && node->int_value == 0) ||
	       (node->kind == ND_CAST && type_is_integer(node->lhs->type) && query_constant(node->lhs, &value) &&
	        value == 0);
}

static Node* parse_conditional(Parser* parser)
{
	Node* condition = parse_binary_expression(parser, 1);
	Node* node;
	int offset;
	if (!at(parser, T_QUESTION)) return condition;
	offset = peek(parser)->offset;
	advance(parser);
	node = new_node(parser, ND_COND, offset);
	node->cond = to_condition(parser, condition);
	/* Each '?:' is one level, so a chain of them nests one level per operator. */
	nest_enter(parser, offset);
	node->then_arm = decay(parser, parse_expression(parser));
	expect(parser, T_COLON);
	node->else_arm = decay(parser, parse_conditional(parser));
	nest_leave(parser);

	if (node->then_arm->type != NULL && node->else_arm->type != NULL)
	{
		if (node->then_arm->type->kind == TY_VOID || node->else_arm->type->kind == TY_VOID)
		{
			node->type = type_void();
		}
		else if (type_is_arithmetic(node->then_arm->type) && type_is_arithmetic(node->else_arm->type))
		{
			Type* common = type_usual_arithmetic(node->then_arm->type, node->else_arm->type);
			node->then_arm = convert_to(parser, node->then_arm, common);
			node->else_arm = convert_to(parser, node->else_arm, common);
			node->type = common;
		}
		else
		{
			Type* left = node->then_arm->type;
			Type* right = node->else_arm->type;
			node->type = left->kind == TY_PTR ? left : right;
			if (left->kind == TY_PTR && right->kind == TY_PTR)
			{
				Type* a = left->base;
				Type* b = right->base;
				Type* pointee = a;
				if (is_void_null_constant(node->then_arm)) pointee = b;
				else if ((a->kind == TY_VOID || b->kind == TY_VOID) && !is_void_null_constant(node->else_arm))
				{
					pointee = type_void();
				}
				pointee = qualify(parser, pointee, a->is_const || b->is_const, a->is_volatile || b->is_volatile);
				node->type = type_pointer_to(parser->arena, pointee);
			}
			node->then_arm = convert_to(parser, node->then_arm, node->type);
			node->else_arm = convert_to(parser, node->else_arm, node->type);
		}
	}
	else
	{
		node->type = type_int();
	}
	note_expression_child(parser, node, node->cond);
	note_expression_child(parser, node, node->then_arm);
	note_expression_child(parser, node, node->else_arm);
	return node;
}

static NodeKind compound_operation(TokenKind kind)
{
	switch (kind)
	{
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

/* Checks the operand types of `left op= value` as the plain operator would. */
static int check_compound_operands(Parser* parser, NodeKind operation, Node* left, Node* value, int offset)
{
	if (left->is_error || value->is_error || left->type == NULL || value->type == NULL) return 1;
	switch (operation)
	{
	case ND_SHL:
	case ND_SHR:
		if (type_is_integer(left->type) && type_is_integer(value->type)) return 1;
		diag_error(parser->diagnostics, "ddc.type.invalid-shift-operand", offset,
		           "operand of shift operator is not an integer");
		return 0;
	case ND_MOD:
	case ND_BITAND:
	case ND_BITOR:
	case ND_BITXOR:
		if (type_is_integer(left->type) && type_is_integer(value->type)) return 1;
		diag_error(parser->diagnostics, "ddc.type.expected-integer", offset,
		           "operand of integer operator is not an integer");
		return 0;
	default: break;
	}
	if (type_is_arithmetic(left->type) && type_is_arithmetic(value->type)) return 1;
	if ((operation == ND_ADD || operation == ND_SUB) && left->type->kind == TY_PTR && type_is_integer(value->type))
	{
		require_complete(parser, left->type->base, offset);
		return 1;
	}
	diag_error(parser->diagnostics, "ddc.type.invalid-arithmetic", offset, "invalid operands to compound assignment");
	return 0;
}

static Node* parse_assignment(Parser* parser)
{
	Node* left = parse_conditional(parser);
	int offset = peek(parser)->offset;

	if (at(parser, T_ASSIGN))
	{
		Node* node;
		Node* value;
		advance(parser);
		require_lvalue(parser, left, "assignment");
		nest_enter(parser, offset);
		value = decay(parser, parse_assignment(parser));
		nest_leave(parser);
		value = convert_to(parser, value, left->type);
		node = new_binary(parser, ND_ASSIGN, left, value, offset);
		node->type = left->type;
		return node;
	}

	{
		NodeKind operation = compound_operation(current_kind(parser));
		if (operation != ND_NULL)
		{
			Node* node;
			Node* value;
			advance(parser);
			require_lvalue(parser, left, "compound assignment");
			nest_enter(parser, offset);
			value = decay(parser, parse_assignment(parser));
			nest_leave(parser);
			if (!check_compound_operands(parser, operation, left, value, offset)) return new_error_node(parser, offset);
			node = new_binary(parser, ND_OP_ASSIGN, left, value, offset);
			node->op = operation;
			node->type = left->type;
			if (operation == ND_SHL || operation == ND_SHR)
			{
				node->arith_type = type_promote(left->type);
			}
			else if (left->type != NULL && left->type->kind == TY_PTR)
			{
				node->arith_type = left->type;
			}
			else if (left->type != NULL && value->type != NULL && type_is_arithmetic(left->type) &&
			         type_is_arithmetic(value->type))
			{
				node->arith_type = type_usual_arithmetic(left->type, value->type);
			}
			else
			{
				node->arith_type = left->type;
			}
			return node;
		}
	}
	return left;
}

static Node* parse_expression(Parser* parser)
{
	Node* node = parse_assignment(parser);
	while (at(parser, T_COMMA))
	{
		int offset = peek(parser)->offset;
		Node* right;
		advance(parser);
		right = decay(parser, parse_assignment(parser));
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
static int parse_constexpr_declaration(Parser* parser, Storage* storage, Type* type, const char* name, int name_offset)
{
	Obj* constant;
	long long value = 0;
	if (!storage->is_constexpr || name == NULL) return 0;
	if (type == NULL || !type_is_integer(type)) return 0;
	if (!accept(parser, T_ASSIGN))
	{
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

static void check_noreturn_declaration(Parser* parser, Storage* storage, Type* type, const char* name)
{
	if (storage->is_noreturn && (name == NULL || type == NULL || type->kind != TY_FUNC || storage->is_typedef))
	{
		diag_error(parser->diagnostics, "ddc.sema.invalid-noreturn", storage->noreturn_offset,
		           "'noreturn' applies only to a function, not an object or typedef");
	}
}

/* The global named `name`, wherever it was declared. */
static Obj* find_global(Parser* parser, const char* name)
{
	Obj* object;
	for (object = parser->globals_head; object != NULL; object = object->next)
	{
		if (object->kind == OBJ_GLOBAL && strcmp(object->name, name) == 0) return object;
	}
	return NULL;
}

/* Whether two declarations of one object or function agree: the same type, but
   that an array may leave out its length and a function its parameters. */
static int same_declared_type(const Type* left, const Type* right)
{
	const Param* a;
	const Param* b;
	if (type_equal(left, right)) return 1;
	if (left->kind != right->kind) return 0;
	switch (left->kind)
	{
	case TY_PTR: return same_declared_type(left->base, right->base);
	case TY_ARRAY:
		return (left->length < 0 || right->length < 0 || left->length == right->length) &&
		       same_declared_type(left->base, right->base);
	case TY_FUNC:
		if (!same_declared_type(left->base, right->base)) return 0;
		if (!left->has_prototype || !right->has_prototype) return 1;
		if (left->is_variadic != right->is_variadic) return 0;
		for (a = left->params, b = right->params; a != NULL && b != NULL; a = a->next, b = b->next)
		{
			if (!same_declared_type(a->type, b->type)) return 0;
		}
		return a == NULL && b == NULL;
	default: return 0;
	}
}

/* Another declaration of an object or function already declared. The type that
   says more is kept. */
static void redeclare(Parser* parser, Obj* object, Type* type, int offset)
{
	if (!same_declared_type(object->type, type))
	{
		Diagnostic* diagnostic = diag_report(parser->diagnostics, DIAG_ERROR, "ddc.sema.conflicting-declaration", NULL,
		                                     diag_point(offset), "conflicting declaration of '%s'", object->name);
		diag_attach_note(parser->diagnostics, diagnostic, diag_point(object->offset),
		                 "the earlier declaration is here");
	}
	if (type->kind == TY_FUNC ? type->has_prototype : type->is_complete) object->type = type;
}

static Obj* declare_function(Parser* parser, const char* name, Type* type, int offset, Storage* storage)
{
	Obj* function;
	for (function = parser->globals_head; function != NULL; function = function->next)
	{
		if (function->kind == OBJ_FUNCTION && strcmp(function->name, name) == 0) break;
	}
	if (function == NULL)
	{
		function = new_object(parser, OBJ_FUNCTION, name, type, offset);
		append_global(parser, function);
	}
	else
	{
		redeclare(parser, function, type, offset);
	}
	if (storage->is_static) function->is_static = 1;
	if (storage->is_noreturn) function->is_noreturn = 1;
	scope_declare(parser, name)->var = function;
	return function;
}

static Node* parse_local_declaration(Parser* parser)
{
	Storage storage;
	Type* base;
	Node* head = NULL;
	Node* tail = NULL;
	int errors = parser->diagnostics->error_count;
	memset(&storage, 0, sizeof(storage));
	base = parse_declspec(parser, &storage);

	if (accept_declaration_end(parser))
	{
		check_noreturn_declaration(parser, &storage, NULL, NULL);
		return NULL;
	}

	for (;;)
	{
		const char* name = NULL;
		int name_offset = peek(parser)->offset;
		Storage attributes;
		Type* type;
		int declared_align;
		memcpy(&attributes, &storage, sizeof(attributes));
		type = parse_declarator(parser, base, &name, &name_offset, &attributes);
		declared_align = checked_alignment(parser, type, &storage, name_offset);
		check_noreturn_declaration(parser, &attributes, type, name);

		if (parse_constexpr_declaration(parser, &storage, type, name, name_offset))
		{
			if (!accept(parser, T_COMMA)) break;
			continue;
		}

		/* C23 `auto x = expr;`. The declared type is whatever the initialiser
		   has, after array and function decay. */
		if (base->kind == TY_AUTO)
		{
			Obj* object;
			Node* declaration;
			Node* value;
			if (name == NULL)
			{
				diag_error(parser->diagnostics, "ddc.parse.missing-declarator-name", name_offset,
				           "declaration without a name");
				break;
			}
			if (type->kind != TY_AUTO)
			{
				diag_error(parser->diagnostics, "ddc.sema.auto-declarator", name_offset,
				           "'auto' cannot be combined with a declarator on '%s'", name);
			}
			if (!accept(parser, T_ASSIGN))
			{
				diag_error(parser->diagnostics, "ddc.sema.auto-needs-initialiser", name_offset,
				           "'auto' requires an initialiser for '%s'", name);
				if (!accept(parser, T_COMMA)) break;
				continue;
			}
			value = decay(parser, parse_assignment(parser));
			type = value != NULL && value->type != NULL ? value->type : type_int();
			if (type->is_const || type->is_volatile)
			{
				type = type_clone(parser->arena, type);
				type->is_const = 0;
				type->is_volatile = 0;
			}
			if (scope_lookup_local(parser, name) != NULL)
			{
				diag_error(parser->diagnostics, "ddc.sema.redeclaration", name_offset, "redeclaration of '%s'", name);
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
			if (tail == NULL)
			{
				head = declaration;
			}
			else
			{
				tail->next = declaration;
			}
			tail = declaration;
			if (!accept(parser, T_COMMA)) break;
			continue;
		}

		if (storage.is_typedef)
		{
			if (name != NULL) scope_declare(parser, name)->type_def = type;
			if (!accept(parser, T_COMMA)) break;
			continue;
		}
		if (name == NULL)
		{
			diag_error(parser->diagnostics, "ddc.parse.missing-declarator-name", name_offset,
			           "declaration without a name");
			if (!accept(parser, T_COMMA)) break;
			continue;
		}
		if (type->kind == TY_FUNC)
		{
			Obj* object = declare_function(parser, name, type, name_offset, &attributes);
			object->is_extern = 1;
			if (!accept(parser, T_COMMA)) break;
			continue;
		}

		if (storage.is_extern)
		{
			Obj* object = find_global(parser, name);
			if (object == NULL)
			{
				object = new_global(parser, name, type, name_offset);
				object->is_extern = 1;
				object->align = declared_align;
				parser->extern_in_block = 1;
			}
			else
			{
				redeclare(parser, object, type, name_offset);
				if (declared_align > object->align) object->align = declared_align;
				scope_declare(parser, name)->var = object;
			}
			if (!accept(parser, T_COMMA)) break;
			continue;
		}

		if (type->kind == TY_ARRAY && type->length < 0)
		{
			/* The initialiser completes the type, which a typedef may share. */
			type = type_clone(parser->arena, type);
			if (!at(parser, T_ASSIGN))
			{
				diag_error(parser->diagnostics, "ddc.sema.array-unknown-size", name_offset,
				           "array '%s' has an unknown size", name);
			}
		}
		else
		{
			require_complete(parser, type, name_offset);
		}

		if (storage.is_static)
		{
			Obj* object;
			const char* owner = parser->current_function != NULL ? parser->current_function->name : "static";
			/* Sized to fit: a truncated name would let two static locals of a
			   long-named function share one symbol. */
			int length = snprintf(NULL, 0, "__ddc_%s_%s_%d", owner, name, parser->anonymous_counter);
			char* symbol = (char*)arena_alloc(parser->arena, (size_t)length + 1);
			snprintf(symbol, (size_t)length + 1, "__ddc_%s_%s_%d", owner, name, parser->anonymous_counter);
			parser->anonymous_counter += 1;
			object = new_object(parser, OBJ_GLOBAL, symbol, type, name_offset);
			object->is_static = 1;
			object->is_definition = 1;
			object->align = declared_align;
			append_global(parser, object);
			scope_declare(parser, name)->var = object;
			if (accept(parser, T_ASSIGN))
			{
				InitElem* elements = NULL;
				InitElem* elements_tail = NULL;
				parse_initializer(parser, type, 0, &elements, &elements_tail);
				build_global_image(parser, object, elements);
			}
			else
			{
				object->init_bytes = (char*)arena_alloc(parser->arena, (size_t)(type->size > 0 ? type->size : 1));
				object->init_size = type->size > 0 ? type->size : 1;
			}
			if (!accept(parser, T_COMMA)) break;
			continue;
		}

		{
			Obj* object;
			Node* declaration;
			if (scope_lookup_local(parser, name) != NULL)
			{
				diag_error(parser->diagnostics, "ddc.sema.redeclaration", name_offset, "redeclaration of '%s'", name);
			}
			check_shadowing(parser, name, name_offset);
			object = new_local(parser, name, type, name_offset);
			object->is_definition = 1;
			object->is_maybe_unused = storage.is_maybe_unused;
			object->align = declared_align;
			declaration = new_node(parser, ND_VAR_DECL, name_offset);
			declaration->var = object;
			if (accept(parser, T_ASSIGN))
			{
				InitElem* elements_tail = NULL;
				declaration->has_initializer = 1;
				parse_initializer(parser, type, 0, &declaration->init_list, &elements_tail);
			}
			if (tail == NULL)
			{
				head = declaration;
			}
			else
			{
				tail->next = declaration;
			}
			tail = declaration;
		}
		if (!accept(parser, T_COMMA)) break;
	}
	expect_terminator(parser, errors);
	return head;
}

/* static_assert(expr) or static_assert(expr, "message"). C23 makes the message
   optional; C11's _Static_assert always required it, but accepting both here
   costs nothing and the standard being targeted is checked by the caller. */
static void parse_static_assert(Parser* parser)
{
	int offset = peek(parser)->offset;
	long long value = 0;
	const char* message = NULL;
	expect(parser, T_KW_STATIC_ASSERT);
	expect(parser, T_LPAREN);
	value = parse_const_expression(parser);
	if (accept(parser, T_COMMA))
	{
		if (at(parser, T_STR_LIT))
		{
			message = peek(parser)->string_data;
			advance(parser);
		}
		else
		{
			diag_error(parser->diagnostics, "ddc.parse.expected-token", peek(parser)->offset,
			           "expected a string literal in 'static_assert'");
		}
	}
	expect(parser, T_RPAREN);
	expect(parser, T_SEMI);
	if (value == 0)
	{
		if (message != NULL)
		{
			diag_error(parser->diagnostics, "ddc.sema.static-assert-failed", offset, "static assertion failed: %s",
			           message);
		}
		else
		{
			diag_error(parser->diagnostics, "ddc.sema.static-assert-failed", offset, "static assertion failed");
		}
	}
}

static FlowPoint** label_chain(ControlFlow* flow, const char* name)
{
	unsigned hash = 0;
	for (; *name != '\0'; name += 1) hash = hash * 31u + (unsigned char)*name;
	return &flow->labels[hash % FLOW_LABEL_CHAINS];
}

static void collect_control_flow(Node* node, Arena* arena, ControlFlow* flow, FlowScope* scope, Node* deferred,
                                 Node* break_target, Node* continue_target, Node* switch_target)
{
	for (; node != NULL; node = node->next)
	{
		FlowPoint* point = (FlowPoint*)arena_alloc(arena, sizeof(FlowPoint));
		FlowScope* inner = scope;
		Node* inner_deferred = deferred;
		Node* inner_break = break_target;
		Node* inner_continue = continue_target;
		Node* inner_switch = switch_target;
		InitElem* element;
		if (node->kind == ND_BLOCK)
		{
			inner = (FlowScope*)arena_alloc(arena, sizeof(FlowScope));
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
		node->flow_point = point;
		if (node->kind == ND_LABEL)
		{
			FlowPoint** chain = label_chain(flow, node->label);
			point->next_label = *chain;
			*chain = point;
		}
		if (node->kind == ND_DEFER)
		{
			FlowDefer* entry = (FlowDefer*)arena_alloc(arena, sizeof(FlowDefer));
			entry->node = node;
			entry->order = point->order;
			entry->index = flow->defer_count++;
			/* NOLINTNEXTLINE(clang-analyzer-core.NullDereference): a function's body is a block, so inner is set */
			entry->next = inner->defers;
			inner->defers = entry;
			inner_deferred = node;
		}
		if (node->kind == ND_WHILE || node->kind == ND_DO || node->kind == ND_FOR)
		{
			inner_break = node;
			inner_continue = node;
		}
		if (node->kind == ND_SWITCH)
		{
			inner_break = node;
			inner_switch = node;
		}
		if (node->kind == ND_BREAK) point->jump_target = break_target;
		if (node->kind == ND_CONTINUE) point->jump_target = continue_target;
		if (node->kind == ND_CASE) point->jump_target = switch_target;
		collect_control_flow(node->lhs, arena, flow, inner, inner_deferred, inner_break, inner_continue, inner_switch);
		collect_control_flow(node->rhs, arena, flow, inner, inner_deferred, inner_break, inner_continue, inner_switch);
		collect_control_flow(node->cond, arena, flow, inner, inner_deferred, inner_break, inner_continue, inner_switch);
		collect_control_flow(node->init, arena, flow, inner, inner_deferred, inner_break, inner_continue, inner_switch);
		collect_control_flow(node->step, arena, flow, inner, inner_deferred, inner_break, inner_continue, inner_switch);
		collect_control_flow(node->then_arm, arena, flow, inner, inner_deferred, inner_break, inner_continue,
		                     inner_switch);
		collect_control_flow(node->else_arm, arena, flow, inner, inner_deferred, inner_break, inner_continue,
		                     inner_switch);
		collect_control_flow(node->body, arena, flow, inner, inner_deferred, inner_break, inner_continue, inner_switch);
		collect_control_flow(node->args, arena, flow, inner, inner_deferred, inner_break, inner_continue, inner_switch);
		for (element = node->init_list; element != NULL; element = element->next)
		{
			collect_control_flow(element->expr, arena, flow, inner, inner_deferred, inner_break, inner_continue,
			                     inner_switch);
		}
	}
}

void parse_control_flow(Node* body, Arena* arena, ControlFlow* flow)
{
	memset(flow, 0, sizeof(*flow));
	collect_control_flow(body, arena, flow, NULL, NULL, NULL, NULL, NULL);
}

FlowPoint* parse_flow_point(ControlFlow* flow, Node* node)
{
	(void)flow;
	return node != NULL ? node->flow_point : NULL;
}

FlowPoint* parse_flow_label(ControlFlow* flow, const char* name)
{
	FlowPoint* point;
	for (point = *label_chain(flow, name); point != NULL; point = point->next_label)
	{
		if (strcmp(point->node->label, name) == 0) return point;
	}
	return NULL;
}

static int flow_scope_contains(FlowScope* outer, FlowScope* inner)
{
	for (; inner != NULL; inner = inner->parent)
	{
		if (inner == outer) return 1;
	}
	return 0;
}

static void check_defer_bypass(Parser* parser, FlowPoint* from, FlowPoint* to)
{
	FlowScope* scope;
	for (scope = to->scope; scope != NULL; scope = scope->parent)
	{
		FlowDefer* entry;
		for (entry = scope->defers; entry != NULL; entry = entry->next)
		{
			if (entry->order < to->order && (!flow_scope_contains(scope, from->scope) || from->order < entry->order))
			{
				diag_error(parser->diagnostics, "ddc.sema.defer-bypass",
				           from->node->kind == ND_SWITCH ? to->node->offset : from->node->offset,
				           "jump bypasses a 'defer' statement in the destination scope");
				return;
			}
		}
	}
}

static void check_function_control_flow(Parser* parser, Node* body)
{
	ControlFlow flow;
	FlowPoint* point;
	parse_control_flow(body, parser->arena, &flow);
	for (point = flow.points; point != NULL; point = point->next)
	{
		Node* node = point->node;
		FlowPoint* target = NULL;
		if (node->kind == ND_LABEL)
		{
			FlowPoint* other;
			for (other = point->next_label; other != NULL; other = other->next_label)
			{
				if (strcmp(other->node->label, node->label) == 0)
				{
					diag_error(parser->diagnostics, "ddc.sema.duplicate-label", node->offset, "duplicate label '%s'",
					           node->label);
					break;
				}
			}
		}
		else if (node->kind == ND_GOTO)
		{
			target = parse_flow_label(&flow, node->label);
			if (target == NULL)
			{
				diag_error(parser->diagnostics, "ddc.sema.undefined-label", node->offset, "use of undefined label '%s'",
				           node->label);
			}
			else if (point->deferred != target->deferred)
			{
				diag_error(parser->diagnostics, "ddc.sema.defer-jump", node->offset,
				           "'goto' may not enter or leave a deferred body");
			}
			else
			{
				check_defer_bypass(parser, point, target);
			}
		}
		else if (node->kind == ND_CASE)
		{
			target = parse_flow_point(&flow, point->jump_target);
			if (target != NULL)
			{
				if (point->deferred != target->deferred)
				{
					diag_error(parser->diagnostics, "ddc.sema.defer-jump", node->offset,
					           "switch dispatch may not enter a deferred body");
				}
				else
				{
					check_defer_bypass(parser, target, point);
				}
			}
		}
		else if (point->deferred != NULL)
		{
			if (node->kind == ND_RETURN)
			{
				diag_error(parser->diagnostics, "ddc.sema.defer-jump", node->offset,
				           "'return' may not appear inside a deferred body");
			}
			else if (node->kind == ND_BREAK || node->kind == ND_CONTINUE)
			{
				target = parse_flow_point(&flow, point->jump_target);
				if (target == NULL || point->deferred != target->deferred)
				{
					diag_error(parser->diagnostics, "ddc.sema.defer-jump", node->offset,
					           "'%s' may not leave a deferred body", node->kind == ND_BREAK ? "break" : "continue");
				}
			}
		}
	}
}

static Node* parse_secondary_block(Parser* parser)
{
	Node* statement;
	Node* block;
	if (at(parser, T_LBRACE))
	{
		/* A compound statement counts its own level. */
		statement = parse_compound_statement(parser);
	}
	else
	{
		nest_enter(parser, peek(parser)->offset);
		statement = parse_statement(parser);
		nest_leave(parser);
	}
	if (statement->kind == ND_BLOCK) return statement;
	block = new_node(parser, ND_BLOCK, statement->offset);
	block->body = statement;
	return block;
}

/* Whether a declaration, rather than a statement, starts here. Two names in a
   row are a declaration whose type name is unknown, which parse_declspec
   reports once. */
static int at_declaration(Parser* parser)
{
	if (is_typename(parser, 0)) return !(at(parser, T_IDENT) && peek_ahead(parser, 1)->kind == T_COLON);
	return at(parser, T_IDENT) && peek_ahead(parser, 1)->kind == T_IDENT &&
	       scope_lookup(parser, peek(parser)->text) == NULL;
}

static Node* parse_compound_statement(Parser* parser)
{
	Node* node = new_node(parser, ND_BLOCK, peek(parser)->offset);
	Node* tail = NULL;
	nest_enter(parser, node->offset);
	expect(parser, T_LBRACE);
	scope_enter(parser);
	while (!at(parser, T_RBRACE) && !at(parser, T_EOF))
	{
		Node* statement;
		if (at(parser, T_KW_STATIC_ASSERT))
		{
			parse_static_assert(parser);
			continue;
		}
		if (at_declaration(parser))
		{
			statement = parse_local_declaration(parser);
		}
		else
		{
			parser->in_block = 1;
			statement = parse_statement(parser);
		}
		while (statement != NULL)
		{
			Node* next = statement->next;
			statement->next = NULL;
			if (tail == NULL)
			{
				node->body = statement;
			}
			else
			{
				tail->next = statement;
			}
			tail = statement;
			statement = next;
		}
	}
	scope_leave(parser);
	expect(parser, T_RBRACE);
	nest_leave(parser);
	return node;
}

/* A case label's value once converted to the switch's promoted controlling
   type (C 6.8.4.2p5), so that case -1 and case 0xFFFFFFFF are one value in a
   switch on an unsigned int. */
static long long case_value_in(const Type* type, long long value)
{
	int bits = type != NULL && type_is_integer(type) ? type->size * 8 : 64;
	if (bits < 64)
	{
		unsigned long long mask = (1ull << bits) - 1ull;
		unsigned long long raw = (unsigned long long)value & mask;
		if (!type->is_unsigned && (raw >> (bits - 1)) != 0) raw |= ~mask;
		return (long long)raw;
	}
	return value;
}

/* No two case labels of one switch may have the same value (C 6.8.4.2p3).
   Labels register as they are read; the error goes to whichever of the two
   comes later in the source, and the note to the other. */
static void check_duplicate_case(Parser* parser, Node* node)
{
	const Type* type = parser->current_switch->cond != NULL ? parser->current_switch->cond->type : NULL;
	int as_unsigned = type != NULL && type->is_unsigned && type->size == 8;
	long long low = case_value_in(type, node->int_value);
	long long high = case_value_in(type, node->case_end);
	Node* other;
	for (other = parser->current_switch->case_next; other != NULL; other = other->case_next)
	{
		long long other_low = case_value_in(type, other->int_value);
		long long other_high = case_value_in(type, other->case_end);
		int overlap = as_unsigned ? (unsigned long long)low <= (unsigned long long)other_high &&
		                                (unsigned long long)other_low <= (unsigned long long)high
		                          : low <= other_high && other_low <= high;
		if (overlap)
		{
			int later = other->offset > node->offset ? other->offset : node->offset;
			int earlier = other->offset > node->offset ? node->offset : other->offset;
			long long value = low > other_low ? low : other_low;
			Diagnostic* diagnostic;
			if (as_unsigned)
			{
				diagnostic = diag_report(parser->diagnostics, DIAG_ERROR, "ddc.sema.duplicate-case", NULL,
				                         diag_point(later), "case value %llu is already used in this switch",
				                         (unsigned long long)value);
			}
			else
			{
				diagnostic = diag_report(parser->diagnostics, DIAG_ERROR, "ddc.sema.duplicate-case", NULL,
				                         diag_point(later), "case value %lld is already used in this switch", value);
			}
			diag_attach_note(parser->diagnostics, diagnostic, diag_point(earlier), "the earlier case is here");
			return;
		}
	}
}

/* A statement with no label or attribute before it. */
static Node* parse_unlabeled_statement(Parser* parser)
{
	Token* token = peek(parser);
	int offset = token->offset;

	switch (token->kind)
	{
	case T_LBRACE: return parse_compound_statement(parser);
	case T_KW_DEFER:
	{
		Node* node = new_node(parser, ND_DEFER, offset);
		advance(parser);
		node->body = parse_secondary_block(parser);
		return node;
	}
	case T_SEMI:
	{
		advance(parser);
		return new_node(parser, ND_BLOCK, offset);
	}
	case T_KW_IF:
	{
		/* An `else if` chain is parsed in a loop, but its else arms are
		   nested blocks in later passes. Keep the levels open until the
		   end of the chain, as for a series of explicit else blocks. */
		Node* first = NULL;
		Node* node = NULL;
		int else_levels = 0;
		for (;;)
		{
			Node* next = new_node(parser, ND_IF, peek(parser)->offset);
			advance(parser);
			expect(parser, T_LPAREN);
			next->cond = to_condition(parser, parse_expression(parser));
			expect(parser, T_RPAREN);
			next->then_arm = parse_secondary_block(parser);
			if (node == NULL)
			{
				first = next;
			}
			else
			{
				node->else_arm = new_node(parser, ND_BLOCK, next->offset);
				node->else_arm->body = next;
			}
			node = next;
			if (!accept(parser, T_KW_ELSE)) break;
			if (!at(parser, T_KW_IF))
			{
				node->else_arm = parse_secondary_block(parser);
				break;
			}
			nest_enter(parser, peek(parser)->offset);
			else_levels += 1;
			if (parser->stopped) break;
		}
		parser->nesting -= else_levels;
		return first;
	}
	case T_KW_WHILE:
	{
		Node* node = new_node(parser, ND_WHILE, offset);
		advance(parser);
		expect(parser, T_LPAREN);
		node->cond = to_condition(parser, parse_expression(parser));
		expect(parser, T_RPAREN);
		node->body = parse_secondary_block(parser);
		return node;
	}
	case T_KW_DO:
	{
		Node* node = new_node(parser, ND_DO, offset);
		advance(parser);
		node->body = parse_secondary_block(parser);
		expect(parser, T_KW_WHILE);
		expect(parser, T_LPAREN);
		node->cond = to_condition(parser, parse_expression(parser));
		expect(parser, T_RPAREN);
		expect(parser, T_SEMI);
		return node;
	}
	case T_KW_FOR:
	{
		Node* node = new_node(parser, ND_FOR, offset);
		advance(parser);
		expect(parser, T_LPAREN);
		scope_enter(parser);
		if (at(parser, T_SEMI))
		{
			advance(parser);
		}
		else if (is_typename(parser, 0))
		{
			node->init = parse_local_declaration(parser);
		}
		else
		{
			Node* expression = new_node(parser, ND_EXPR_STMT, peek(parser)->offset);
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
	case T_KW_SWITCH:
	{
		Node* node = new_node(parser, ND_SWITCH, offset);
		Node* saved = parser->current_switch;
		advance(parser);
		expect(parser, T_LPAREN);
		node->cond = parse_expression(parser);
		if (node->cond->type != NULL && type_is_integer(node->cond->type))
		{
			node->cond = convert_to(parser, node->cond, type_promote(node->cond->type));
		}
		else
		{
			diag_error(parser->diagnostics, "ddc.type.invalid-switch-condition", offset,
			           "switch requires an integer condition");
		}
		expect(parser, T_RPAREN);
		parser->current_switch = node;
		node->body = parse_secondary_block(parser);
		parser->current_switch = saved;
		return node;
	}
	case T_KW_RETURN:
	{
		Node* node = new_node(parser, ND_RETURN, offset);
		int errors = parser->diagnostics->error_count;
		advance(parser);
		if (!at(parser, T_SEMI))
		{
			Node* value = decay(parser, parse_expression(parser));
			if (parser->current_return != NULL && parser->current_return->kind == TY_VOID)
			{
				diag_error(parser->diagnostics, "ddc.type.return-value-in-void", offset,
				           "returning a value from a void function");
			}
			else
			{
				value = convert_to(parser, value, parser->current_return);
			}
			node->lhs = value;
		}
		else if (parser->current_return != NULL && parser->current_return->kind != TY_VOID)
		{
			diag_warning(parser->diagnostics, "ddc.sema.missing-return-value", "return-type", offset,
			             "return without a value in a non-void function");
		}
		expect_terminator(parser, errors);
		return node;
	}
	case T_KW_BREAK:
	{
		Node* node = new_node(parser, ND_BREAK, offset);
		advance(parser);
		expect(parser, T_SEMI);
		return node;
	}
	case T_KW_CONTINUE:
	{
		Node* node = new_node(parser, ND_CONTINUE, offset);
		advance(parser);
		expect(parser, T_SEMI);
		return node;
	}
	case T_KW_GOTO:
	{
		Node* node = new_node(parser, ND_GOTO, offset);
		Token* name;
		advance(parser);
		name = expect(parser, T_IDENT);
		if (name->kind != T_IDENT) return new_node(parser, ND_BLOCK, offset);
		node->label = name->text;
		expect(parser, T_SEMI);
		return node;
	}
	default: break;
	}

	{
		Node* node = new_node(parser, ND_EXPR_STMT, offset);
		int errors = parser->diagnostics->error_count;
		node->lhs = parse_expression(parser);
		expect_terminator(parser, errors);
		return node;
	}
}

/* A case or default label just read: it registers with the enclosing switch,
   or is reported outside one. Of two defaults, the error goes to whichever
   comes later in the source and the switch keeps the earlier. */
static void register_switch_label(Parser* parser, Node* node)
{
	Node* other;
	int offset = node->offset;
	if (parser->current_switch == NULL)
	{
		if (node->is_default)
		{
			diag_error(parser->diagnostics, "ddc.sema.default-outside-switch", offset,
			           "'default' outside of a switch statement");
		}
		else
		{
			diag_error(parser->diagnostics, "ddc.sema.case-outside-switch", offset,
			           "'case' outside of a switch statement");
		}
		return;
	}
	if (!node->is_default)
	{
		check_duplicate_case(parser, node);
		node->case_next = parser->current_switch->case_next;
		parser->current_switch->case_next = node;
		return;
	}
	other = parser->current_switch->default_case;
	if (other != NULL)
	{
		Diagnostic* diagnostic = diag_report(parser->diagnostics, DIAG_ERROR, "ddc.sema.duplicate-default", NULL,
		                                     diag_point(other->offset > offset ? other->offset : offset),
		                                     "a switch statement can have only one 'default' label");
		diag_attach_note(parser->diagnostics, diagnostic, diag_point(other->offset > offset ? offset : other->offset),
		                 "the other 'default' is here");
	}
	if (other == NULL || other->offset > offset) parser->current_switch->default_case = node;
}

/* A statement with any labels and attributes before it. A run of labels is
   read in a loop rather than nested: each label's statement is the next label,
   linked through `lhs`. */
static Node* parse_statement(Parser* parser)
{
	Node* first = NULL;
	Node* last = NULL;
	Node* statement;
	int label_levels = 0;
	int in_block = parser->in_block;
	parser->in_block = 0;
	for (;;)
	{
		int offset = peek(parser)->offset;
		Node* label;
		/* A statement may carry attributes, as in [[fallthrough]];. */
		if (at_attribute_start(parser))
		{
			parse_attribute_specifiers(parser, NULL);
			offset = peek(parser)->offset;
			if (accept(parser, T_SEMI))
			{
				statement = new_node(parser, ND_BLOCK, offset);
				break;
			}
		}
		if (at(parser, T_KW_CASE))
		{
			label = new_node(parser, ND_CASE, offset);
			advance(parser);
			label->int_value = parse_const_expression(parser);
			label->case_end = label->int_value;
			if (accept(parser, T_ELLIPSIS)) label->case_end = parse_const_expression(parser);
			expect(parser, T_COLON);
		}
		else if (at(parser, T_KW_DEFAULT))
		{
			label = new_node(parser, ND_CASE, offset);
			advance(parser);
			expect(parser, T_COLON);
			label->is_default = 1;
		}
		else if (at(parser, T_IDENT) && peek_ahead(parser, 1)->kind == T_COLON)
		{
			label = new_node(parser, ND_LABEL, offset);
			label->label = advance(parser)->text;
			advance(parser);
		}
		else
		{
			statement = parse_unlabeled_statement(parser);
			break;
		}
		nest_enter(parser, offset);
		label_levels += 1;
		if (parser->stopped)
		{
			statement = new_node(parser, ND_BLOCK, offset);
			break;
		}
		label->label_id = parser->label_counter;
		parser->label_counter += 1;
		if (label->kind == ND_CASE) register_switch_label(parser, label);
		if (last == NULL)
		{
			first = label;
		}
		else
		{
			last->lhs = label;
		}
		last = label;
		/* C23 allows a label at the end of a compound statement and before a
		   declaration in one. It labels an empty statement there, and what
		   follows is the block's next item. */
		if (at(parser, T_RBRACE) || (in_block && (at(parser, T_KW_STATIC_ASSERT) || at_declaration(parser))))
		{
			statement = new_node(parser, ND_BLOCK, peek(parser)->offset);
			break;
		}
	}
	parser->nesting -= label_levels;
	if (last == NULL) return statement;
	last->lhs = statement;
	return first;
}

/* --------------------------------------------------------------- top level */

static void parse_function_definition(Parser* parser, Obj* function, Type* type)
{
	Param* param;

	parser->current_function = function;
	parser->current_return = type->base;
	parser->locals_head = NULL;
	parser->locals_tail = NULL;
	parser->local_count = 0;
	parser->label_counter = 0;
	parser->function_name = NULL;

	scope_enter(parser);
	for (param = type->params; param != NULL; param = param->next)
	{
		Obj* object;
		if (param->name == NULL)
		{
			object = new_local(parser, NULL, param->type, function->offset);
		}
		else
		{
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

/* Skips what is left of a file-scope declaration that has been reported: through
   its ';', or through a '}' that closes a brace opened in it (and a ';' straight
   after that); a stray '}' is skipped too. A line that starts with a type is a
   new declaration and ends the skip early. `must_advance` consumes at least one
   token. */
static void skip_rest_of_declaration(Parser* parser, int must_advance)
{
	int depth = 0;
	while (!at(parser, T_EOF))
	{
		Token* token = peek(parser);
		if (depth == 0 && !must_advance && token->at_line_start && is_typename(parser, 0)) return;
		must_advance = 0;
		if (token->kind == T_SEMI && depth == 0)
		{
			advance(parser);
			return;
		}
		if (token->kind == T_LBRACE)
		{
			depth += 1;
		}
		else if (token->kind == T_RBRACE && depth > 0)
		{
			depth -= 1;
			if (depth == 0)
			{
				advance(parser);
				accept(parser, T_SEMI);
				return;
			}
		}
		advance(parser);
	}
}

static void parse_top_level(Parser* parser)
{
	Storage storage;
	Type* base;
	int errors = parser->diagnostics->error_count;
	if (at(parser, T_KW_STATIC_ASSERT))
	{
		parse_static_assert(parser);
		return;
	}
	/* A token that cannot begin a declaration is left for the caller to
	   report once, rather than failing as a type, a name and a ';' in turn. */
	if (!at(parser, T_IDENT) && !is_typename(parser, 0)) return;
	memset(&storage, 0, sizeof(storage));
	base = parse_declspec(parser, &storage);

	if (accept_declaration_end(parser))
	{
		check_noreturn_declaration(parser, &storage, NULL, NULL);
		return;
	}

	for (;;)
	{
		const char* name = NULL;
		int name_offset = peek(parser)->offset;
		Storage declaration;
		Type* type;
		int declared_align;
		memcpy(&declaration, &storage, sizeof(declaration));
		type = parse_declarator(parser, base, &name, &name_offset, &declaration);
		declared_align = checked_alignment(parser, type, &storage, name_offset);
		check_noreturn_declaration(parser, &declaration, type, name);

		if (parse_constexpr_declaration(parser, &storage, type, name, name_offset))
		{
			if (!accept(parser, T_COMMA)) break;
			continue;
		}

		if (storage.is_typedef)
		{
			if (name != NULL) scope_declare(parser, name)->type_def = type;
			if (!accept(parser, T_COMMA)) break;
			continue;
		}
		if (name == NULL)
		{
			diag_error(parser->diagnostics, "ddc.parse.missing-declarator-name", name_offset,
			           "declaration without a name");
			break;
		}

		if (type->kind == TY_FUNC)
		{
			Obj* function = declare_function(parser, name, type, name_offset, &declaration);
			if (storage.is_inline) function->is_inline = 1;
			if (at(parser, T_LBRACE))
			{
				if (function->is_definition)
				{
					diag_error(parser->diagnostics, "ddc.sema.redefinition", name_offset, "redefinition of '%s'", name);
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
			VarScope* existing = scope_lookup_local(parser, name);
			Obj* object = NULL;
			if (existing != NULL && existing->var != NULL && existing->var->kind == OBJ_GLOBAL)
			{
				object = existing->var;
			}
			else if (existing == NULL && parser->extern_in_block)
			{
				object = find_global(parser, name);
				if (object != NULL) scope_declare(parser, name)->var = object;
			}
			if (object != NULL)
			{
				redeclare(parser, object, type, name_offset);
			}
			else
			{
				object = new_global(parser, name, type, name_offset);
			}
			/* A later declaration may complete the type, but it cannot weaken
			   an alignment an earlier one asked for, or its linkage. */
			if (declared_align > object->align) object->align = declared_align;
			if (storage.is_static) object->is_static = 1;

			if (accept(parser, T_ASSIGN))
			{
				InitElem* elements = NULL;
				InitElem* elements_tail = NULL;
				if (object->init_bytes != NULL)
				{
					diag_error(parser->diagnostics, "ddc.sema.redefinition", name_offset, "redefinition of '%s'", name);
				}
				/* The initialiser completes the type, which a typedef may share. */
				if (object->type->kind == TY_ARRAY && object->type->length < 0)
				{
					object->type = type_clone(parser->arena, object->type);
				}
				else
				{
					require_complete(parser, object->type, name_offset);
				}
				parse_initializer(parser, object->type, 0, &elements, &elements_tail);
				object->is_definition = 1;
				build_global_image(parser, object, elements);
			}
			else if (!storage.is_extern)
			{
				/* A tentative definition: it becomes one of zeroes at the end of
				   the unit, unless another declaration initialises the object. */
				object->is_definition = 1;
			}
			object->is_extern = !object->is_definition;
		}
		if (!accept(parser, T_COMMA)) break;
	}
	if (!accept(parser, T_SEMI))
	{
		/* After the declaration has gone wrong, a '{' is the body it was
		   meant to have rather than a missing ';'. Either way the rest of it
		   is skipped quietly, instead of each leftover token being reported
		   again as unexpected at file scope. */
		if (parser->diagnostics->error_count == errors || !at(parser, T_LBRACE))
		{
			expect_terminator(parser, errors);
		}
		skip_rest_of_declaration(parser, 0);
	}
}

/* Gives every object defined without an initialiser its zeroes (C 6.9.2p2). */
static void finish_tentative_definitions(Parser* parser)
{
	Obj* object;
	for (object = parser->globals_head; object != NULL; object = object->next)
	{
		if (object->kind != OBJ_GLOBAL || !object->is_definition || object->init_bytes != NULL) continue;
		if (object->type->kind == TY_ARRAY && object->type->length < 0)
		{
			object->type = type_array_of(parser->arena, object->type->base, 1);
		}
		require_complete(parser, object->type, object->offset);
		object->init_size = object->type->size > 0 ? object->type->size : 1;
		object->init_bytes = (char*)arena_alloc(parser->arena, (size_t)object->init_size);
	}
}

int parse_translation_unit(TokenStream* tokens, Diagnostics* diagnostics, Arena* arena, const LangOptions* options,
                           TranslationUnit* unit)
{
	Parser parser;
	memset(&parser, 0, sizeof(parser));
	parser.tokens = tokens;
	parser.diagnostics = diagnostics;
	parser.arena = arena;
	parser.options = *options;
	types_init(arena);
	scope_enter(&parser);
	if (target_kind() == TARGET_WIN64)
	{
		/* What the intrinsic headers define __m128i and the others as. */
		scope_declare(&parser, "__ddc_vector128")->type_def = type_vector(16);
		scope_declare(&parser, "__ddc_vector256")->type_def = type_vector(32);
		scope_declare(&parser, "__ddc_vector512")->type_def = type_vector(64);
	}

	while (!at(&parser, T_EOF))
	{
		int before = parser.pos;
		parse_top_level(&parser);
		if (parser.pos == before)
		{
			diag_error(diagnostics, "ddc.parse.unexpected-top-level-token", peek(&parser)->offset,
			           "unexpected token at top level");
			skip_rest_of_declaration(&parser, 1);
		}
		if (diagnostics->error_count > diagnostics->max_errors) break;
	}

	finish_tentative_definitions(&parser);
	scope_leave(&parser);
	unit->globals = parser.globals_head;
	unit->arena = arena;
	unit->libraries = tokens->libraries;
	return diagnostics->error_count == 0;
}

const char* node_kind_name(NodeKind kind)
{
	static const char* names[ND_KIND_COUNT];
	static int ready = 0;
	if (!ready)
	{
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
		names[ND_ARGS_ADDR] = "args";
		ready = 1;
	}
	if (kind < 0 || kind >= ND_KIND_COUNT) return "?";
	return names[kind];
}
