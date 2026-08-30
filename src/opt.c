/* Equality saturation driven optimiser.

   The pass runs in four stages per function:

     1. Every pure instruction is hash-consed into an e-graph. Impure values
        (loads, stores, calls, phis, parameters) enter as opaque leaves.
     2. Rewrite rules run to a fixed point. Rules only ever add nodes and merge
        classes, so a rewrite can never destroy a form another rewrite needed.
        Both `x*2` and `x<<1` coexist, and the extractor decides which to keep.
     3. Extraction picks the cheapest node in every class using a Zen 3 flavoured
        cost model, iterated to a fixed point.
     4. The chosen expressions are rebuilt into the IR and placed by global code
        motion: each value sinks to the dominator-tree meet of its uses and is
        then hoisted to the shallowest loop depth that still dominates them,
        which subsumes loop invariant code motion and partial redundancy.

   For the Windows target, calls to small functions are inlined before any
   function is optimised, and before stage 1 addresses in counted loops are
   strength-reduced and short loops with constant trip counts unrolled
   (docs/design.md#inlining-strength-reduction-and-unrolling). */
#include "opt.h"

#include "egraph.h"
#include "target.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void opt_defaults(OptOptions* options, int level)
{
	memset(options, 0, sizeof(*options));
	options->level = level;
	options->max_nodes = level >= 3 ? 400000 : 120000;
	options->node_growth = level >= 3 ? 128 : 32;
	options->max_iterations = level >= 3 ? 30 : 12;
	/* Inlining trades size for speed. A DOS .COM keeps its calls: its code and
	   data share 64 KB. */
	options->inline_limit = level >= 1 && target_kind() == TARGET_WIN64 ? 48 : 0;
	/* Strength reduction widens 32-bit indices into 64-bit addresses, which
	   only a 64-bit target computes. */
	options->reduce_strength = level >= 1 && target_kind() == TARGET_WIN64;
	/* So does division by a constant, through a 64-bit product. */
	options->divide_by_multiplying = level >= 1 && target_kind() == TARGET_WIN64;
	/* Unrolling, like inlining, trades size for speed. */
	options->unroll_limit = level >= 1 && target_kind() == TARGET_WIN64 ? 32 : 0;
}

/* ------------------------------------------------------------- cost  model */

/* Latencies and issue costs approximate AMD Zen 3. The absolute numbers matter
   less than their ratios, which is what extraction compares. */
int opt_op_cost(IrOp op, IrType type)
{
	int wide = ir_type_size(type) > 4;
	switch (op)
	{
	case IR_CONST:
	case IR_FCONST: return 1;
	case IR_ARG:
	case IR_PHI: return 0;
	case IR_GLOBAL_ADDR:
	case IR_FRAME_ADDR: return 1;

	case IR_ADD:
	case IR_SUB:
	case IR_AND:
	case IR_OR:
	case IR_XOR:
	case IR_NEG:
	case IR_NOT: return 1;
	case IR_SHL:
	case IR_SHR:
	case IR_SAR: return 1;
	case IR_MUL: return wide ? 3 : 3;
	case IR_SDIV:
	case IR_UDIV: return wide ? 30 : 16;
	case IR_SREM:
	case IR_UREM: return wide ? 32 : 18;

	case IR_EQ:
	case IR_NE:
	case IR_SLT:
	case IR_SLE:
	case IR_ULT:
	case IR_ULE: return 2;

	case IR_SEXT:
	case IR_ZEXT:
	case IR_TRUNC:
	case IR_BITCAST: return 1;

	case IR_FADD:
	case IR_FSUB: return 3;
	case IR_FMUL: return 4;
	case IR_FDIV: return wide ? 14 : 11;
	case IR_FNEG: return 1;
	case IR_FEQ:
	case IR_FNE:
	case IR_FLT:
	case IR_FLE: return 3;
	case IR_FPEXT:
	case IR_FPTRUNC:
	case IR_FPTOSI:
	case IR_FPTOUI:
	case IR_SITOFP:
	case IR_UITOFP: return 4;

	case IR_SELECT: return 2;
	case IR_LOAD: return 5;
	case IR_STORE: return 2;
	case IR_CALL: return 20;
	case IR_MEMCPY:
	case IR_MEMSET: return 20;
	default: return 1;
	}
}

long long opt_function_cost(IrFunc* function)
{
	long long total = 0;
	int index;
	for (index = 0; index < function->rpo.count; index += 1)
	{
		int block = function->rpo.data[index];
		int depth = function->blocks[block].loop_depth;
		long long weight = 1;
		int cursor;
		int step;
		for (step = 0; step < depth && step < 6; step += 1) weight *= 8;
		for (cursor = 0; cursor < function->blocks[block].instructions.count; cursor += 1)
		{
			int id = function->blocks[block].instructions.data[cursor];
			IrInst* inst = &function->insts[id];
			total += weight * opt_op_cost((IrOp)inst->op, (IrType)inst->type);
		}
	}
	return total;
}

/* ------------------------------------------------------------------- rules */

typedef struct
{
	EGraph graph;
	IrFunc* func;
	int* class_of_value; /* IR instruction id -> e-class, or EG_NO_CLASS */
	int* value_of_node;  /* opaque e-node -> IR instruction id */
	const OptOptions* options;
} Optimiser;

static int class_type(Optimiser* opt, int class_id)
{
	return opt->graph.classes[egraph_find(&opt->graph, class_id)].type;
}

static int add_node(Optimiser* opt, IrOp op, IrType type, int a, int b)
{
	int children[2];
	children[0] = a;
	children[1] = b;
	return egraph_add(&opt->graph, (unsigned short)op, type, children, b >= 0 ? 2 : 1, 0, NULL);
}

static int add_constant(Optimiser* opt, IrType type, long long value)
{
	return egraph_add_constant(&opt->graph, type, value);
}

static int is_constant(Optimiser* opt, int class_id, long long* value)
{
	return egraph_class_is_constant(&opt->graph, class_id, value);
}

static int power_of_two_log(unsigned long long value)
{
	int shift = 0;
	if (value == 0 || (value & (value - 1)) != 0) return -1;
	while ((value >> shift) != 1) shift += 1;
	return shift;
}

/* The quotient of a 32-bit `dividend` by a constant 2 <= divisor < 2^31 that is
   not a power of two, as a multiplication in 64 bits (Granlund and
   Montgomery). M = ceil(2^p / d), for the least p >= 32 whose error
   e = M d - 2^p is at most 2^(p - n), where |x| <= 2^n, makes floor(x M / 2^p)
   equal floor(x / d) for every x >= 0, and one more than it for every x < 0,
   which is the quotient truncated toward zero. Returns the quotient's class,
   or EG_NO_CLASS. */
static int divide_by_multiplying(Optimiser* opt, int dividend, unsigned long long divisor, int is_signed)
{
	int bits = is_signed ? 31 : 32;
	int shift;
	unsigned long long magic = 0;
	int wide;
	int quotient;
	for (shift = 32; shift < 64 && magic == 0; shift += 1)
	{
		unsigned long long power = 1ull << shift;
		unsigned long long candidate = (power + divisor - 1ull) / divisor;
		if (candidate * divisor - power <= 1ull << (shift - bits)) magic = candidate;
	}
	shift -= 1;
	if (magic == 0 || (is_signed && magic >= 1ull << 32)) return EG_NO_CLASS;
	if (is_signed)
	{
		/* Arithmetic shifts floor; subtracting x >> 63 adds one when x < 0. */
		int extended = add_node(opt, IR_SEXT, IRT_I64, dividend, EG_NO_CLASS);
		int product = add_node(opt, IR_MUL, IRT_I64, extended, add_constant(opt, IRT_I64, (long long)magic));
		int floored = add_node(opt, IR_SAR, IRT_I64, product, add_constant(opt, IRT_I64, shift));
		wide = add_node(opt, IR_SUB, IRT_I64, floored,
		                add_node(opt, IR_SAR, IRT_I64, extended, add_constant(opt, IRT_I64, 63)));
	}
	else
	{
		int extended = add_node(opt, IR_ZEXT, IRT_I64, dividend, EG_NO_CLASS);
		if (magic < 1ull << 32)
		{
			int product = add_node(opt, IR_MUL, IRT_I64, extended, add_constant(opt, IRT_I64, (long long)magic));
			wide = add_node(opt, IR_SHR, IRT_I64, product, add_constant(opt, IRT_I64, shift));
		}
		else
		{
			/* A 33-bit magic: x M = x 2^32 + x (M - 2^32), so the quotient is
			   (x + (x (M - 2^32) >> 32)) >> (p - 32), whose sums fit in 64 bits. */
			int product = add_node(opt, IR_MUL, IRT_I64, extended,
			                       add_constant(opt, IRT_I64, (long long)(magic - (1ull << 32))));
			int high = add_node(opt, IR_SHR, IRT_I64, product, add_constant(opt, IRT_I64, 32));
			wide = add_node(opt, IR_SHR, IRT_I64, add_node(opt, IR_ADD, IRT_I64, high, extended),
			                add_constant(opt, IRT_I64, shift - 32));
		}
	}
	quotient = add_node(opt, IR_TRUNC, IRT_I32, wide, EG_NO_CLASS);
	return quotient;
}

/* Signed division by 2^k, k in 1..30, rounding toward zero: negative x is
   biased by 2^k - 1 before the arithmetic shift. */
static int divide_by_shifting(Optimiser* opt, int dividend, int shift)
{
	int sign = add_node(opt, IR_SAR, IRT_I32, dividend, add_constant(opt, IRT_I32, 31));
	int bias = add_node(opt, IR_SHR, IRT_I32, sign, add_constant(opt, IRT_I32, 32 - shift));
	return add_node(opt, IR_SAR, IRT_I32, add_node(opt, IR_ADD, IRT_I32, dividend, bias),
	                add_constant(opt, IRT_I32, shift));
}

/* The quotient of a 32-bit division by a constant without a division, where
   one is known: the dividend is `a`, the divisor `constant`. */
static int constant_quotient(Optimiser* opt, int a, long long constant, int is_signed)
{
	int shift;
	if (is_signed)
	{
		if (constant < 2) return EG_NO_CLASS;
		shift = power_of_two_log((unsigned long long)constant);
		if (shift > 0) return shift <= 30 ? divide_by_shifting(opt, a, shift) : EG_NO_CLASS;
		return divide_by_multiplying(opt, a, (unsigned long long)constant, 1);
	}
	/* Canonical i32 constants are sign extended; the divisor is unsigned. */
	constant = (long long)((unsigned long long)constant & 0xffffffffull);
	if (constant < 2 || constant >= 0x80000000LL || power_of_two_log((unsigned long long)constant) >= 0)
		return EG_NO_CLASS;
	return divide_by_multiplying(opt, a, (unsigned long long)constant, 0);
}

/* Applies every rewrite whose left hand side matches this node. Each match adds
   the right hand side to the graph and unions it with the node's class. */
static void apply_rules(Optimiser* opt, int node_id)
{
	EGraph* graph = &opt->graph;
	ENode node = graph->nodes[node_id];
	int owner = egraph_find(graph, graph->node_class[node_id]);
	IrType type = (IrType)node.type;
	int a = node.child_count > 0 ? egraph_find(graph, node.children[0]) : EG_NO_CLASS;
	int b = node.child_count > 1 ? egraph_find(graph, node.children[1]) : EG_NO_CLASS;
	long long constant_a = 0;
	long long constant_b = 0;
	int has_a = a != EG_NO_CLASS && is_constant(opt, a, &constant_a);
	int has_b = b != EG_NO_CLASS && is_constant(opt, b, &constant_b);
	int bits = ir_type_size(type) * 8;
	if (bits <= 0) bits = 64;

	switch (node.op)
	{
	case IR_ADD:
		/* Commutativity keeps the mirrored form available to later rules. */
		egraph_union(graph, owner, add_node(opt, IR_ADD, type, b, a));
		if (has_b && constant_b == 0) egraph_union(graph, owner, a);
		if (has_a && constant_a == 0) egraph_union(graph, owner, b);
		if (a == b)
		{
			egraph_union(graph, owner, add_node(opt, IR_SHL, type, a, add_constant(opt, type, 1)));
		}
		/* (x + c1) + c2 -> x + (c1 + c2) */
		if (has_b)
		{
			int inner = egraph_find_node(graph, a, IR_ADD);
			if (inner >= 0)
			{
				int x = egraph_find(graph, graph->nodes[inner].children[0]);
				int y = egraph_find(graph, graph->nodes[inner].children[1]);
				long long inner_constant;
				if (is_constant(opt, y, &inner_constant))
				{
					egraph_union(graph, owner,
					             add_node(opt, IR_ADD, type, x,
					                      add_constant(opt, type,
					                                   (long long)((unsigned long long)inner_constant +
					                                               (unsigned long long)constant_b))));
				}
			}
		}
		/* x + (-y) -> x - y */
		{
			int negated = egraph_find_node(graph, b, IR_NEG);
			if (negated >= 0)
			{
				egraph_union(graph, owner,
				             add_node(opt, IR_SUB, type, a, egraph_find(graph, graph->nodes[negated].children[0])));
			}
		}
		/* (a * x) + (b * x) -> (a + b) * x  */
		{
			int left_mul = egraph_find_node(graph, a, IR_MUL);
			int right_mul = egraph_find_node(graph, b, IR_MUL);
			if (left_mul >= 0 && right_mul >= 0)
			{
				int la = egraph_find(graph, graph->nodes[left_mul].children[0]);
				int lb = egraph_find(graph, graph->nodes[left_mul].children[1]);
				int ra = egraph_find(graph, graph->nodes[right_mul].children[0]);
				int rb = egraph_find(graph, graph->nodes[right_mul].children[1]);
				if (la == ra)
				{
					egraph_union(graph, owner, add_node(opt, IR_MUL, type, la, add_node(opt, IR_ADD, type, lb, rb)));
				}
				if (lb == rb)
				{
					egraph_union(graph, owner, add_node(opt, IR_MUL, type, lb, add_node(opt, IR_ADD, type, la, ra)));
				}
			}
			/* (x * c) + x -> x * (c + 1) */
			if (left_mul >= 0)
			{
				int la = egraph_find(graph, graph->nodes[left_mul].children[0]);
				int lb = egraph_find(graph, graph->nodes[left_mul].children[1]);
				long long factor;
				if (la == b && is_constant(opt, lb, &factor))
				{
					egraph_union(graph, owner,
					             add_node(opt, IR_MUL, type, b,
					                      add_constant(opt, type, (long long)((unsigned long long)factor + 1ull))));
				}
				if (lb == b && is_constant(opt, la, &factor))
				{
					egraph_union(graph, owner,
					             add_node(opt, IR_MUL, type, b,
					                      add_constant(opt, type, (long long)((unsigned long long)factor + 1ull))));
				}
			}
		}
		/* Associativity: (x + y) + z -> x + (y + z) */
		{
			int inner = egraph_find_node(graph, a, IR_ADD);
			if (inner >= 0)
			{
				int x = egraph_find(graph, graph->nodes[inner].children[0]);
				int y = egraph_find(graph, graph->nodes[inner].children[1]);
				egraph_union(graph, owner, add_node(opt, IR_ADD, type, x, add_node(opt, IR_ADD, type, y, b)));
			}
		}
		break;

	case IR_SUB:
		if (a == b) egraph_union(graph, owner, add_constant(opt, type, 0));
		if (has_b && constant_b == 0) egraph_union(graph, owner, a);
		if (has_a && constant_a == 0)
		{
			egraph_union(graph, owner, add_node(opt, IR_NEG, type, b, EG_NO_CLASS));
		}
		/* x - c -> x + (-c) lets the addition rules take over. */
		if (has_b)
		{
			egraph_union(graph, owner,
			             add_node(opt, IR_ADD, type, a,
			                      add_constant(opt, type, (long long)(0ull - (unsigned long long)constant_b))));
		}
		else if (!has_a)
		{
			/* So does x - y -> x + (-y), which lets (v + w) - y reassociate to
			   v + (w - y); `x + (-y) -> x - y` turns the negation back. */
			egraph_union(graph, owner, add_node(opt, IR_ADD, type, a, add_node(opt, IR_NEG, type, b, EG_NO_CLASS)));
		}
		/* (x + y) - y -> x  and  (x + y) - x -> y */
		{
			int inner = egraph_find_node(graph, a, IR_ADD);
			if (inner >= 0)
			{
				int x = egraph_find(graph, graph->nodes[inner].children[0]);
				int y = egraph_find(graph, graph->nodes[inner].children[1]);
				if (y == b) egraph_union(graph, owner, x);
				if (x == b) egraph_union(graph, owner, y);
			}
		}
		/* (x * c) - x -> x * (c - 1) */
		{
			int inner = egraph_find_node(graph, a, IR_MUL);
			if (inner >= 0)
			{
				int x = egraph_find(graph, graph->nodes[inner].children[0]);
				int y = egraph_find(graph, graph->nodes[inner].children[1]);
				long long factor;
				if (x == b && is_constant(opt, y, &factor))
				{
					egraph_union(graph, owner,
					             add_node(opt, IR_MUL, type, b,
					                      add_constant(opt, type, (long long)((unsigned long long)factor - 1ull))));
				}
				if (y == b && is_constant(opt, x, &factor))
				{
					egraph_union(graph, owner,
					             add_node(opt, IR_MUL, type, b,
					                      add_constant(opt, type, (long long)((unsigned long long)factor - 1ull))));
				}
			}
		}
		break;

	case IR_MUL:
		egraph_union(graph, owner, add_node(opt, IR_MUL, type, b, a));
		if (has_b && constant_b == 0) egraph_union(graph, owner, add_constant(opt, type, 0));
		if (has_b && constant_b == 1) egraph_union(graph, owner, a);
		if (has_b && constant_b == -1)
		{
			egraph_union(graph, owner, add_node(opt, IR_NEG, type, a, EG_NO_CLASS));
		}
		if (has_b)
		{
			int shift = power_of_two_log((unsigned long long)constant_b);
			if (shift > 0 && shift < bits)
			{
				egraph_union(graph, owner, add_node(opt, IR_SHL, type, a, add_constant(opt, type, shift)));
			}
			/* x * (2^k + 1) -> (x << k) + x, which the backend folds into lea. */
			if (constant_b > 2)
			{
				int plus = power_of_two_log((unsigned long long)constant_b - 1ull);
				int minus = power_of_two_log((unsigned long long)constant_b + 1ull);
				if (plus > 0 && plus < bits)
				{
					egraph_union(graph, owner,
					             add_node(opt, IR_ADD, type,
					                      add_node(opt, IR_SHL, type, a, add_constant(opt, type, plus)), a));
				}
				if (minus > 0 && minus < bits)
				{
					egraph_union(graph, owner,
					             add_node(opt, IR_SUB, type,
					                      add_node(opt, IR_SHL, type, a, add_constant(opt, type, minus)), a));
				}
			}
		}
		/* (x * c1) * c2 -> x * (c1 * c2) */
		if (has_b)
		{
			int inner = egraph_find_node(graph, a, IR_MUL);
			if (inner >= 0)
			{
				int x = egraph_find(graph, graph->nodes[inner].children[0]);
				int y = egraph_find(graph, graph->nodes[inner].children[1]);
				long long inner_constant;
				if (is_constant(opt, y, &inner_constant))
				{
					egraph_union(graph, owner,
					             add_node(opt, IR_MUL, type, x,
					                      add_constant(opt, type,
					                                   (long long)((unsigned long long)inner_constant *
					                                               (unsigned long long)constant_b))));
				}
			}
		}
		/* x * (y + z) -> x*y + x*z */
		{
			int sum = egraph_find_node(graph, b, IR_ADD);
			if (sum >= 0)
			{
				int y = egraph_find(graph, graph->nodes[sum].children[0]);
				int z = egraph_find(graph, graph->nodes[sum].children[1]);
				egraph_union(graph, owner,
				             add_node(opt, IR_ADD, type, add_node(opt, IR_MUL, type, a, y),
				                      add_node(opt, IR_MUL, type, a, z)));
			}
		}
		break;

	case IR_UDIV:
		if (has_b && constant_b == 1) egraph_union(graph, owner, a);
		if (has_b)
		{
			int shift = power_of_two_log((unsigned long long)constant_b);
			if (shift > 0 && shift < bits)
			{
				egraph_union(graph, owner, add_node(opt, IR_SHR, type, a, add_constant(opt, type, shift)));
			}
		}
		if (has_b && type == IRT_I32 && opt->options->divide_by_multiplying)
		{
			egraph_union(graph, owner, constant_quotient(opt, a, constant_b, 0));
		}
		break;

	case IR_SDIV:
		if (has_b && constant_b == 1) egraph_union(graph, owner, a);
		if (has_b && constant_b == -1)
		{
			egraph_union(graph, owner, add_node(opt, IR_NEG, type, a, EG_NO_CLASS));
		}
		if (has_b && type == IRT_I32 && opt->options->divide_by_multiplying)
		{
			egraph_union(graph, owner, constant_quotient(opt, a, constant_b, 1));
		}
		break;

	case IR_UREM:
	case IR_SREM:
		if (has_b && node.op == IR_UREM)
		{
			int shift = power_of_two_log((unsigned long long)constant_b);
			if (shift > 0 && shift < bits)
			{
				egraph_union(graph, owner,
				             add_node(opt, IR_AND, type, a,
				                      add_constant(opt, type, (long long)((unsigned long long)constant_b - 1ull))));
			}
			if (constant_b == 1) egraph_union(graph, owner, add_constant(opt, type, 0));
		}
		/* x % d = x - (x / d) * d */
		if (has_b && type == IRT_I32 && opt->options->divide_by_multiplying)
		{
			int quotient = constant_quotient(opt, a, constant_b, node.op == IR_SREM);
			if (quotient != EG_NO_CLASS)
			{
				egraph_union(graph, owner,
				             add_node(opt, IR_SUB, type, a,
				                      add_node(opt, IR_MUL, type, quotient, add_constant(opt, type, constant_b))));
			}
		}
		break;

	case IR_AND:
		egraph_union(graph, owner, add_node(opt, IR_AND, type, b, a));
		if (a == b) egraph_union(graph, owner, a);
		if (has_b && constant_b == 0) egraph_union(graph, owner, add_constant(opt, type, 0));
		if (has_b && constant_b == -1) egraph_union(graph, owner, a);
		/* (x | y) & x -> x */
		{
			int inner = egraph_find_node(graph, a, IR_OR);
			if (inner >= 0)
			{
				int x = egraph_find(graph, graph->nodes[inner].children[0]);
				int y = egraph_find(graph, graph->nodes[inner].children[1]);
				if (x == b || y == b) egraph_union(graph, owner, b);
			}
		}
		/* (x & y) | (x & z) factoring is expressed from the OR side. */
		break;

	case IR_OR:
		egraph_union(graph, owner, add_node(opt, IR_OR, type, b, a));
		if (a == b) egraph_union(graph, owner, a);
		if (has_b && constant_b == 0) egraph_union(graph, owner, a);
		if (has_b && constant_b == -1) egraph_union(graph, owner, add_constant(opt, type, -1));
		{
			int left_and = egraph_find_node(graph, a, IR_AND);
			int right_and = egraph_find_node(graph, b, IR_AND);
			if (left_and >= 0 && right_and >= 0)
			{
				int la = egraph_find(graph, graph->nodes[left_and].children[0]);
				int lb = egraph_find(graph, graph->nodes[left_and].children[1]);
				int ra = egraph_find(graph, graph->nodes[right_and].children[0]);
				int rb = egraph_find(graph, graph->nodes[right_and].children[1]);
				if (la == ra)
				{
					egraph_union(graph, owner, add_node(opt, IR_AND, type, la, add_node(opt, IR_OR, type, lb, rb)));
				}
			}
			/* x | (x & y) -> x */
			if (right_and >= 0)
			{
				int ra = egraph_find(graph, graph->nodes[right_and].children[0]);
				int rb = egraph_find(graph, graph->nodes[right_and].children[1]);
				if (ra == a || rb == a) egraph_union(graph, owner, a);
			}
		}
		break;

	case IR_XOR:
		egraph_union(graph, owner, add_node(opt, IR_XOR, type, b, a));
		if (a == b) egraph_union(graph, owner, add_constant(opt, type, 0));
		if (has_b && constant_b == 0) egraph_union(graph, owner, a);
		if (has_b && constant_b == -1)
		{
			egraph_union(graph, owner, add_node(opt, IR_NOT, type, a, EG_NO_CLASS));
		}
		break;

	case IR_SHL:
		if (has_b && constant_b == 0) egraph_union(graph, owner, a);
		/* (x << c1) << c2 -> x << (c1 + c2) */
		if (has_b)
		{
			int inner = egraph_find_node(graph, a, IR_SHL);
			if (inner >= 0)
			{
				int x = egraph_find(graph, graph->nodes[inner].children[0]);
				int y = egraph_find(graph, graph->nodes[inner].children[1]);
				long long inner_constant;
				if (is_constant(opt, y, &inner_constant) && inner_constant >= 0 && inner_constant < bits &&
				    constant_b >= 0 && constant_b < bits - inner_constant)
				{
					egraph_union(graph, owner,
					             add_node(opt, IR_SHL, type, x, add_constant(opt, type, inner_constant + constant_b)));
				}
			}
			if (constant_b > 0 && constant_b < bits)
			{
				egraph_union(graph, owner,
				             add_node(opt, IR_MUL, type, a, add_constant(opt, type, (long long)(1ull << constant_b))));
			}
		}
		break;

	case IR_SHR:
	case IR_SAR:
		if (has_b && constant_b == 0) egraph_union(graph, owner, a);
		break;

	case IR_NEG:
	{
		int inner = egraph_find_node(graph, a, IR_NEG);
		if (inner >= 0) egraph_union(graph, owner, egraph_find(graph, graph->nodes[inner].children[0]));
		/* -(x - y) -> y - x */
		inner = egraph_find_node(graph, a, IR_SUB);
		if (inner >= 0)
		{
			egraph_union(graph, owner,
			             add_node(opt, IR_SUB, type, egraph_find(graph, graph->nodes[inner].children[1]),
			                      egraph_find(graph, graph->nodes[inner].children[0])));
		}
		egraph_union(graph, owner, add_node(opt, IR_SUB, type, add_constant(opt, type, 0), a));
		break;
	}

	case IR_NOT:
	{
		int inner = egraph_find_node(graph, a, IR_NOT);
		if (inner >= 0) egraph_union(graph, owner, egraph_find(graph, graph->nodes[inner].children[0]));
		egraph_union(graph, owner, add_node(opt, IR_XOR, type, a, add_constant(opt, class_type(opt, a), -1)));
		break;
	}

	case IR_EQ:
	case IR_NE:
		egraph_union(graph, owner, add_node(opt, (IrOp)node.op, type, b, a));
		if (a == b)
		{
			egraph_union(graph, owner, add_constant(opt, type, node.op == IR_EQ ? 1 : 0));
		}
		break;

	case IR_SLT:
	case IR_ULT:
		if (a == b) egraph_union(graph, owner, add_constant(opt, type, 0));
		break;

	case IR_SLE:
	case IR_ULE:
		if (a == b) egraph_union(graph, owner, add_constant(opt, type, 1));
		break;

	case IR_SELECT:
		if (has_a)
		{
			int chosen = constant_a != 0 ? egraph_find(graph, node.children[1]) : egraph_find(graph, node.children[2]);
			egraph_union(graph, owner, chosen);
		}
		if (node.child_count == 3 && egraph_find(graph, node.children[1]) == egraph_find(graph, node.children[2]))
		{
			egraph_union(graph, owner, egraph_find(graph, node.children[1]));
		}
		break;

	default: break;
	}

	/* Whenever a class is known to be constant, make the constant available. */
	if (graph->classes[owner].has_const)
	{
		egraph_union(graph, owner, add_constant(opt, type, graph->classes[owner].const_value));
	}
}

static int saturate(Optimiser* opt, int* saturated_out)
{
	int iteration;
	for (iteration = 0; iteration < opt->options->max_iterations; iteration += 1)
	{
		int before_nodes = opt->graph.node_count;
		int before_merges = opt->graph.merges;
		int snapshot = opt->graph.node_count;
		int index;
		for (index = 0; index < snapshot; index += 1) apply_rules(opt, index);
		egraph_rebuild(&opt->graph);
		if (opt->graph.node_count == before_nodes && opt->graph.merges == before_merges)
		{
			if (saturated_out != NULL) *saturated_out = 1;
			return iteration + 1;
		}
		if (opt->graph.node_count >= opt->graph.node_limit) return iteration + 1;
	}
	return opt->options->max_iterations;
}

/* -------------------------------------------------------------- extraction */

#define COST_INFINITE 0x3fffffffLL
#define NO_PHI (-1)

typedef struct
{
	long long* class_cost;
	int* class_node;
	int* class_phi_depth;   /* loop depth of the deepest phi the class's value depends on, or NO_PHI */
	int* class_phi_latency; /* modelled latency from the phis at that depth to the value; see extract_best */
} Extraction;

/* Picks the cheapest node of every class. Among equally cheap ones it prefers
   the node whose value is ready soonest after the phis of the innermost loop
   it depends on: that loop's recurrence through a phi then takes as few cycles
   as the rewrites allow, while values that depend only on outer loops are
   ready before the inner loop starts. `(total + x) + c` becomes
   `total + (x + c)`, one addition after the phi rather than two, and
   `(v + 16 * a) - a`, where v arrives late, becomes `v + (16 * a - a)`,
   computed while v is still on its way. A value that depends on no phi is
   ready soonest when what arrives last is used last, each load or call
   arriving at its place in the function: the products of an unrolled loop
   are summed as they arrive, each freeing its register, rather than all
   held until the last. */
static void extract_best(Optimiser* opt, Extraction* extraction)
{
	EGraph* graph = &opt->graph;
	IrFunc* function = opt->func;
	int changed = 1;
	int rounds = 0;
	int index;
	size_t classes = (size_t)(graph->class_count > 0 ? graph->class_count : 1);
	int* arrival = (int*)xcalloc((size_t)(function->inst_count > 0 ? function->inst_count : 1), sizeof(int));
	int position = 0;

	extraction->class_cost = (long long*)xmalloc(sizeof(long long) * classes);
	extraction->class_node = (int*)xmalloc(sizeof(int) * classes);
	extraction->class_phi_depth = (int*)xmalloc(sizeof(int) * classes);
	extraction->class_phi_latency = (int*)xmalloc(sizeof(int) * classes);
	for (index = 0; index < graph->class_count; index += 1)
	{
		extraction->class_cost[index] = COST_INFINITE;
		extraction->class_node[index] = -1;
		extraction->class_phi_depth[index] = NO_PHI;
		extraction->class_phi_latency[index] = 0;
	}
	for (index = 0; index < function->rpo.count; index += 1)
	{
		IntVec* list = &function->blocks[function->rpo.data[index]].instructions;
		int cursor;
		for (cursor = 0; cursor < list->count; cursor += 1)
		{
			arrival[list->data[cursor]] = position;
			position += 1;
		}
	}

	while (changed && rounds < 64)
	{
		changed = 0;
		rounds += 1;
		for (index = 0; index < graph->node_count; index += 1)
		{
			ENode* node = &graph->nodes[index];
			int owner = egraph_find(graph, graph->node_class[index]);
			long long cost;
			int depth = NO_PHI;
			int latency = 0;
			int operation = 0;
			int child;
			if (node->op == EOP_OPAQUE)
			{
				IrInst* value = &function->insts[(int)node->imm];
				cost = 0;
				if (value->op == IR_PHI && value->block != IR_NONE) depth = function->blocks[value->block].loop_depth;
				else latency = arrival[(int)node->imm];
			}
			else
			{
				cost = opt_op_cost((IrOp)node->op, (IrType)node->type);
				operation = (int)cost;
			}
			for (child = 0; child < node->child_count; child += 1)
			{
				int child_class = egraph_find(graph, node->children[child]);
				long long child_cost = extraction->class_cost[child_class];
				int child_depth = extraction->class_phi_depth[child_class];
				int child_latency = extraction->class_phi_latency[child_class] + operation;
				if (child_cost >= COST_INFINITE)
				{
					cost = COST_INFINITE;
					break;
				}
				cost += child_cost;
				if (child_depth > depth || (child_depth == depth && child_latency > latency))
				{
					depth = child_depth;
					latency = child_latency;
				}
			}
			if (cost < extraction->class_cost[owner] ||
			    (cost == extraction->class_cost[owner] && cost < COST_INFINITE &&
			     (depth < extraction->class_phi_depth[owner] ||
			      (depth == extraction->class_phi_depth[owner] && latency < extraction->class_phi_latency[owner]))))
			{
				extraction->class_cost[owner] = cost;
				extraction->class_node[owner] = index;
				extraction->class_phi_depth[owner] = depth;
				extraction->class_phi_latency[owner] = latency;
				changed = 1;
			}
		}
	}
	free(arrival);
}

/* --------------------------------------------------- rebuilding into the IR */

typedef struct
{
	Optimiser* opt;
	IrFunc* func;
	Extraction* extraction;
	int* materialised; /* e-class -> IR instruction id */
	IntVec created;    /* new instruction ids in topological order */
	unsigned char* is_new;
	int depth_guard;
} Rebuilder;

static int materialise(Rebuilder* rebuilder, int class_id);

static int materialise_children(Rebuilder* rebuilder, ENode* node, int* out)
{
	int child;
	for (child = 0; child < node->child_count; child += 1)
	{
		out[child] = materialise(rebuilder, node->children[child]);
		if (out[child] == IR_NONE) return 0;
	}
	return 1;
}

static int materialise(Rebuilder* rebuilder, int class_id)
{
	EGraph* graph = &rebuilder->opt->graph;
	int owner = egraph_find(graph, class_id);
	int node_id;
	ENode* node;
	int children[3];
	int id;

	if (rebuilder->materialised[owner] != IR_NONE) return rebuilder->materialised[owner];
	node_id = rebuilder->extraction->class_node[owner];
	if (node_id < 0) return IR_NONE;
	node = &graph->nodes[node_id];

	if (node->op == EOP_OPAQUE)
	{
		rebuilder->materialised[owner] = (int)node->imm;
		return (int)node->imm;
	}

	rebuilder->depth_guard += 1;
	if (rebuilder->depth_guard > 100000)
	{
		rebuilder->depth_guard -= 1;
		return IR_NONE;
	}
	if (!materialise_children(rebuilder, node, children))
	{
		rebuilder->depth_guard -= 1;
		return IR_NONE;
	}
	rebuilder->depth_guard -= 1;

	id = ir_make(rebuilder->func, (IrOp)node->op, (IrType)node->type, node->child_count > 0 ? children[0] : IR_NONE,
	             node->child_count > 1 ? children[1] : IR_NONE, node->child_count > 2 ? children[2] : IR_NONE);
	rebuilder->func->insts[id].imm = node->imm;
	rebuilder->func->insts[id].symbol = node->symbol;
	rebuilder->materialised[owner] = id;
	intvec_push(&rebuilder->created, id);
	return id;
}

/* ---------------------------------------------------------------- placement */

typedef struct
{
	int* block_of; /* instruction -> block, IR_NONE when unplaced */
	unsigned char* pinned;
} Placement;

/* Latest legal block: the dominator-tree meet of every use. */
static int compute_latest(IrFunc* function, Placement* placement, int value, IntVec* use_blocks)
{
	int result = IR_NONE;
	int index;
	(void)placement;
	(void)value;
	for (index = 0; index < use_blocks->count; index += 1)
	{
		result = result == IR_NONE ? use_blocks->data[index] : ir_dom_lca(function, result, use_blocks->data[index]);
	}
	return result;
}

/* Earliest legal block: the deepest operand definition. Computed bottom up so a
   value never floats above anything it depends on. */
static int compute_earliest(IrFunc* function, const int* earliest_of, int value)
{
	int result = function->entry;
	int count = ir_arg_count(function, value);
	int index;
	for (index = 0; index < count; index += 1)
	{
		int operand = ir_arg(function, value, index);
		int block;
		if (operand == IR_NONE) continue;
		block = earliest_of[operand];
		if (block == IR_NONE) continue;
		if (function->blocks[block].dom_depth > function->blocks[result].dom_depth) result = block;
	}
	return result;
}

/* Walks up the dominator tree from `latest` to `earliest`, keeping the block
   with the smallest loop depth. This is what hoists loop invariants. */
static int pick_block(IrFunc* function, int earliest, int latest)
{
	int best = latest;
	int cursor = latest;
	if (latest == IR_NONE) return earliest;
	while (cursor != IR_NONE)
	{
		if (function->blocks[cursor].loop_depth < function->blocks[best].loop_depth) best = cursor;
		if (cursor == earliest) break;
		if (cursor == function->entry) break;
		cursor = function->blocks[cursor].idom;
	}
	return best;
}

/* Orders each block's new instructions. One goes in just before the first
   pinned instruction that reads it, unless it can go earlier without holding
   more values live: once its operands are in place and it is the last reader
   of one made in the block, it goes in at once. So the additions of an
   unrolled loop follow its loads instead of waiting for the back edge with
   every load held in a register. */
typedef struct
{
	IrFunc* function;
	const int* block_of;
	unsigned char* emitted; /* in its block's order, or pinned and so in it later */
	unsigned char* done;    /* in its block's order already */
	unsigned char* live;    /* read, directly or not, by an effect */
	unsigned char* escapes; /* read by a phi or in another block */
	int* readers;           /* reads still to come in the value's own block */
	int* reader_start;      /* the new instructions reading each value, in reader_list */
	int* reader_list;
	IntVec* order;
	IntVec ready;
	int block;
} Scheduler;

static void schedule_init(Scheduler* scheduler, IrFunc* function, const Placement* placement, IntVec* order)
{
	int count = function->inst_count;
	int* fill;
	IntVec work;
	int index;
	memset(scheduler, 0, sizeof(*scheduler));
	scheduler->function = function;
	scheduler->block_of = placement->block_of;
	scheduler->order = order;
	scheduler->emitted = (unsigned char*)xcalloc((size_t)(count > 0 ? count : 1), 1);
	scheduler->done = (unsigned char*)xcalloc((size_t)(count > 0 ? count : 1), 1);
	scheduler->live = (unsigned char*)xcalloc((size_t)(count > 0 ? count : 1), 1);
	scheduler->escapes = (unsigned char*)xcalloc((size_t)(count > 0 ? count : 1), 1);
	scheduler->readers = (int*)xcalloc((size_t)(count > 0 ? count : 1), sizeof(int));
	scheduler->reader_start = (int*)xcalloc((size_t)count + 1, sizeof(int));
	intvec_init(&scheduler->ready);
	for (index = 0; index < count; index += 1) scheduler->emitted[index] = placement->pinned[index];

	/* The pure instructions the e-graph replaced are no longer live. */
	intvec_init(&work);
	for (index = 0; index < function->rpo.count; index += 1)
	{
		IntVec* list = &function->blocks[function->rpo.data[index]].instructions;
		int cursor;
		for (cursor = 0; cursor < list->count; cursor += 1)
		{
			int id = list->data[cursor];
			if (ir_is_pure((IrOp)function->insts[id].op)) continue;
			scheduler->live[id] = 1;
			intvec_push(&work, id);
		}
	}
	while (work.count > 0)
	{
		int id = work.data[work.count - 1];
		int arguments = ir_arg_count(function, id);
		int argument;
		work.count -= 1;
		for (argument = 0; argument < arguments; argument += 1)
		{
			int operand = ir_arg(function, id, argument);
			if (operand == IR_NONE || scheduler->live[operand]) continue;
			scheduler->live[operand] = 1;
			intvec_push(&work, operand);
		}
	}
	intvec_free(&work);

	for (index = 0; index < count; index += 1)
	{
		int arguments;
		int argument;
		if (!scheduler->live[index] || placement->block_of[index] == IR_NONE) continue;
		arguments = ir_arg_count(function, index);
		for (argument = 0; argument < arguments; argument += 1)
		{
			int operand = ir_arg(function, index, argument);
			if (operand == IR_NONE) continue;
			if (function->insts[index].op == IR_PHI || placement->block_of[operand] != placement->block_of[index])
			{
				scheduler->escapes[operand] = 1;
				continue;
			}
			scheduler->readers[operand] += 1;
			if (!placement->pinned[index]) scheduler->reader_start[operand + 1] += 1;
		}
	}
	for (index = 0; index < count; index += 1) scheduler->reader_start[index + 1] += scheduler->reader_start[index];
	scheduler->reader_list = (int*)xmalloc(
		sizeof(int) * (size_t)(count > 0 && scheduler->reader_start[count] > 0 ? scheduler->reader_start[count] : 1));
	fill = (int*)xmalloc(sizeof(int) * (size_t)(count > 0 ? count : 1));
	for (index = 0; index < count; index += 1) fill[index] = scheduler->reader_start[index];
	for (index = 0; index < count; index += 1)
	{
		int arguments;
		int argument;
		if (!scheduler->live[index] || placement->pinned[index] || placement->block_of[index] == IR_NONE) continue;
		arguments = ir_arg_count(function, index);
		for (argument = 0; argument < arguments; argument += 1)
		{
			int operand = ir_arg(function, index, argument);
			if (operand == IR_NONE || placement->block_of[operand] != placement->block_of[index]) continue;
			scheduler->reader_list[fill[operand]] = index;
			fill[operand] += 1;
		}
	}
	free(fill);
}

static void schedule_free(Scheduler* scheduler)
{
	intvec_free(&scheduler->ready);
	free(scheduler->reader_list);
	free(scheduler->reader_start);
	free(scheduler->readers);
	free(scheduler->escapes);
	free(scheduler->live);
	free(scheduler->done);
	free(scheduler->emitted);
}

/* Appends `id` to the block's order and offers its readers, and the other
   readers of its operands, for early placement. */
static void schedule_emit(Scheduler* scheduler, int id)
{
	IrFunc* function = scheduler->function;
	int arguments = ir_arg_count(function, id);
	int argument;
	int cursor;
	intvec_push(scheduler->order, id);
	scheduler->done[id] = 1;
	scheduler->emitted[id] = 1;
	function->insts[id].block = scheduler->block;
	if (!scheduler->live[id]) return;
	for (cursor = scheduler->reader_start[id]; cursor < scheduler->reader_start[id + 1]; cursor += 1)
	{
		intvec_push(&scheduler->ready, scheduler->reader_list[cursor]);
	}
	if (function->insts[id].op == IR_PHI) return;
	for (argument = 0; argument < arguments; argument += 1)
	{
		int operand = ir_arg(function, id, argument);
		if (operand == IR_NONE || scheduler->block_of[operand] != scheduler->block) continue;
		scheduler->readers[operand] -= 1;
		/* Only its last reader, which reads it at most three times, can free it. */
		if (scheduler->escapes[operand] || scheduler->readers[operand] > 3) continue;
		for (cursor = scheduler->reader_start[operand]; cursor < scheduler->reader_start[operand + 1]; cursor += 1)
		{
			intvec_push(&scheduler->ready, scheduler->reader_list[cursor]);
		}
	}
}

/* Whether a new instruction can go in now and is the last reader of a value
   made in the block. Comparisons wait for the branches that test them. */
static int schedule_wanted(Scheduler* scheduler, int id)
{
	IrFunc* function = scheduler->function;
	IrOp op = (IrOp)function->insts[id].op;
	int arguments = ir_arg_count(function, id);
	int argument;
	int frees = 0;
	if (scheduler->emitted[id] || !scheduler->live[id] || scheduler->block_of[id] != scheduler->block) return 0;
	if ((op >= IR_EQ && op <= IR_ULE) || (op >= IR_FEQ && op <= IR_FLE)) return 0;
	for (argument = 0; argument < arguments; argument += 1)
	{
		int operand = ir_arg(function, id, argument);
		int reads = 0;
		int other;
		if (operand == IR_NONE || scheduler->block_of[operand] != scheduler->block) continue;
		if (!scheduler->done[operand])
		{
			/* A constant or an address not yet placed goes in just before. */
			if (scheduler->emitted[operand] || ir_arg_count(function, operand) != 0) return 0;
			continue;
		}
		for (other = 0; other < arguments; other += 1) reads += ir_arg(function, id, other) == operand;
		if (!scheduler->escapes[operand] && scheduler->readers[operand] == reads) frees = 1;
	}
	return frees;
}

static void schedule_drain(Scheduler* scheduler)
{
	while (scheduler->ready.count > 0)
	{
		int id = scheduler->ready.data[scheduler->ready.count - 1];
		int arguments;
		int argument;
		scheduler->ready.count -= 1;
		if (!schedule_wanted(scheduler, id)) continue;
		arguments = ir_arg_count(scheduler->function, id);
		for (argument = 0; argument < arguments; argument += 1)
		{
			int operand = ir_arg(scheduler->function, id, argument);
			if (operand == IR_NONE || scheduler->block_of[operand] != scheduler->block || scheduler->done[operand])
				continue;
			schedule_emit(scheduler, operand);
		}
		schedule_emit(scheduler, id);
	}
}

/* ---------------------------------------------------- snapshot and recovery */

typedef struct
{
	IrInst* insts;
	int inst_count;
	IntVec extra;
	IntVec* block_instructions;
	int block_count;
} IrSnapshot;

static void snapshot_take(IrFunc* function, IrSnapshot* snapshot)
{
	int index;
	snapshot->inst_count = function->inst_count;
	snapshot->insts = (IrInst*)xmalloc(sizeof(IrInst) * (size_t)(function->inst_count > 0 ? function->inst_count : 1));
	memcpy(snapshot->insts, function->insts, sizeof(IrInst) * (size_t)function->inst_count);
	intvec_init(&snapshot->extra);
	for (index = 0; index < function->extra.count; index += 1)
	{
		intvec_push(&snapshot->extra, function->extra.data[index]);
	}
	snapshot->block_count = function->block_count;
	snapshot->block_instructions = (IntVec*)xcalloc((size_t)(function->block_count > 0 ? function->block_count : 1),
	                                                sizeof(IntVec));
	for (index = 0; index < function->block_count; index += 1)
	{
		int cursor;
		intvec_init(&snapshot->block_instructions[index]);
		for (cursor = 0; cursor < function->blocks[index].instructions.count; cursor += 1)
		{
			intvec_push(&snapshot->block_instructions[index], function->blocks[index].instructions.data[cursor]);
		}
	}
}

static void snapshot_restore(IrFunc* function, IrSnapshot* snapshot)
{
	int index;
	memcpy(function->insts, snapshot->insts, sizeof(IrInst) * (size_t)snapshot->inst_count);
	function->inst_count = snapshot->inst_count;
	intvec_clear(&function->extra);
	for (index = 0; index < snapshot->extra.count; index += 1)
	{
		intvec_push(&function->extra, snapshot->extra.data[index]);
	}
	for (index = 0; index < snapshot->block_count && index < function->block_count; index += 1)
	{
		int cursor;
		intvec_clear(&function->blocks[index].instructions);
		for (cursor = 0; cursor < snapshot->block_instructions[index].count; cursor += 1)
		{
			intvec_push(&function->blocks[index].instructions, snapshot->block_instructions[index].data[cursor]);
		}
	}
	ir_analyze(function);
}

static void snapshot_free(IrSnapshot* snapshot)
{
	int index;
	for (index = 0; index < snapshot->block_count; index += 1)
	{
		intvec_free(&snapshot->block_instructions[index]);
	}
	free(snapshot->block_instructions);
	intvec_free(&snapshot->extra);
	free(snapshot->insts);
}

/* Every operand must be defined in a block that dominates its use, and, within
   one block, earlier in the instruction list; the phis must lead their block.
   Extraction merges expressions from unrelated blocks, so this is checked
   rather than assumed. */
static int verify_ssa_dominance(IrFunc* function)
{
	int* block_of = (int*)xmalloc(sizeof(int) * (size_t)(function->inst_count > 0 ? function->inst_count : 1));
	int* position_of = (int*)xmalloc(sizeof(int) * (size_t)(function->inst_count > 0 ? function->inst_count : 1));
	int index;
	int ok = 1;

	for (index = 0; index < function->inst_count; index += 1)
	{
		block_of[index] = IR_NONE;
		position_of[index] = -1;
	}
	for (index = 0; index < function->rpo.count; index += 1)
	{
		int block = function->rpo.data[index];
		int cursor;
		for (cursor = 0; cursor < function->blocks[block].instructions.count; cursor += 1)
		{
			int id = function->blocks[block].instructions.data[cursor];
			block_of[id] = block;
			position_of[id] = cursor;
		}
	}

	for (index = 0; ok && index < function->rpo.count; index += 1)
	{
		int block = function->rpo.data[index];
		int cursor;
		int past_phis = 0;
		for (cursor = 0; ok && cursor < function->blocks[block].instructions.count; cursor += 1)
		{
			int id = function->blocks[block].instructions.data[cursor];
			int count = ir_arg_count(function, id);
			int argument;
			if (function->insts[id].op != IR_PHI) past_phis = 1;
			else if (past_phis) ok = 0;
			for (argument = 0; argument < count; argument += 1)
			{
				int operand = ir_arg(function, id, argument);
				int defining;
				if (operand == IR_NONE) continue;
				defining = block_of[operand];
				if (defining == IR_NONE)
				{
					ok = 0;
					break;
				}
				if (function->insts[id].op == IR_PHI)
				{
					int pred = ir_phi_pred(function, id, argument);
					if (pred < 0 || pred >= function->block_count)
					{
						ok = 0;
						break;
					}
					if (!ir_dominates(function, defining, pred))
					{
						ok = 0;
						break;
					}
					continue;
				}
				if (defining == block)
				{
					if (position_of[operand] >= cursor)
					{
						ok = 0;
						break;
					}
				}
				else if (!ir_dominates(function, defining, block))
				{
					ok = 0;
					break;
				}
			}
		}
	}

	free(block_of);
	free(position_of);
	return ok;
}

/* ------------------------------------------------------ strength reduction */

/* A counted loop: a header phi that starts at `init` on the one entry from the
   preheader, grows by a positive constant on the one back edge, and is tested
   against a bound by the header's branch before each iteration. The bound and
   the increment that cannot wrap give the counter's range in the body. */
typedef struct
{
	int phi;
	int header;
	int preheader;
	int latch;
	int init;
	long long step;
	long long low;
	long long high;
	unsigned char* body; /* the blocks of the loop */
} Counter;

#define AFFINE_TERMS 8

/* counter * coefficient + constant + the sum of loop-invariant terms, each
   times its scale. A widened term is a narrow value sign extended to 64 bits
   before it is scaled. */
typedef struct
{
	long long coefficient;
	long long constant;
	int count;
	int terms[AFFINE_TERMS];
	long long scales[AFFINE_TERMS];
	unsigned char widened[AFFINE_TERMS];
} Affine;

/* The bounds of a value of at most 32 bits in `block`: constants, the counters
   of the loops around the block, and arithmetic on them that provably does not
   wrap in the value's type. The header itself runs the test once more, with
   the counter one step past its last iteration. */
static int value_bounds(IrFunc* function, const Counter* counters, int counter_count, int block, int value,
                        long long* low, long long* high, int depth)
{
	IrInst* inst = &function->insts[value];
	int size = ir_type_size((IrType)inst->type);
	long long max;
	long long left_low;
	long long left_high;
	long long right_low;
	long long right_high;
	int index;
	if (depth > 16 || size < 1 || size > 4 || ir_type_is_float((IrType)inst->type)) return 0;
	max = (long long)((1ull << (size * 8 - 1)) - 1ull);
	switch (inst->op)
	{
	case IR_CONST:
		*low = inst->imm;
		*high = inst->imm;
		return 1;
	case IR_PHI:
		for (index = 0; index < counter_count; index += 1)
		{
			const Counter* counter = &counters[index];
			if (counter->phi != value || !counter->body[block]) continue;
			*low = counter->low;
			*high = block == counter->header ? counter->high + counter->step : counter->high;
			return 1;
		}
		return 0;
	case IR_SEXT: return value_bounds(function, counters, counter_count, block, inst->arg0, low, high, depth + 1);
	case IR_ADD:
	case IR_SUB:
		if (!value_bounds(function, counters, counter_count, block, inst->arg0, &left_low, &left_high, depth + 1) ||
		    !value_bounds(function, counters, counter_count, block, inst->arg1, &right_low, &right_high, depth + 1))
			return 0;
		*low = inst->op == IR_ADD ? left_low + right_low : left_low - right_high;
		*high = inst->op == IR_ADD ? left_high + right_high : left_high - right_low;
		break;
	case IR_MUL:
	case IR_SHL:
	{
		long long factor;
		if (function->insts[inst->arg1].op != IR_CONST) return 0;
		factor = function->insts[inst->arg1].imm;
		if (inst->op == IR_SHL)
		{
			if (factor < 0 || factor > 30) return 0;
			factor = 1LL << factor;
		}
		if (factor < -max || factor > max) return 0;
		if (!value_bounds(function, counters, counter_count, block, inst->arg0, &left_low, &left_high, depth + 1))
			return 0;
		*low = factor >= 0 ? left_low * factor : left_high * factor;
		*high = factor >= 0 ? left_high * factor : left_low * factor;
		break;
	}
	default: return 0;
	}
	return *low >= -max - 1 && *high <= max && *low <= *high;
}

/* Two terms are the same value: one instruction, or addresses of one global
   or stack slot, which the lowering makes afresh at each use. */
static int same_term(IrFunc* function, int left, int right)
{
	IrInst* a = &function->insts[left];
	IrInst* b = &function->insts[right];
	if (left == right) return 1;
	if (a->op != b->op || a->imm != b->imm) return 0;
	if (a->op == IR_FRAME_ADDR) return 1;
	return a->op == IR_GLOBAL_ADDR && a->symbol != NULL && b->symbol != NULL && strcmp(a->symbol, b->symbol) == 0;
}

static int affine_term(IrFunc* function, Affine* affine, int value, long long scale, int widened)
{
	int index;
	for (index = 0; index < affine->count; index += 1)
	{
		if (!same_term(function, affine->terms[index], value) || affine->widened[index] != widened) continue;
		affine->scales[index] = (long long)((unsigned long long)affine->scales[index] + (unsigned long long)scale);
		return 1;
	}
	if (affine->count == AFFINE_TERMS) return 0;
	affine->terms[affine->count] = value;
	affine->scales[affine->count] = scale;
	affine->widened[affine->count] = (unsigned char)widened;
	affine->count += 1;
	return 1;
}

/* Adds `scale` times `value`, used in `block`, to `affine`, relative to the
   loop's counter. Sums wrap like the 64-bit addresses they describe. Below a
   sign extension from 32 bits (`widened`) the extension distributes over the
   arithmetic only because value_bounds has shown that none of it wraps. */
static int decompose(IrFunc* function, const Counter* counter, const Counter* counters, int counter_count, int block,
                     int value, long long scale, int widened, Affine* affine, int depth)
{
	IrInst* inst = &function->insts[value];
	long long factor;
	if (depth > 16 || scale > 0x40000000LL || scale < -0x40000000LL) return 0;
	if (value == counter->phi)
	{
		affine->coefficient = (long long)((unsigned long long)affine->coefficient + (unsigned long long)scale);
		return 1;
	}
	if (inst->op == IR_CONST)
	{
		affine->constant = (long long)((unsigned long long)affine->constant +
		                               (unsigned long long)scale * (unsigned long long)inst->imm);
		return 1;
	}
	if (inst->block == IR_NONE) return 0;
	/* An address of a global or a stack slot is the same in every iteration,
	   wherever the lowering put it. */
	if (!counter->body[inst->block] || inst->op == IR_GLOBAL_ADDR || inst->op == IR_FRAME_ADDR)
		return affine_term(function, affine, value, scale, widened);
	switch (inst->op)
	{
	case IR_ADD:
	case IR_SUB:
		return decompose(function, counter, counters, counter_count, block, inst->arg0, scale, widened, affine,
		                 depth + 1) &&
		       decompose(function, counter, counters, counter_count, block, inst->arg1,
		                 inst->op == IR_ADD ? scale : -scale, widened, affine, depth + 1);
	case IR_MUL:
	case IR_SHL:
		if (function->insts[inst->arg1].op != IR_CONST) return 0;
		factor = function->insts[inst->arg1].imm;
		if (inst->op == IR_SHL)
		{
			if (factor < 0 || factor > 30) return 0;
			factor = 1LL << factor;
		}
		if (factor > 0x40000000LL || factor < -0x40000000LL) return 0;
		return decompose(function, counter, counters, counter_count, block, inst->arg0, scale * factor, widened, affine,
		                 depth + 1);
	case IR_SEXT:
	{
		long long low;
		long long high;
		if (widened || inst->type != IRT_I64) return 0;
		if (!value_bounds(function, counters, counter_count, block, inst->arg0, &low, &high, 0)) return 0;
		return decompose(function, counter, counters, counter_count, block, inst->arg0, scale, 1, affine, depth + 1);
	}
	default: return 0;
	}
}

static int same_shape(IrFunc* function, const Affine* left, const Affine* right)
{
	int index;
	if (left->coefficient != right->coefficient || left->count != right->count) return 0;
	for (index = 0; index < left->count; index += 1)
	{
		int other;
		/* Terms are merged as they are added, so each matches at most one. */
		for (other = 0; other < right->count; other += 1)
		{
			if (same_term(function, left->terms[index], right->terms[other]) &&
			    left->scales[index] == right->scales[other] && left->widened[index] == right->widened[other])
				break;
		}
		if (other == right->count) return 0;
	}
	return 1;
}

static void insert_before_terminator(IrFunc* function, int block, int instruction)
{
	IntVec* list = &function->blocks[block].instructions;
	int terminator = list->data[list->count - 1];
	list->data[list->count - 1] = instruction;
	intvec_push(list, terminator);
	function->insts[instruction].block = block;
}

static int append_value(IrFunc* function, int block, IrOp op, IrType type, int left, int right, long long imm)
{
	int id = ir_make(function, op, type, left, right, IR_NONE);
	function->insts[id].imm = imm;
	insert_before_terminator(function, block, id);
	return id;
}

/* The affine value on entry to the loop, computed at the end of the
   preheader: the counter is still `init` there. */
static int affine_start(IrFunc* function, const Counter* counter, const Affine* affine)
{
	int block = counter->preheader;
	int total = append_value(function, block, IR_CONST, IRT_I64, IR_NONE, IR_NONE, affine->constant);
	int initial = counter->init;
	int index;
	for (index = 0; index <= affine->count; index += 1)
	{
		int value = index < affine->count ? affine->terms[index] : initial;
		long long scale = index < affine->count ? affine->scales[index] : affine->coefficient;
		int narrow = function->insts[value].type != IRT_I64;
		if (counter->body[function->insts[value].block])
		{
			/* An address made inside the loop is made again here. */
			int copy = append_value(function, block, (IrOp)function->insts[value].op, IRT_I64, IR_NONE, IR_NONE,
			                        function->insts[value].imm);
			function->insts[copy].symbol = function->insts[value].symbol;
			value = copy;
		}
		if (narrow) value = append_value(function, block, IR_SEXT, IRT_I64, value, IR_NONE, 0);
		value = append_value(function, block, IR_MUL, IRT_I64, value,
		                     append_value(function, block, IR_CONST, IRT_I64, IR_NONE, IR_NONE, scale), 0);
		total = append_value(function, block, IR_ADD, IRT_I64, total, value, 0);
	}
	return total;
}

/* Finds the counter of a loop whose header branches on `test` and stays in
   the loop when it holds. Returns 0 for any other shape. */
static int make_counter(IrFunc* function, int header, int preheader, int latch, IrInst* branch, unsigned char* body,
                        Counter* counter)
{
	IrInst* test = &function->insts[branch->arg0];
	int phi = test->arg0;
	IrType type = (IrType)function->insts[phi].type;
	long long max = type == IRT_I64 ? 0x7fffffffffffffffLL : 0x7fffffffLL;
	IrInst* bound = &function->insts[test->arg1];
	IrInst* increment;
	int init = IR_NONE;
	int next = IR_NONE;
	int input;
	long long step;
	long long high;
	if (!body[branch->target0] || body[branch->target1]) return 0;
	if ((type != IRT_I32 && type != IRT_I64) || ir_arg_count(function, phi) != 2) return 0;
	for (input = 0; input < 2; input += 1)
	{
		if (ir_phi_pred(function, phi, input) == preheader) init = ir_arg(function, phi, input);
		if (ir_phi_pred(function, phi, input) == latch) next = ir_arg(function, phi, input);
	}
	if (init == IR_NONE || next == IR_NONE) return 0;
	increment = &function->insts[next];
	if (increment->op != IR_ADD) return 0;
	if (increment->arg0 == phi && function->insts[increment->arg1].op == IR_CONST)
		step = function->insts[increment->arg1].imm;
	else if (increment->arg1 == phi && function->insts[increment->arg0].op == IR_CONST)
		step = function->insts[increment->arg0].imm;
	else return 0;
	if (step <= 0 || step > 0x40000000LL) return 0;
	if (bound->op == IR_CONST) high = test->op == IR_SLT ? bound->imm - 1 : bound->imm;
	else if (test->op == IR_SLT) high = max - 1;
	else return 0;
	/* The increment after the last iteration must not wrap. */
	if (high > max - step) return 0;
	counter->phi = phi;
	counter->header = header;
	counter->preheader = preheader;
	counter->latch = latch;
	counter->init = init;
	counter->step = step;
	counter->low = function->insts[init].op == IR_CONST ? function->insts[init].imm : -max - 1;
	counter->high = high;
	counter->body = body;
	return 1;
}

/* Finds the counted loops: a header with one entry and one back edge, whose
   branch tests one of its phis against a bound. */
static int find_counters(IrFunc* function, Counter** out)
{
	Counter* counters = NULL;
	int count = 0;
	int capacity = 0;
	int order;
	for (order = 0; order < function->rpo.count; order += 1)
	{
		int header = function->rpo.data[order];
		IrBlock* info = &function->blocks[header];
		IrInst* branch;
		IrInst* test;
		int latch = IR_NONE;
		int preheader = IR_NONE;
		int edge;
		unsigned char* body;
		IntVec work;
		if (info->preds.count != 2 || info->instructions.count == 0) continue;
		for (edge = 0; edge < 2; edge += 1)
		{
			int pred = info->preds.data[edge];
			if (ir_dominates(function, header, pred)) latch = pred;
			else preheader = pred;
		}
		if (latch == IR_NONE || preheader == IR_NONE) continue;
		branch = &function->insts[info->instructions.data[info->instructions.count - 1]];
		if (branch->op != IR_BRANCH || branch->arg0 == IR_NONE) continue;
		test = &function->insts[branch->arg0];
		if ((test->op != IR_SLT && test->op != IR_SLE) || function->insts[test->arg0].op != IR_PHI ||
		    function->insts[test->arg0].block != header)
			continue;

		/* The natural loop of the back edge. */
		body = (unsigned char*)xcalloc((size_t)function->block_count, 1);
		intvec_init(&work);
		body[header] = 1;
		if (!body[latch])
		{
			body[latch] = 1;
			intvec_push(&work, latch);
		}
		while (work.count > 0)
		{
			int node = work.data[work.count - 1];
			work.count -= 1;
			for (edge = 0; edge < function->blocks[node].preds.count; edge += 1)
			{
				int pred = function->blocks[node].preds.data[edge];
				if (body[pred]) continue;
				body[pred] = 1;
				intvec_push(&work, pred);
			}
		}
		intvec_free(&work);

		if (count == capacity)
		{
			capacity = capacity != 0 ? capacity * 2 : 4;
			counters = (Counter*)xrealloc(counters, (size_t)capacity * sizeof(Counter));
		}
		if (make_counter(function, header, preheader, latch, branch, body, &counters[count])) count += 1;
		else free(body);
	}
	*out = counters;
	return count;
}

/* Each address that loads or stores in a counted loop's own blocks, and is an
   affine function of the counter, becomes a pointer phi of its own that
   advances by a constant on the back edge; addresses that differ only by a
   constant share one. The counter's sign extension, multiplication and
   scaled index leave the loop; the e-graph then folds the start values. Only
   a 64-bit target runs this (opt_defaults). */
static void reduce_strength(IrFunc* function)
{
	Counter* counters;
	int counter_count;
	int index;
	ir_analyze(function);
	counter_count = find_counters(function, &counters);
	for (index = 0; index < counter_count; index += 1)
	{
		Counter* counter = &counters[index];
		int depth = function->blocks[counter->header].loop_depth;
		int addresses[16];
		Affine shapes[16];
		int address_count = 0;
		int group_phi[16];
		int group_of[16];
		int groups = 0;
		int order;
		for (order = 0; order < function->rpo.count && address_count < 16; order += 1)
		{
			int block = function->rpo.data[order];
			IrBlock* info = &function->blocks[block];
			int cursor;
			if (!counter->body[block] || info->loop_depth != depth) continue;
			for (cursor = 0; cursor < info->instructions.count && address_count < 16; cursor += 1)
			{
				IrInst* inst = &function->insts[info->instructions.data[cursor]];
				int address = inst->arg0;
				int known;
				Affine affine;
				if ((inst->op != IR_LOAD && inst->op != IR_STORE) || address == IR_NONE) continue;
				if (function->insts[address].type != IRT_I64 || function->insts[address].block == IR_NONE ||
				    !counter->body[function->insts[address].block])
					continue;
				for (known = 0; known < address_count && addresses[known] != address; known += 1)
				{
				}
				if (known < address_count) continue;
				memset(&affine, 0, sizeof(affine));
				if (!decompose(function, counter, counters, counter_count, block, address, 1, 0, &affine, 0)) continue;
				if (affine.coefficient == 0) continue;
				addresses[address_count] = address;
				shapes[address_count] = affine;
				address_count += 1;
			}
		}

		for (order = 0; order < address_count; order += 1)
		{
			int group;
			for (group = 0; group < groups; group += 1)
			{
				if (same_shape(function, &shapes[group_of[group]], &shapes[order])) break;
			}
			if (group == groups)
			{
				int pairs[4];
				int start;
				int next;
				if (groups == 6) continue;
				start = affine_start(function, counter, &shapes[order]);
				group_of[groups] = order;
				pairs[0] = counter->preheader;
				pairs[1] = start;
				pairs[2] = counter->latch;
				pairs[3] = IR_NONE;
				group_phi[groups] = ir_emit_phi(function, counter->header, IRT_I64, pairs, 2);
				next = append_value(function, counter->latch, IR_ADD, IRT_I64, group_phi[groups],
				                    append_value(function, counter->latch, IR_CONST, IRT_I64, IR_NONE, IR_NONE,
				                                 (long long)((unsigned long long)shapes[order].coefficient *
				                                             (unsigned long long)counter->step)),
				                    0);
				ir_set_arg(function, group_phi[groups], 1, next);
				groups += 1;
			}
			{
				/* This address is the group's pointer plus a constant, made after the header's phis. */
				int pointer = group_phi[group];
				long long delta = (long long)((unsigned long long)shapes[order].constant -
				                              (unsigned long long)shapes[group_of[group]].constant);
				int replacement = pointer;
				int block;
				if (delta != 0)
				{
					IntVec* list = &function->blocks[counter->header].instructions;
					int position = 0;
					int offset = ir_make(function, IR_CONST, IRT_I64, IR_NONE, IR_NONE, IR_NONE);
					int moved;
					function->insts[offset].imm = delta;
					replacement = ir_make(function, IR_ADD, IRT_I64, pointer, offset, IR_NONE);
					while (position < list->count && function->insts[list->data[position]].op == IR_PHI) position += 1;
					intvec_push(list, 0);
					intvec_push(list, 0);
					for (moved = list->count - 1; moved >= position + 2; moved -= 1)
						list->data[moved] = list->data[moved - 2];
					list->data[position] = offset;
					list->data[position + 1] = replacement;
					function->insts[offset].block = counter->header;
					function->insts[replacement].block = counter->header;
				}
				for (block = 0; block < function->block_count; block += 1)
				{
					IrBlock* info = &function->blocks[block];
					int cursor;
					if (!counter->body[block]) continue;
					for (cursor = 0; cursor < info->instructions.count; cursor += 1)
					{
						int id = info->instructions.data[cursor];
						int argument;
						if (id == replacement || id == pointer) continue;
						for (argument = 0; argument < ir_arg_count(function, id); argument += 1)
						{
							if (ir_arg(function, id, argument) == addresses[order])
							{
								ir_set_arg(function, id, argument, replacement);
							}
						}
					}
				}
			}
		}
	}
	for (index = 0; index < counter_count; index += 1) free(counters[index].body);
	free(counters);
	ir_analyze(function);
}

/* --------------------------------------------------------------- unrolling */

/* A constant of `type`, sign extended from its own width as the e-graph keeps
   it. */
static long long wrap_constant(IrType type, unsigned long long value)
{
	int bits = ir_type_size(type) * 8;
	if (bits > 0 && bits < 64)
	{
		unsigned long long mask = (1ull << bits) - 1ull;
		value &= mask;
		if ((value & (1ull << (bits - 1))) != 0) value |= ~mask;
	}
	return (long long)value;
}

/* Copies `original` before the terminator of `block`, its operands renamed
   through `map`. A constant added to the sum of a value and a constant is
   added to that constant instead, so each copy's counter and pointers step
   straight from the header's phis. */
static int copy_renamed(IrFunc* function, int block, int original, const int* map)
{
	int copy = ir_make(function, (IrOp)function->insts[original].op, (IrType)function->insts[original].type, IR_NONE,
	                   IR_NONE, IR_NONE);
	int count;
	int argument;
	function->insts[copy] = function->insts[original];
	if (function->insts[copy].extra_count > 0)
	{
		int start = function->extra.count;
		int cursor;
		for (cursor = 0; cursor < function->insts[original].extra_count; cursor += 1)
		{
			intvec_push(&function->extra, function->extra.data[function->insts[original].extra_start + cursor]);
		}
		function->insts[copy].extra_start = start;
	}
	count = ir_arg_count(function, copy);
	for (argument = 0; argument < count; argument += 1)
	{
		int value = ir_arg(function, copy, argument);
		if (value != IR_NONE) ir_set_arg(function, copy, argument, map[value]);
	}
	if (function->insts[copy].op == IR_ADD)
	{
		int sum = function->insts[copy].arg0;
		int addend = function->insts[copy].arg1;
		if (function->insts[sum].op == IR_CONST)
		{
			sum = addend;
			addend = function->insts[copy].arg0;
		}
		if (function->insts[addend].op == IR_CONST && function->insts[sum].op == IR_ADD &&
		    function->insts[sum].type == function->insts[copy].type)
		{
			int base = function->insts[sum].arg0;
			int constant = function->insts[sum].arg1;
			if (function->insts[base].op == IR_CONST)
			{
				base = constant;
				constant = function->insts[sum].arg0;
			}
			if (function->insts[constant].op == IR_CONST)
			{
				IrType type = (IrType)function->insts[copy].type;
				long long total = wrap_constant(type, (unsigned long long)function->insts[constant].imm +
				                                          (unsigned long long)function->insts[addend].imm);
				int made = append_value(function, block, IR_CONST, type, IR_NONE, IR_NONE, total);
				function->insts[copy].arg0 = base;
				function->insts[copy].arg1 = made;
			}
		}
	}
	insert_before_terminator(function, block, copy);
	return copy;
}

/* A counted loop whose iteration is the header's test and then a chain of
   blocks, each the only successor of the one before, running back to the
   header, and whose trip count is a constant multiple of eight, four or two,
   runs that many iterations for each test. The chain's instructions move to
   its last block, the latch, which gains copies of the iteration, each taking
   the values the copy before it leaves for the header's phis; one block lets
   the scheduler interleave the copies. Only what depends on the phis, or
   touches memory, is copied; the rest is the same in every copy. `limit` caps
   the copied instructions. Only a 64-bit target runs this (opt_defaults). */
static void unroll_loops(IrFunc* function, int limit)
{
	Counter* counters;
	int counter_count;
	int index;
	IntVec iteration;
	IntVec phis;
	IntVec chain;
	IntVec merged;
	ir_analyze(function);
	/* Addresses the strength reduction replaced would otherwise be copied too. */
	ir_remove_dead_code(function);
	counter_count = find_counters(function, &counters);
	intvec_init(&iteration);
	intvec_init(&phis);
	intvec_init(&chain);
	intvec_init(&merged);
	for (index = 0; index < counter_count; index += 1)
	{
		Counter* counter = &counters[index];
		IntVec* header = &function->blocks[counter->header].instructions;
		int branch = header->data[header->count - 1];
		int bound = function->insts[function->insts[branch].arg0].arg1;
		int block = function->insts[branch].target0;
		int blocks = 1;
		int loop_blocks = 0;
		int size = 0;
		int shaped = block != counter->header;
		int factor;
		int copy;
		int cursor;
		int* map;
		int* next;
		unsigned char* variant;
		unsigned long long trips;
		if (function->insts[counter->init].op != IR_CONST || function->insts[bound].op != IR_CONST) continue;
		if (counter->high < counter->low) continue;
		trips = ((unsigned long long)counter->high - (unsigned long long)counter->low) /
		            (unsigned long long)counter->step +
		        1ull;

		intvec_clear(&iteration);
		intvec_clear(&phis);
		intvec_clear(&chain);
		for (cursor = 0; cursor < header->count - 1; cursor += 1)
		{
			int id = header->data[cursor];
			intvec_push(function->insts[id].op == IR_PHI ? &phis : &iteration, id);
		}
		while (shaped && block != counter->header)
		{
			IntVec* list = &function->blocks[block].instructions;
			int last;
			if (!counter->body[block] || function->blocks[block].preds.count != 1 || list->count == 0 ||
			    blocks > function->block_count)
			{
				shaped = 0;
				break;
			}
			last = list->data[list->count - 1];
			if (function->insts[last].op != IR_JUMP ||
			    (function->insts[last].target0 == counter->header && block != counter->latch))
			{
				shaped = 0;
				break;
			}
			for (cursor = 0; cursor < list->count - 1; cursor += 1)
			{
				if (function->insts[list->data[cursor]].op == IR_PHI) shaped = 0;
				intvec_push(&iteration, list->data[cursor]);
			}
			intvec_push(&chain, block);
			blocks += 1;
			block = function->insts[last].target0;
		}
		for (cursor = 0; cursor < function->block_count; cursor += 1) loop_blocks += counter->body[cursor];
		if (!shaped || loop_blocks != blocks) continue;

		/* What depends on the phis, or touches memory, differs between copies. */
		variant = (unsigned char*)xcalloc((size_t)function->inst_count, 1);
		for (cursor = 0; cursor < phis.count; cursor += 1) variant[phis.data[cursor]] = 1;
		for (cursor = 0; cursor < iteration.count; cursor += 1)
		{
			int id = iteration.data[cursor];
			int count = ir_arg_count(function, id);
			int argument;
			int depends = !ir_is_pure((IrOp)function->insts[id].op);
			for (argument = 0; argument < count; argument += 1)
			{
				int value = ir_arg(function, id, argument);
				if (value != IR_NONE && variant[value]) depends = 1;
			}
			variant[id] = (unsigned char)depends;
			size += depends;
		}
		for (factor = 8; factor > 1; factor /= 2)
		{
			if (trips % (unsigned long long)factor == 0 && size * factor <= limit) break;
		}
		if (factor < 2)
		{
			free(variant);
			continue;
		}

		/* The chain becomes its latch; the blocks before it keep their jumps. */
		intvec_clear(&merged);
		for (cursor = 0; cursor < chain.count; cursor += 1)
		{
			IntVec* list = &function->blocks[chain.data[cursor]].instructions;
			int moved;
			for (moved = 0; moved < list->count - 1; moved += 1)
			{
				intvec_push(&merged, list->data[moved]);
				function->insts[list->data[moved]].block = counter->latch;
			}
			if (chain.data[cursor] == counter->latch) intvec_push(&merged, list->data[list->count - 1]);
			else
			{
				list->data[0] = list->data[list->count - 1];
				list->count = 1;
			}
		}
		intvec_clear(&function->blocks[counter->latch].instructions);
		for (cursor = 0; cursor < merged.count; cursor += 1)
		{
			intvec_push(&function->blocks[counter->latch].instructions, merged.data[cursor]);
		}

		map = (int*)xmalloc(sizeof(int) * (size_t)function->inst_count);
		next = (int*)xmalloc(sizeof(int) * (size_t)(phis.count > 0 ? phis.count : 1));
		for (cursor = 0; cursor < function->inst_count; cursor += 1) map[cursor] = cursor;
		for (copy = 1; copy <= factor; copy += 1)
		{
			/* Each phi takes what the copy before leaves on the back edge; after
			   the last copy, the back edge itself does. */
			for (cursor = 0; cursor < phis.count; cursor += 1)
			{
				int phi = phis.data[cursor];
				int input;
				next[cursor] = phi;
				for (input = 0; input < ir_arg_count(function, phi); input += 1)
				{
					if (ir_phi_pred(function, phi, input) != counter->latch) continue;
					next[cursor] = map[ir_arg(function, phi, input)];
					if (copy == factor) ir_set_arg(function, phi, input, next[cursor]);
				}
			}
			if (copy == factor) break;
			for (cursor = 0; cursor < phis.count; cursor += 1) map[phis.data[cursor]] = next[cursor];
			for (cursor = 0; cursor < iteration.count; cursor += 1)
			{
				int id = iteration.data[cursor];
				if (variant[id]) map[id] = copy_renamed(function, counter->latch, id, map);
			}
		}
		free(next);
		free(map);
		free(variant);
	}
	intvec_free(&merged);
	intvec_free(&chain);
	intvec_free(&phis);
	intvec_free(&iteration);
	for (index = 0; index < counter_count; index += 1) free(counters[index].body);
	free(counters);
	ir_analyze(function);
}

/* ------------------------------------------------------------------ driver */

static int value_is_pure(IrFunc* function, int id)
{
	IrOp op = (IrOp)function->insts[id].op;
	if (op == IR_PHI || op == IR_ARG) return 0;
	return ir_is_pure(op) && function->insts[id].type != IRT_VOID;
}

/* Inserts every pure instruction into the e-graph, bottom up. */
static int import_value(Optimiser* opt, int id, int depth)
{
	IrFunc* function = opt->func;
	IrInst* inst;
	int children[3];
	int count;
	int index;

	if (id == IR_NONE) return EG_NO_CLASS;
	if (opt->class_of_value[id] != EG_NO_CLASS) return opt->class_of_value[id];
	if (depth > 4096) return EG_NO_CLASS;

	inst = &function->insts[id];
	if (!value_is_pure(function, id))
	{
		int class_id = egraph_add(&opt->graph, EOP_OPAQUE, (IrType)inst->type, NULL, 0, id, NULL);
		opt->class_of_value[id] = class_id;
		return class_id;
	}

	count = ir_arg_count(function, id);
	if (count > 3) count = 3;
	for (index = 0; index < count; index += 1)
	{
		int operand = ir_arg(function, id, index);
		children[index] = import_value(opt, operand, depth + 1);
		if (children[index] == EG_NO_CLASS)
		{
			int class_id = egraph_add(&opt->graph, EOP_OPAQUE, (IrType)inst->type, NULL, 0, id, NULL);
			opt->class_of_value[id] = class_id;
			return class_id;
		}
	}
	{
		int class_id = egraph_add(&opt->graph, inst->op, (IrType)inst->type, children, count, inst->imm, inst->symbol);
		opt->class_of_value[id] = class_id;
		return class_id;
	}
}

void opt_function(IrFunc* function, const OptOptions* options, OptStats* stats)
{
	Optimiser optimiser;
	Extraction extraction;
	Rebuilder rebuilder;
	Placement placement;
	IntVec* use_blocks;
	int use_block_count;
	IrSnapshot snapshot;
	int rolled_back = 0;
	int index;
	int original_count;

	if (options->level <= 0) return;
	ir_analyze(function);
	if (function->rpo.count == 0) return;
	snapshot_take(function, &snapshot);

	if (stats != NULL)
	{
		stats->functions += 1;
		stats->cost_before += opt_function_cost(function);
		for (index = 0; index < function->rpo.count; index += 1)
		{
			stats->instructions_before += function->blocks[function->rpo.data[index]].instructions.count;
		}
	}
	/* Before the e-graph, which then simplifies and places what they add. */
	if (options->reduce_strength) reduce_strength(function);
	if (options->unroll_limit > 0) unroll_loops(function, options->unroll_limit);
	original_count = function->inst_count;

	memset(&optimiser, 0, sizeof(optimiser));
	optimiser.func = function;
	optimiser.options = options;
	egraph_init(&optimiser.graph, options->max_nodes);
	optimiser.class_of_value = (int*)xmalloc(sizeof(int) * (size_t)original_count);
	for (index = 0; index < original_count; index += 1) optimiser.class_of_value[index] = EG_NO_CLASS;

	/* Import the operands of everything that stays pinned. */
	for (index = 0; index < function->rpo.count; index += 1)
	{
		int block = function->rpo.data[index];
		int cursor;
		for (cursor = 0; cursor < function->blocks[block].instructions.count; cursor += 1)
		{
			int id = function->blocks[block].instructions.data[cursor];
			int count = ir_arg_count(function, id);
			int argument;
			if (value_is_pure(function, id))
			{
				import_value(&optimiser, id, 0);
				continue;
			}
			for (argument = 0; argument < count; argument += 1)
			{
				import_value(&optimiser, ir_arg(function, id, argument), 0);
			}
		}
	}
	egraph_rebuild(&optimiser.graph);
	/* Associativity and commutativity alone give a sum of n terms every order
	   of its terms, so a function's e-graph may grow only in proportion to
	   what it starts with; the rewrites that pay are found in the early
	   rounds. */
	{
		long long budget = (long long)optimiser.graph.node_count * options->node_growth + 4096;
		if (options->node_growth > 0 && budget < optimiser.graph.node_limit) optimiser.graph.node_limit = (int)budget;
	}

	{
		int saturated = 0;
		int iterations = saturate(&optimiser, &saturated);
		if (stats != NULL)
		{
			stats->iterations += iterations;
			stats->saturated += saturated;
			stats->egraph_nodes += optimiser.graph.node_count;
			stats->egraph_classes += egraph_class_count(&optimiser.graph);
		}
	}

	extract_best(&optimiser, &extraction);

	/* Rebuild the chosen expressions. */
	memset(&rebuilder, 0, sizeof(rebuilder));
	rebuilder.opt = &optimiser;
	rebuilder.func = function;
	rebuilder.extraction = &extraction;
	rebuilder.materialised = (int*)xmalloc(sizeof(int) *
	                                       (size_t)(optimiser.graph.class_count > 0 ? optimiser.graph.class_count : 1));
	for (index = 0; index < optimiser.graph.class_count; index += 1) rebuilder.materialised[index] = IR_NONE;
	intvec_init(&rebuilder.created);

	/* Pinned instructions keep their operands, but each operand is replaced by
	   the cheapest equivalent expression. */
	for (index = 0; index < function->rpo.count; index += 1)
	{
		int block = function->rpo.data[index];
		int cursor;
		for (cursor = 0; cursor < function->blocks[block].instructions.count; cursor += 1)
		{
			int id = function->blocks[block].instructions.data[cursor];
			int count;
			int argument;
			if (value_is_pure(function, id)) continue;
			count = ir_arg_count(function, id);
			for (argument = 0; argument < count; argument += 1)
			{
				int operand = ir_arg(function, id, argument);
				int replacement;
				if (operand == IR_NONE || operand >= original_count) continue;
				if (optimiser.class_of_value[operand] == EG_NO_CLASS) continue;
				replacement = materialise(&rebuilder, optimiser.class_of_value[operand]);
				if (replacement != IR_NONE) ir_set_arg(function, id, argument, replacement);
			}
		}
	}

	/* Place the new instructions. */
	placement.block_of = (int*)xmalloc(sizeof(int) * (size_t)function->inst_count);
	placement.pinned = (unsigned char*)xcalloc((size_t)function->inst_count, 1);
	for (index = 0; index < function->inst_count; index += 1) placement.block_of[index] = IR_NONE;
	for (index = 0; index < function->rpo.count; index += 1)
	{
		int block = function->rpo.data[index];
		int cursor;
		for (cursor = 0; cursor < function->blocks[block].instructions.count; cursor += 1)
		{
			int id = function->blocks[block].instructions.data[cursor];
			placement.block_of[id] = block;
			placement.pinned[id] = 1;
		}
	}

	use_block_count = function->inst_count;
	use_blocks = (IntVec*)xcalloc((size_t)use_block_count, sizeof(IntVec));
	for (index = 0; index < use_block_count; index += 1) intvec_init(&use_blocks[index]);
	for (index = 0; index < function->rpo.count; index += 1)
	{
		int block = function->rpo.data[index];
		int cursor;
		for (cursor = 0; cursor < function->blocks[block].instructions.count; cursor += 1)
		{
			int id = function->blocks[block].instructions.data[cursor];
			int count = ir_arg_count(function, id);
			int argument;
			for (argument = 0; argument < count; argument += 1)
			{
				int operand = ir_arg(function, id, argument);
				int use_block = block;
				if (operand == IR_NONE) continue;
				if (function->insts[id].op == IR_PHI) use_block = ir_phi_pred(function, id, argument);
				if (use_block < 0 || use_block >= function->block_count) use_block = block;
				intvec_push_unique(&use_blocks[operand], use_block);
			}
		}
	}
	/* New instructions used only by other new instructions inherit their blocks,
	   so placement runs from the roots down. The earliest legal block is
	   computed first, bottom up, so nothing is hoisted above its operands. */
	{
		int* earliest_of = (int*)xmalloc(sizeof(int) * (size_t)function->inst_count);
		for (index = 0; index < function->inst_count; index += 1)
		{
			earliest_of[index] = placement.pinned[index] ? placement.block_of[index] : IR_NONE;
		}
		for (index = 0; index < rebuilder.created.count; index += 1)
		{
			int id = rebuilder.created.data[index];
			earliest_of[id] = compute_earliest(function, earliest_of, id);
		}
		for (index = rebuilder.created.count - 1; index >= 0; index -= 1)
		{
			int id = rebuilder.created.data[index];
			int latest = compute_latest(function, &placement, id, &use_blocks[id]);
			int earliest = earliest_of[id];
			int chosen;
			int count;
			int argument;
			if (latest == IR_NONE)
			{
				placement.block_of[id] = earliest;
				continue;
			}
			chosen = ir_dominates(function, earliest, latest) ? pick_block(function, earliest, latest) : earliest;
			placement.block_of[id] = chosen;
			count = ir_arg_count(function, id);
			for (argument = 0; argument < count; argument += 1)
			{
				int operand = ir_arg(function, id, argument);
				if (operand == IR_NONE) continue;
				intvec_push_unique(&use_blocks[operand], chosen);
			}
		}
		free(earliest_of);
	}

	/* Emit the new instructions into their blocks, each one just before the
	   first pinned consumer, so dependencies stay in order, or earlier where
	   the scheduler finds that frees a register. Anything still unplaced at the
	   end of a block is flushed before the terminator. */
	{
		Scheduler scheduler;
		IntVec rebuilt;
		IntVec pending;
		intvec_init(&rebuilt);
		intvec_init(&pending);
		schedule_init(&scheduler, function, &placement, &rebuilt);
		for (index = 0; index < function->rpo.count; index += 1)
		{
			int block = function->rpo.data[index];
			int cursor;
			int pinned_count = function->blocks[block].instructions.count;
			intvec_clear(&rebuilt);
			intvec_clear(&scheduler.ready);
			scheduler.block = block;
			for (cursor = 0; cursor < pinned_count; cursor += 1)
			{
				int id = function->blocks[block].instructions.data[cursor];
				int count = ir_arg_count(function, id);
				int argument;
				/* Nothing goes in between the phis, or after the terminator. */
				int early = function->insts[id].op != IR_PHI;
				intvec_clear(&pending);
				if (cursor == pinned_count - 1)
				{
					/* Before the terminator, flush anything assigned here whose
					   only consumers live in other blocks. */
					int leftover;
					for (leftover = 0; leftover < rebuilder.created.count; leftover += 1)
					{
						int candidate = rebuilder.created.data[leftover];
						if (scheduler.emitted[candidate] || placement.block_of[candidate] != block) continue;
						intvec_push(&pending, candidate);
					}
				}
				for (argument = count - 1; argument >= 0; argument -= 1)
				{
					int operand = ir_arg(function, id, argument);
					if (operand != IR_NONE) intvec_push(&pending, operand);
				}
				while (pending.count > 0)
				{
					int operand = pending.data[pending.count - 1];
					int ready = 1;
					int inner;
					int inner_count;
					if (scheduler.emitted[operand] || placement.block_of[operand] != block)
					{
						pending.count -= 1;
						continue;
					}
					inner_count = ir_arg_count(function, operand);
					for (inner = 0; inner < inner_count; inner += 1)
					{
						int nested = ir_arg(function, operand, inner);
						if (nested == IR_NONE) continue;
						if (scheduler.emitted[nested] || placement.block_of[nested] != block) continue;
						intvec_push(&pending, nested);
						ready = 0;
					}
					if (!ready) continue;
					pending.count -= 1;
					schedule_emit(&scheduler, operand);
					if (early) schedule_drain(&scheduler);
				}
				schedule_emit(&scheduler, id);
				if (early && cursor != pinned_count - 1) schedule_drain(&scheduler);
			}
			intvec_clear(&function->blocks[block].instructions);
			for (cursor = 0; cursor < rebuilt.count; cursor += 1)
			{
				intvec_push(&function->blocks[block].instructions, rebuilt.data[cursor]);
			}
		}
		schedule_free(&scheduler);
		intvec_free(&rebuilt);
		intvec_free(&pending);
	}

	ir_analyze(function);
	if (!verify_ssa_dominance(function))
	{
		/* Extraction produced a form that cannot be scheduled legally; keep the
		   original function rather than emitting wrong code. */
		snapshot_restore(function, &snapshot);
		rolled_back = 1;
	}
	else
	{
		ir_remove_dead_code(function);
		ir_analyze(function);
	}

	if (stats != NULL)
	{
		stats->cost_after += opt_function_cost(function);
		for (index = 0; index < function->rpo.count; index += 1)
		{
			stats->instructions_after += function->blocks[function->rpo.data[index]].instructions.count;
		}
	}

	/* A rollback shrinks the function back, so the count is the one the
	   vectors were made for. */
	for (index = 0; index < use_block_count; index += 1) intvec_free(&use_blocks[index]);
	free(use_blocks);
	free(placement.block_of);
	free(placement.pinned);
	intvec_free(&rebuilder.created);
	free(rebuilder.materialised);
	free(extraction.class_cost);
	free(extraction.class_node);
	free(extraction.class_phi_depth);
	free(extraction.class_phi_latency);
	free(optimiser.class_of_value);
	egraph_free(&optimiser.graph);
	snapshot_free(&snapshot);
	(void)rolled_back;
}

/* ---------------------------------------------------------------- inlining */

/* A call to a small function defined in the same unit is replaced by a copy
   of the callee's body before the caller is optimised, so the copy is
   optimised for the caller's arguments: rotate_left(v, 7) becomes two shifts
   by constants. The callee keeps its own definition. */

static IrFunc* defined_function(IrModule* module, const char* name)
{
	IrFunc* function;
	for (function = module->functions; function != NULL; function = function->next)
	{
		if (function->entry != IR_NONE && strcmp(function->name, name) == 0) return function;
	}
	return NULL;
}

/* The instructions in a callee's reachable blocks, or -1 when it cannot be
   inlined: it is variadic, calls itself, loops back to its entry, never
   returns, or returns nothing where it promises a value. */
static int inline_size(IrFunc* callee)
{
	int size = 0;
	int returns = 0;
	int index;
	if (callee->is_variadic || callee->entry == IR_NONE) return -1;
	ir_analyze(callee);
	if (callee->blocks[callee->entry].preds.count != 0) return -1;
	for (index = 0; index < callee->rpo.count; index += 1)
	{
		IrBlock* block = &callee->blocks[callee->rpo.data[index]];
		int cursor;
		for (cursor = 0; cursor < block->instructions.count; cursor += 1)
		{
			IrInst* inst = &callee->insts[block->instructions.data[cursor]];
			size += 1;
			if (inst->op == IR_ARGS_ADDR) return -1;
			if (inst->op == IR_CALL && inst->symbol != NULL && strcmp(inst->symbol, callee->name) == 0) return -1;
			if (inst->op == IR_RETURN)
			{
				if (callee->return_type != IRT_VOID && inst->arg0 == IR_NONE) return -1;
				returns += 1;
			}
		}
	}
	return returns > 0 ? size : -1;
}

/* A direct, non-variadic call whose arguments and result have exactly the
   callee's types. */
static int call_matches(IrFunc* caller, int call, IrFunc* callee)
{
	IrInst* inst = &caller->insts[call];
	int index;
	if (inst->arg0 != IR_NONE || (inst->flags & (IR_FLAG_VARIADIC_CALL | IR_FLAG_NORETURN)) != 0) return 0;
	if (inst->extra_count != callee->param_count) return 0;
	if (inst->type != IRT_VOID && inst->type != callee->return_type) return 0;
	for (index = 0; index < inst->extra_count; index += 1)
	{
		int argument = caller->extra.data[inst->extra_start + index];
		if (argument == IR_NONE || caller->insts[argument].type != callee->param_types[index]) return 0;
	}
	return 1;
}

/* Renames `old_block` to `block` in the phis of the blocks `block` ends by
   going to. */
static void retarget_phis(IrFunc* function, int block, int old_block)
{
	IrBlock* info = &function->blocks[block];
	IrInst* last;
	int targets[2];
	int target;
	if (info->instructions.count == 0) return;
	last = &function->insts[info->instructions.data[info->instructions.count - 1]];
	targets[0] = last->op == IR_JUMP || last->op == IR_BRANCH ? last->target0 : IR_NONE;
	targets[1] = last->op == IR_BRANCH && last->target1 != last->target0 ? last->target1 : IR_NONE;
	for (target = 0; target < 2; target += 1)
	{
		IrBlock* successor;
		int cursor;
		if (targets[target] == IR_NONE) continue;
		successor = &function->blocks[targets[target]];
		for (cursor = 0; cursor < successor->instructions.count; cursor += 1)
		{
			int phi = successor->instructions.data[cursor];
			int input;
			if (function->insts[phi].op != IR_PHI) break;
			for (input = 0; input < ir_arg_count(function, phi); input += 1)
			{
				if (ir_phi_pred(function, phi, input) == old_block) ir_phi_set_pred(function, phi, input, block);
			}
		}
	}
}

static int mapped(const int* map, int value)
{
	return value == IR_NONE ? IR_NONE : map[value];
}

/* Splits the call's block after the call, copies the callee's reachable
   blocks between the two halves, turns each return into a jump to the second
   half, and replaces the call's result by the returned value - a phi when
   there are several returns. The callee must be analysed (inline_size). */
static void inline_call(IrFunc* caller, int call, IrFunc* callee)
{
	int block = caller->insts[call].block;
	int join = ir_block_new(caller, "inline.join");
	int arguments = caller->insts[call].extra_start;
	IrType result_type = (IrType)caller->insts[call].type;
	int* value_map = (int*)xmalloc(sizeof(int) * (size_t)(callee->inst_count > 0 ? callee->inst_count : 1));
	int* block_map = (int*)xmalloc(sizeof(int) * (size_t)(callee->block_count > 0 ? callee->block_count : 1));
	int* slot_map = (int*)xmalloc(sizeof(int) * (size_t)(callee->slot_count > 0 ? callee->slot_count : 1));
	IntVec copied;  /* (copy, original) pairs */
	IntVec returns; /* (copied block, returned callee value) pairs */
	int index;

	intvec_init(&copied);
	intvec_init(&returns);
	for (index = 0; index < callee->inst_count; index += 1) value_map[index] = IR_NONE;
	for (index = 0; index < callee->block_count; index += 1) block_map[index] = IR_NONE;
	for (index = 0; index < callee->slot_count; index += 1)
	{
		IrSlot* slot = &callee->slots[index];
		slot_map[index] = ir_slot_new(caller, slot->size, slot->align, slot->name);
	}

	/* What follows the call moves to `join`, where the copied returns meet. */
	{
		IntVec* list = &caller->blocks[block].instructions;
		int position = 0;
		while (position < list->count && list->data[position] != call) position += 1;
		for (index = position + 1; index < list->count; index += 1) ir_attach(caller, join, list->data[index]);
		list->count = position;
		retarget_phis(caller, join, block);
	}

	for (index = 0; index < callee->rpo.count; index += 1)
	{
		int source = callee->rpo.data[index];
		block_map[source] = ir_block_new(caller, callee->blocks[source].label);
	}
	for (index = 0; index < callee->rpo.count; index += 1)
	{
		int source = callee->rpo.data[index];
		IrBlock* from = &callee->blocks[source];
		int cursor;
		for (cursor = 0; cursor < from->instructions.count; cursor += 1)
		{
			int id = from->instructions.data[cursor];
			IrInst* inst = &callee->insts[id];
			int copy;
			if (inst->op == IR_ARG)
			{
				value_map[id] = caller->extra.data[arguments + (int)inst->imm];
				continue;
			}
			if (inst->op == IR_RETURN)
			{
				ir_emit_jump(caller, block_map[source], join);
				intvec_push(&returns, block_map[source]);
				intvec_push(&returns, inst->arg0);
				continue;
			}
			copy = ir_make(caller, (IrOp)inst->op, (IrType)inst->type, IR_NONE, IR_NONE, IR_NONE);
			caller->insts[copy] = *inst;
			caller->insts[copy].extra_start = 0;
			caller->insts[copy].extra_count = 0;
			ir_attach(caller, block_map[source], copy);
			value_map[id] = copy;
			intvec_push(&copied, copy);
			intvec_push(&copied, id);
		}
	}

	/* Every copy exists, so operands, targets and slots can be renamed. */
	for (index = 0; index < copied.count; index += 2)
	{
		IrInst* original = &callee->insts[copied.data[index + 1]];
		IrInst* inst = &caller->insts[copied.data[index]];
		int start = caller->extra.count;
		int cursor;
		inst->arg0 = mapped(value_map, original->arg0);
		inst->arg1 = mapped(value_map, original->arg1);
		inst->arg2 = mapped(value_map, original->arg2);
		inst->target0 = mapped(block_map, original->target0);
		inst->target1 = mapped(block_map, original->target1);
		if (original->op == IR_FRAME_ADDR) inst->imm = slot_map[(int)original->imm];
		for (cursor = 0; cursor < original->extra_count; cursor += original->op == IR_PHI ? 2 : 1)
		{
			int value = callee->extra.data[original->extra_start + cursor];
			if (original->op == IR_PHI)
			{
				/* An input from an unreachable predecessor has no copy. */
				if (mapped(block_map, value) == IR_NONE) continue;
				intvec_push(&caller->extra, block_map[value]);
				value = callee->extra.data[original->extra_start + cursor + 1];
			}
			intvec_push(&caller->extra, mapped(value_map, value));
		}
		inst = &caller->insts[copied.data[index]];
		inst->extra_start = start;
		inst->extra_count = caller->extra.count - start;
	}

	ir_emit_jump(caller, block, block_map[callee->entry]);
	caller->insts[call].flags |= IR_FLAG_DEAD;
	caller->insts[call].block = IR_NONE;

	if (result_type != IRT_VOID)
	{
		int result;
		int other;
		if (returns.count == 2)
		{
			result = mapped(value_map, returns.data[1]);
		}
		else
		{
			for (index = 1; index < returns.count; index += 2)
				returns.data[index] = mapped(value_map, returns.data[index]);
			result = ir_emit_phi(caller, join, result_type, returns.data, returns.count / 2);
		}
		for (other = 0; other < caller->block_count; other += 1)
		{
			IrBlock* info = &caller->blocks[other];
			int cursor;
			for (cursor = 0; cursor < info->instructions.count; cursor += 1)
			{
				int id = info->instructions.data[cursor];
				int argument;
				for (argument = 0; argument < ir_arg_count(caller, id); argument += 1)
				{
					if (ir_arg(caller, id, argument) == call) ir_set_arg(caller, id, argument, result);
				}
			}
		}
	}

	intvec_free(&returns);
	intvec_free(&copied);
	free(slot_map);
	free(block_map);
	free(value_map);
}

/* Inlines, in each function, the calls to small functions of the module. The
   bodies copied are the callees' own, unoptimised; each caller grows at most
   fourfold. */
static void inline_module(IrModule* module, const OptOptions* options)
{
	IrFunc* caller;
	for (caller = module->functions; caller != NULL; caller = caller->next)
	{
		IntVec calls;
		int limit;
		int index;
		int inlined = 0;
		if (caller->entry == IR_NONE) continue;
		ir_analyze(caller);
		intvec_init(&calls);
		for (index = 0; index < caller->rpo.count; index += 1)
		{
			IrBlock* block = &caller->blocks[caller->rpo.data[index]];
			int cursor;
			for (cursor = 0; cursor < block->instructions.count; cursor += 1)
			{
				int id = block->instructions.data[cursor];
				if (caller->insts[id].op == IR_CALL && caller->insts[id].symbol != NULL) intvec_push(&calls, id);
			}
		}
		limit = caller->inst_count * 4 + 64;
		for (index = 0; index < calls.count; index += 1)
		{
			int call = calls.data[index];
			IrFunc* callee = defined_function(module, caller->insts[call].symbol);
			int size;
			if (callee == NULL || callee == caller) continue;
			size = inline_size(callee);
			if (size < 0 || size > options->inline_limit || !call_matches(caller, call, callee)) continue;
			if (caller->inst_count + size > limit) break;
			inline_call(caller, call, callee);
			inlined = 1;
		}
		intvec_free(&calls);
		if (!inlined) continue;

		/* The caller now makes only the calls that are left, and its callees'. */
		ir_analyze(caller);
		caller->calls_others = 0;
		caller->max_call_args = 0;
		for (index = 0; index < caller->rpo.count; index += 1)
		{
			IrBlock* block = &caller->blocks[caller->rpo.data[index]];
			int cursor;
			for (cursor = 0; cursor < block->instructions.count; cursor += 1)
			{
				IrInst* inst = &caller->insts[block->instructions.data[cursor]];
				if (inst->op != IR_CALL) continue;
				caller->calls_others = 1;
				if (inst->extra_count > caller->max_call_args) caller->max_call_args = inst->extra_count;
			}
		}
	}
}

void opt_module(IrModule* module, const OptOptions* options, OptStats* stats)
{
	IrFunc* function;
	if (options->level > 0 && options->inline_limit > 0) inline_module(module, options);
	for (function = module->functions; function != NULL; function = function->next)
	{
		opt_function(function, options, stats);
	}
}
