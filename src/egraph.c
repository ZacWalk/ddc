#include "egraph.h"

#include "constant.h"

#include <stdlib.h>
#include <string.h>

void egraph_init(EGraph* graph, int node_limit)
{
	memset(graph, 0, sizeof(*graph));
	graph->node_limit = node_limit > 0 ? node_limit : 200000;
	graph->table_size = 1024;
	graph->table = (ETableEntry*)xcalloc((size_t)graph->table_size, sizeof(ETableEntry));
}

void egraph_free(EGraph* graph)
{
	int index;
	for (index = 0; index < graph->class_count; index += 1) intvec_free(&graph->classes[index].nodes);
	xfree(graph->classes);
	xfree(graph->nodes);
	xfree(graph->node_op);
	xfree(graph->node_class);
	xfree(graph->node_canonical);
	xfree(graph->parent);
	xfree(graph->table);
	memset(graph, 0, sizeof(*graph));
}

int egraph_find(EGraph* graph, int class_id)
{
	int root = class_id;
	if (class_id < 0) return class_id;
	while (graph->parent[root] != root) root = graph->parent[root];
	while (graph->parent[class_id] != root)
	{
		int next = graph->parent[class_id];
		graph->parent[class_id] = root;
		class_id = next;
	}
	return root;
}

int egraph_node_count(const EGraph* graph)
{
	return graph->node_count;
}

int egraph_class_count(EGraph* graph)
{
	int index;
	int count = 0;
	for (index = 0; index < graph->class_count; index += 1)
	{
		if (egraph_find(graph, index) == index) count += 1;
	}
	return count;
}

static unsigned int hash_mix(unsigned int accumulator, unsigned int value)
{
	return accumulator ^ (value + 0x9e3779b9u + (accumulator << 6) + (accumulator >> 2));
}

static unsigned int node_hash(const ENode* node)
{
	unsigned int hash = hash_mix(2166136261u, node->op);
	int index;
	hash = hash_mix(hash, node->type);
	hash = hash_mix(hash, (unsigned int)node->child_count);
	for (index = 0; index < node->child_count; index += 1)
	{
		hash = hash_mix(hash, (unsigned int)node->children[index]);
	}
	hash = hash_mix(hash, (unsigned int)(node->imm & 0xffffffffu));
	hash = hash_mix(hash, (unsigned int)((unsigned long long)node->imm >> 32));
	if (node->symbol != NULL) hash = hash_bytes(node->symbol, strlen(node->symbol), hash);
	return hash;
}

static int node_equal(const ENode* left, const ENode* right)
{
	int index;
	if (left->op != right->op || left->type != right->type) return 0;
	if (left->child_count != right->child_count) return 0;
	if (left->imm != right->imm) return 0;
	for (index = 0; index < left->child_count; index += 1)
	{
		if (left->children[index] != right->children[index]) return 0;
	}
	if (left->symbol == right->symbol) return 1;
	if (left->symbol == NULL || right->symbol == NULL) return 0;
	return strcmp(left->symbol, right->symbol) == 0;
}

static void table_grow(EGraph* graph);

/* Inserts a node id, whose node hashes to `hash`, into the hash table.
   Returns the id of an existing identical node, or the inserted id. */
static int table_insert(EGraph* graph, int node_id, unsigned int hash)
{
	unsigned int mask;
	unsigned int slot;
	if ((graph->node_count + 1) * 2 >= graph->table_size) table_grow(graph);
	mask = (unsigned int)graph->table_size - 1;
	slot = hash & mask;
	for (;;)
	{
		ETableEntry* entry = &graph->table[slot];
		if (entry->node == 0)
		{
			entry->hash = hash;
			entry->node = node_id + 1;
			return node_id;
		}
		if (entry->hash == hash && node_equal(&graph->nodes[entry->node - 1], &graph->nodes[node_id]))
			return entry->node - 1;
		slot = (slot + 1) & mask;
	}
}

static void table_grow(EGraph* graph)
{
	ETableEntry* old = graph->table;
	int old_size = graph->table_size;
	unsigned int mask;
	int index;
	graph->table_size = old_size * 2;
	graph->table = (ETableEntry*)xcalloc((size_t)graph->table_size, sizeof(ETableEntry));
	mask = (unsigned int)graph->table_size - 1;
	for (index = 0; index < old_size; index += 1)
	{
		unsigned int slot;
		if (old[index].node == 0) continue;
		slot = old[index].hash & mask;
		while (graph->table[slot].node != 0) slot = (slot + 1) & mask;
		graph->table[slot] = old[index];
	}
	xfree(old);
}

static int table_lookup(EGraph* graph, const ENode* node, unsigned int hash)
{
	unsigned int mask = (unsigned int)graph->table_size - 1;
	unsigned int slot = hash & mask;
	for (;;)
	{
		const ETableEntry* entry = &graph->table[slot];
		if (entry->node == 0) return -1;
		if (entry->hash == hash && node_equal(&graph->nodes[entry->node - 1], node)) return entry->node - 1;
		slot = (slot + 1) & mask;
	}
}

static int new_class(EGraph* graph, IrType type)
{
	EClass* klass;
	if (graph->class_count + 1 > graph->class_capacity)
	{
		graph->class_capacity = graph->class_capacity != 0 ? graph->class_capacity * 2 : 64;
		graph->classes = (EClass*)xrealloc(graph->classes, (size_t)graph->class_capacity * sizeof(EClass));
		graph->parent = (int*)xrealloc(graph->parent, (size_t)graph->class_capacity * sizeof(int));
	}
	klass = &graph->classes[graph->class_count];
	memset(klass, 0, sizeof(EClass));
	intvec_init(&klass->nodes);
	klass->type = (unsigned char)type;
	klass->is_alive = 1;
	graph->parent[graph->class_count] = graph->class_count;
	graph->class_count += 1;
	return graph->class_count - 1;
}

/* Evaluates a node when all of its children are known constants. */
static int fold_node(EGraph* graph, const ENode* node, long long* out)
{
	long long a = 0;
	long long b = 0;
	int size = ir_type_size((IrType)node->type);
	int bits = size > 0 ? size * 8 : 64;
	unsigned long long mask = bits >= 64 ? ~0ull : ((1ull << bits) - 1ull);

	if (node->op == IR_CONST)
	{
		*out = node->imm;
		return 1;
	}
	if (node->child_count >= 1 && !egraph_class_is_constant(graph, node->children[0], &a)) return 0;
	if (node->child_count >= 2 && !egraph_class_is_constant(graph, node->children[1], &b)) return 0;
	if (node->child_count >= 3) return 0;
	if (ir_type_is_float((IrType)node->type) || ir_type_is_vector((IrType)node->type)) return 0;

	switch (node->op)
	{
	case IR_ADD: *out = (long long)((unsigned long long)a + (unsigned long long)b); break;
	case IR_SUB: *out = (long long)((unsigned long long)a - (unsigned long long)b); break;
	case IR_MUL: *out = (long long)((unsigned long long)a * (unsigned long long)b); break;
	case IR_SDIV:
	case IR_UDIV:
	case IR_SREM:
	case IR_UREM:
	{
		/* A division that faults is left to the processor, which traps, rather
		   than being folded to a value: the same at every optimisation level. */
		long long quotient = 0;
		ConstFault fault = const_divide(a, b, bits, node->op == IR_UDIV || node->op == IR_UREM,
		                                node->op == IR_SREM || node->op == IR_UREM, &quotient);
		if (fault != CONST_OK) return 0;
		*out = quotient;
		break;
	}
	case IR_AND: *out = a & b; break;
	case IR_OR: *out = a | b; break;
	case IR_XOR: *out = a ^ b; break;
	case IR_SHL:
	case IR_SHR:
	case IR_SAR:
	{
		long long shifted = 0;
		/* A count outside the width is left to the processor, which masks it. */
		ConstFault fault = const_shift(a, b, bits, node->op == IR_SHR, node->op == IR_SHL, &shifted);
		if (fault == CONST_SHIFT_WIDTH) return 0;
		*out = shifted;
		break;
	}
	case IR_NEG: *out = (long long)(0ull - (unsigned long long)a); break;
	case IR_NOT: *out = ~a; break;
	case IR_EQ: *out = a == b; break;
	case IR_NE: *out = a != b; break;
	case IR_SLT: *out = a < b; break;
	case IR_SLE: *out = a <= b; break;
	case IR_ULT:
	case IR_ULE:
	{
		/* The operands' width decides the unsigned order, not the result's:
		   a comparison of longs can produce a narrower int. */
		int operand_class = egraph_find(graph, node->children[0]);
		int operand_bits = ir_type_size((IrType)graph->classes[operand_class].type) * 8;
		unsigned long long operand_mask = operand_bits >= 64 || operand_bits <= 0 ? ~0ull
		                                                                          : ((1ull << operand_bits) - 1ull);
		unsigned long long left = (unsigned long long)a & operand_mask;
		unsigned long long right = (unsigned long long)b & operand_mask;
		*out = node->op == IR_ULT ? left < right : left <= right;
		break;
	}
	case IR_ZEXT:
	{
		int source_class = egraph_find(graph, node->children[0]);
		int source_bits = ir_type_size((IrType)graph->classes[source_class].type) * 8;
		unsigned long long source_mask = source_bits >= 64 || source_bits <= 0 ? ~0ull : ((1ull << source_bits) - 1ull);
		*out = (long long)((unsigned long long)a & source_mask);
		break;
	}
	case IR_SEXT:
	case IR_TRUNC:
		/* Constants are held sign extended from their own width, so widening is
		   the identity and narrowing falls out of the masking below. */
		*out = a;
		break;
	default: return 0;
	}

	/* Constants are canonically sign extended from the operator's own width. */
	if (bits < 64)
	{
		unsigned long long truncated = (unsigned long long)*out & mask;
		if ((truncated & (1ull << (bits - 1))) != 0) truncated |= ~mask;
		*out = (long long)truncated;
	}
	return 1;
}

int egraph_class_is_constant(EGraph* graph, int class_id, long long* value)
{
	int root = egraph_find(graph, class_id);
	if (root < 0) return 0;
	if (!graph->classes[root].has_const) return 0;
	if (value != NULL) *value = graph->classes[root].const_value;
	return 1;
}

int egraph_find_node(EGraph* graph, int class_id, unsigned short op)
{
	int root = egraph_find(graph, class_id);
	int index;
	if (root < 0) return -1;
	for (index = 0; index < graph->classes[root].nodes.count; index += 1)
	{
		int node_id = graph->classes[root].nodes.data[index];
		if (graph->node_op[node_id] == op) return node_id;
	}
	return -1;
}

int egraph_add(EGraph* graph, unsigned short op, IrType type, const int* children, int child_count, long long imm,
               const char* symbol)
{
	ENode node;
	unsigned int hash;
	int existing;
	int node_id;
	int class_id;
	int index;
	long long folded;

	memset(&node, 0, sizeof(node));
	node.op = op;
	node.type = (unsigned char)type;
	node.child_count = (unsigned char)child_count;
	node.imm = imm;
	node.symbol = symbol;
	if (op == IR_CONST)
	{
		/* Canonical constants are sign extended from their own width so that
		   the same bit pattern always lands in the same class. */
		int bits = ir_type_size(type) * 8;
		if (bits > 0 && bits < 64)
		{
			unsigned long long mask = (1ull << bits) - 1ull;
			unsigned long long value = (unsigned long long)imm & mask;
			if ((value & (1ull << (bits - 1))) != 0) value |= ~mask;
			node.imm = (long long)value;
		}
	}
	for (index = 0; index < child_count; index += 1)
	{
		node.children[index] = egraph_find(graph, children[index]);
		if (node.children[index] < 0) return EG_NO_CLASS;
	}

	hash = node_hash(&node);
	existing = table_lookup(graph, &node, hash);
	if (existing >= 0) return egraph_find(graph, graph->node_class[existing]);
	if (graph->node_count >= graph->node_limit)
	{
		return EG_NO_CLASS;
	}

	if (graph->node_count + 1 > graph->node_capacity)
	{
		graph->node_capacity = graph->node_capacity != 0 ? graph->node_capacity * 2 : 256;
		graph->nodes = (ENode*)xrealloc(graph->nodes, (size_t)graph->node_capacity * sizeof(ENode));
		graph->node_op = (unsigned short*)xrealloc(graph->node_op,
		                                           (size_t)graph->node_capacity * sizeof(unsigned short));
		graph->node_class = (int*)xrealloc(graph->node_class, (size_t)graph->node_capacity * sizeof(int));
		graph->node_canonical = (unsigned char*)xrealloc(graph->node_canonical, (size_t)graph->node_capacity);
	}
	node_id = graph->node_count;
	graph->nodes[node_id] = node;
	graph->node_op[node_id] = op;
	graph->node_canonical[node_id] = 1;
	graph->node_count += 1;

	class_id = new_class(graph, type);
	graph->node_class[node_id] = class_id;
	intvec_push(&graph->classes[class_id].nodes, node_id);
	table_insert(graph, node_id, hash);

	if (fold_node(graph, &node, &folded))
	{
		graph->classes[class_id].has_const = 1;
		graph->classes[class_id].const_value = folded;
	}
	return class_id;
}

int egraph_add_constant(EGraph* graph, IrType type, long long value)
{
	return egraph_add(graph, IR_CONST, type, NULL, 0, value, NULL);
}

int egraph_union(EGraph* graph, int left, int right)
{
	int a = egraph_find(graph, left);
	int b = egraph_find(graph, right);
	int index;
	if (a == b || a < 0 || b < 0) return 0;
	/* Keep the lower numbered class so extraction order stays deterministic. */
	if (b < a)
	{
		int swap = a;
		a = b;
		b = swap;
	}
	graph->parent[b] = a;
	for (index = 0; index < graph->classes[b].nodes.count; index += 1)
	{
		intvec_push(&graph->classes[a].nodes, graph->classes[b].nodes.data[index]);
	}
	intvec_clear(&graph->classes[b].nodes);
	graph->classes[b].is_alive = 0;
	if (graph->classes[b].has_const && !graph->classes[a].has_const)
	{
		graph->classes[a].has_const = 1;
		graph->classes[a].const_value = graph->classes[b].const_value;
	}
	graph->merges += 1;
	return 1;
}

/* Restores congruence: identical nodes after canonicalisation must share a
   class. Rebuilding the hash table from scratch each round keeps the invariant
   obvious at the cost of a few linear passes. */
void egraph_rebuild(EGraph* graph)
{
	int changed = 1;
	int rounds = 0;
	while (changed && rounds < 32)
	{
		int index;
		changed = 0;
		rounds += 1;

		/* Strictly larger than (node_count + 1) * 2 so table_insert never
		   triggers table_grow while nodes are half-canonicalised. */
		while (graph->table_size <= (graph->node_count + 1) * 2)
		{
			graph->table_size *= 2;
		}
		xfree(graph->table);
		graph->table = (ETableEntry*)xcalloc((size_t)graph->table_size, sizeof(ETableEntry));

		for (index = 0; index < graph->node_count; index += 1)
		{
			ENode* node = &graph->nodes[index];
			int child;
			int duplicate;
			for (child = 0; child < node->child_count; child += 1)
			{
				node->children[child] = egraph_find(graph, node->children[child]);
			}
			graph->node_class[index] = egraph_find(graph, graph->node_class[index]);
			duplicate = table_insert(graph, index, node_hash(node));
			graph->node_canonical[index] = (unsigned char)(duplicate == index);
			if (duplicate != index)
			{
				if (egraph_union(graph, graph->node_class[index], graph->node_class[duplicate]))
				{
					changed = 1;
				}
			}
		}
	}

	/* Rebuild the per-class node lists with only canonical (deduplicated) nodes. */
	{
		int index;
		for (index = 0; index < graph->class_count; index += 1) intvec_clear(&graph->classes[index].nodes);
		for (index = 0; index < graph->node_count; index += 1)
		{
			int owner = egraph_find(graph, graph->node_class[index]);
			graph->node_class[index] = owner;
			if (graph->node_canonical[index]) intvec_push(&graph->classes[owner].nodes, index);
		}
	}

	/* Constant analysis to a fixed point, then materialise the constants. */
	{
		int progressed = 1;
		int rounds2 = 0;
		while (progressed && rounds2 < 16)
		{
			int index;
			progressed = 0;
			rounds2 += 1;
			for (index = 0; index < graph->node_count; index += 1)
			{
				int owner = egraph_find(graph, graph->node_class[index]);
				long long value;
				if (graph->classes[owner].has_const) continue;
				if (!fold_node(graph, &graph->nodes[index], &value)) continue;
				graph->classes[owner].has_const = 1;
				graph->classes[owner].const_value = value;
				progressed = 1;
			}
		}
	}
}
