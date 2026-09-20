#ifndef DDC_PARSE_H
#define DDC_PARSE_H

#include "ast.h"
#include "diag.h"
#include "lex.h"

/* Parses a whole translation unit into typed AST. Returns 1 on success. */
int parse_translation_unit(TokenStream* tokens, Diagnostics* diagnostics, Arena* arena, const LangOptions* options,
                           TranslationUnit* unit);

/* For the code generator's checks: whether an expression is an integer constant
   and, if so, its value; or a truth value, which may be floating. *faulted is set
   when the expression holds an operation C leaves undefined. Nothing is reported
   by these functions. */
int parse_constant_integer(Node* node, long long* value, int* faulted);
int parse_constant_truth(Node* node, int* truth, int* faulted);

typedef struct FlowScope FlowScope;
typedef struct FlowPoint FlowPoint;
typedef struct FlowDefer FlowDefer;

struct FlowDefer
{
	FlowDefer* next;
	Node* node;
	int order;
	int index;
};

struct FlowScope
{
	FlowScope* parent;
	Node* node;
	FlowDefer* defers;
};

struct FlowPoint
{
	FlowPoint* next;
	Node* node;
	FlowScope* scope;
	Node* deferred;
	Node* jump_target;
	int order;
};

typedef struct
{
	FlowPoint* points;
	int point_count;
	int defer_count;
} ControlFlow;

/* Shared lexical control-flow metadata; deferred bodies retain function-scope
   labels, while each lowering replay supplies a separate block namespace. */
void parse_control_flow(Node* body, Arena* arena, ControlFlow* flow);
FlowPoint* parse_flow_point(ControlFlow* flow, Node* node);
FlowPoint* parse_flow_label(ControlFlow* flow, const char* name);

#endif
