/* E-graph with equality saturation.

   A conventional optimiser rewrites the IR destructively, so the order of the
   passes decides which opportunities survive. An e-graph instead stores every
   discovered equivalent form of an expression at once: rewriting only ever adds
   nodes and merges equivalence classes, so no form is ever lost. Once the graph
   has saturated (or hit its budget) a single extraction pass picks the globally
   cheapest representation using the target cost model.

   Nodes are (operator, type, up to three child classes, immediate, symbol).
   Only pure operations enter the graph; loads, stores, calls, phis and
   terminators appear as opaque leaves keyed by their IR instruction id. */
#ifndef DDC_EGRAPH_H
#define DDC_EGRAPH_H

#include "ir.h"
#include "util.h"

/* Pseudo operator for values the optimiser must treat as given. */
#define EOP_OPAQUE (IR_OP_COUNT)
#define EOP_COUNT (IR_OP_COUNT + 1)

#define EG_NO_CLASS (-1)

typedef struct
{
	unsigned short op;
	unsigned char type;
	unsigned char child_count;
	int children[3];
	long long imm;
	const char* symbol;
} ENode;

typedef struct
{
	IntVec nodes;
	unsigned char type;
	unsigned char has_const;
	unsigned char is_alive;
	long long const_value;
} EClass;

/* An entry of the hash table. Holding the hash here settles most lookups
   without reading the node. */
typedef struct
{
	unsigned int hash;
	int node; /* e-node id plus one, or 0 when the slot is free */
} ETableEntry;

typedef struct
{
	ENode* nodes;
	int node_count;
	int node_capacity;
	unsigned short* node_op;       /* e-node id -> its operator, packed for scans of a class */
	int* node_class;               /* e-node id -> owning class id, canonicalised on rebuild */
	unsigned char* node_canonical; /* 1 when the node is the unique canonical entry for its tuple */

	EClass* classes;
	int class_count;
	int class_capacity;
	int* parent; /* union-find */

	ETableEntry* table;
	int table_size;

	int node_limit;
	int merges;
} EGraph;

void egraph_init(EGraph* graph, int node_limit);
void egraph_free(EGraph* graph);

int egraph_find(EGraph* graph, int class_id);
/* Adds a node, returning its class, or EG_NO_CLASS if the budget is full or a
   child is missing. Identical nodes share one class even at the budget. */
int egraph_add(EGraph* graph, unsigned short op, IrType type, const int* children, int child_count, long long imm,
               const char* symbol);
int egraph_add_constant(EGraph* graph, IrType type, long long value);
/* Merges two classes. Returns 1 when they were distinct. */
int egraph_union(EGraph* graph, int left, int right);
/* Restores congruence and recomputes the constant analysis. */
void egraph_rebuild(EGraph* graph);

int egraph_class_is_constant(EGraph* graph, int class_id, long long* value);
/* Finds a node with the given operator inside a class, or -1. */
int egraph_find_node(EGraph* graph, int class_id, unsigned short op);
int egraph_node_count(const EGraph* graph);
int egraph_class_count(EGraph* graph);

#endif
