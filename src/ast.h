/* Abstract syntax tree produced by the parser. Every expression node carries a
   fully resolved type; implicit conversions are materialised as ND_CAST nodes so
   later stages never need to re-run the C conversion rules. */
#ifndef DDC_AST_H
#define DDC_AST_H

#include "lex.h"
#include "type.h"
#include "util.h"

typedef struct Node Node;
typedef struct Obj Obj;
typedef struct InitElem InitElem;
typedef struct Relocation Relocation;

typedef enum
{
	ND_NULL = 0,

	ND_NUM,       /* integer constant */
	ND_FNUM,      /* floating constant */
	ND_VAR,       /* reference to an Obj */
	ND_MEMBER,    /* lhs.member (lhs is an lvalue of record type) */
	ND_CALL,      /* func(args...) */
	ND_CAST,      /* (type)lhs, also every implicit conversion */
	ND_ADDR,      /* &lhs */
	ND_DEREF,     /* *lhs */
	ND_ASSIGN,    /* lhs = rhs */
	ND_OP_ASSIGN, /* lhs op= rhs, with `op` naming the arithmetic node kind */
	ND_COND,      /* cond ? then_arm : else_arm */
	ND_COMMA,     /* lhs, rhs */
	ND_NOT,       /* !lhs */
	ND_BITNOT,    /* ~lhs */
	ND_NEG,       /* -lhs */
	ND_LOGAND,    /* lhs && rhs */
	ND_LOGOR,     /* lhs || rhs */
	ND_ADD,
	ND_SUB,
	ND_MUL,
	ND_DIV,
	ND_MOD,
	ND_BITAND,
	ND_BITOR,
	ND_BITXOR,
	ND_SHL,
	ND_SHR,
	ND_EQ,
	ND_NE,
	ND_LT, /* '>' is parsed by swapping operands */
	ND_LE,
	ND_POSTINC,
	ND_POSTDEC,
	ND_STMT_EXPR, /* ({ ... }) GNU statement expression */

	ND_EXPR_STMT,
	ND_BLOCK,
	ND_IF,
	ND_WHILE,
	ND_DO,
	ND_FOR,
	ND_SWITCH,
	ND_CASE,
	ND_LABEL,
	ND_GOTO,
	ND_RETURN,
	ND_BREAK,
	ND_CONTINUE,
	ND_VAR_DECL,         /* local declaration with optional initialiser list */
	ND_DEFER,            /* defer statement (N3199); body runs on scope exit */
	ND_COMPOUND_LITERAL, /* (type){...}; var is the unnamed object */
	ND_UNREACHABLE,      /* C23 unreachable(); control must not arrive here */
	ND_ARGS_ADDR,        /* __args(var): the address just past parameter `var` on the stack */

	ND_KIND_COUNT
} NodeKind;

/* One flattened initialiser store: either an expression at a byte offset, or a
   raw byte run coming from a string literal. */
struct InitElem
{
	InitElem* next;
	int offset;
	Type* type;
	Node* expr;
	const char* raw;
	int raw_length;
	int reach; /* on the first element of a list: how far the list's elements extend */
};

struct Relocation
{
	Relocation* next;
	int offset;
	int size; /* bytes the address occupies: the size of the initialised element */
	const char* symbol;
	long long addend;
};

struct Node
{
	NodeKind kind;
	NodeKind op; /* ND_OP_ASSIGN: the arithmetic operation to apply */
	int offset;  /* source location */
	Type* type;
	Type* arith_type; /* type the operation is evaluated in, before converting back */

	Node* lhs;
	Node* rhs;
	Node* cond;
	Node* then_arm;
	Node* else_arm;
	Node* init;
	Node* step;
	Node* body;
	Node* next; /* sibling in a statement or argument list */

	Obj* var;       /* ND_VAR, ND_VAR_DECL */
	Member* member; /* ND_MEMBER */

	Node* args; /* ND_CALL argument list, linked by next */
	int arg_count;

	long long int_value; /* ND_NUM, ND_CASE lower bound */
	double float_value;  /* ND_FNUM */

	const char* label;            /* ND_LABEL, ND_GOTO */
	struct FlowPoint* flow_point; /* where the last parse_control_flow found it */
	Node* case_next;              /* ND_SWITCH: chain of ND_CASE nodes */
	Node* default_case;
	long long case_end; /* ND_CASE upper bound for GNU ranges */
	unsigned char is_default;
	unsigned char has_initializer; /* ND_VAR_DECL had '=', even if `= {}` */
	/* Stands in for an expression already reported as an error, so checks that
	   would only restate that failure stay silent. */
	unsigned char is_error;
	int label_id;         /* unique id for ND_CASE and ND_LABEL within a function */
	int expression_depth; /* longest path to an expression operand, in edges */

	InitElem* init_list; /* ND_VAR_DECL */
};

typedef enum
{
	OBJ_LOCAL = 0,
	OBJ_GLOBAL,
	OBJ_FUNCTION,
	OBJ_ENUM_CONST
} ObjKind;

struct Obj
{
	Obj* next;
	ObjKind kind;
	const char* name;
	Type* type;
	int offset; /* source location of the declaration */

	unsigned char is_static;
	unsigned char is_extern;
	unsigned char is_definition;
	unsigned char is_referenced;
	unsigned char is_parameter;
	unsigned char is_maybe_unused; /* [[maybe_unused]]: silence the unused groups */
	int align;                     /* alignas on the declaration, or 0 for the type's own alignment */
	unsigned char is_string_literal;
	unsigned char is_compound_literal;
	unsigned char is_constexpr;

	long long enum_value; /* OBJ_ENUM_CONST */

	/* Locals: dense index assigned by the parser, used as the SSA variable slot. */
	int slot;
	int stack_offset;

	/* Globals: initialised image plus symbol relocations. */
	char* init_bytes;
	int init_size;
	Relocation* relocations;
	Relocation* last_relocation;
	unsigned char relocations_unordered; /* one was stored below another */

	/* Functions. */
	Obj* params;
	Obj* locals;
	int local_count;
	Node* body;
	unsigned char is_variadic;
	unsigned char is_inline;
	unsigned char is_noreturn; /* function entity property, not part of its type */
};

typedef struct
{
	Obj* globals; /* linked list in declaration order */
	Arena* arena;
	LinkLibrary* libraries; /* the object asks the linker for these */
} TranslationUnit;

const char* node_kind_name(NodeKind kind);

#endif
