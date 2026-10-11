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
   (docs/optimisation.md). */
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
	/* x64 moves small blocks in a few SSE instructions. */
	options->expand_blocks = level >= 1 && target_kind() == TARGET_WIN64;
	/* Jump threading lets the tests of && and || branch straight to where they
	   lead. */
	options->thread_jumps = level >= 1 && target_kind() == TARGET_WIN64;
	/* If-conversion turns short-circuit branches into IR_SELECT for x64 cmov
	   and loop vectorisation; 8086/386 DOS has no cmov and expands IR_SELECT
	   back into branches with extra spills. */
	options->if_convert = level >= 1 && target_kind() == TARGET_WIN64;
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
	case IR_FRAME_ADDR:
	case IR_ARGS_ADDR: return 1;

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
	case IR_MUL: return type == IRT_V4I32 ? 7 : 3;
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
	case IR_VZERO: return 1;
	case IR_VSPLAT: return 2;
	case IR_VSHL_IMM:
	case IR_VSHR_IMM:
	case IR_VSAR_IMM: return 1;
	case IR_VSMAX:
	case IR_VSMIN: return 5;
	case IR_VHADD:
	case IR_VHAND:
	case IR_VHOR:
	case IR_VHXOR: return 5;
	case IR_VHMAX:
	case IR_VHMIN: return 10;
	case IR_LOAD: return 5;
	case IR_STORE: return 2;
	case IR_CALL: return 20;
	case IR_MEMCPY:
	case IR_MEMSET:
	case IR_INTRIN: return 20;
	case IR_VEC: return 3;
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

/* Collects up to `limit` distinct canonical nodes of `op` in `class_id`. */
static int collect_class_nodes(EGraph* graph, int class_id, unsigned short op, int* out, int limit)
{
	int root = egraph_find(graph, class_id);
	int count = 0;
	int index;
	if (root < 0) return 0;
	for (index = 0; index < graph->classes[root].nodes.count && count < limit; index += 1)
	{
		int node_id = graph->classes[root].nodes.data[index];
		if (graph->node_op[node_id] == op) out[count++] = node_id;
	}
	return count;
}

static unsigned long long mask_to_bits(long long value, int bits)
{
	unsigned long long mask = bits >= 64 ? ~0ull : ((1ull << bits) - 1ull);
	return (unsigned long long)value & mask;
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
	if (ir_type_is_vector(type)) return;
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
		/* (x + c1) + c2 -> x + (c1 + c2), matching any ADD in `a` in either order. */
		if (has_b)
		{
			int adds[24];
			int add_count = collect_class_nodes(graph, a, IR_ADD, adds, 24);
			int index;
			for (index = 0; index < add_count; index += 1)
			{
				int x = egraph_find(graph, graph->nodes[adds[index]].children[0]);
				int y = egraph_find(graph, graph->nodes[adds[index]].children[1]);
				long long inner_constant;
				if (is_constant(opt, y, &inner_constant))
				{
					egraph_union(graph, owner,
					             add_node(opt, IR_ADD, type, x,
					                      add_constant(opt, type,
					                                   (long long)((unsigned long long)inner_constant +
					                                               (unsigned long long)constant_b))));
				}
				else if (is_constant(opt, x, &inner_constant))
				{
					egraph_union(graph, owner,
					             add_node(opt, IR_ADD, type, y,
					                      add_constant(opt, type,
					                                   (long long)((unsigned long long)inner_constant +
					                                               (unsigned long long)constant_b))));
				}
			}
		}
		/* x + (-y) -> x - y */
		{
			int negs[8];
			int neg_count = collect_class_nodes(graph, b, IR_NEG, negs, 8);
			int index;
			for (index = 0; index < neg_count; index += 1)
			{
				egraph_union(graph, owner,
				             add_node(opt, IR_SUB, type, a, egraph_find(graph, graph->nodes[negs[index]].children[0])));
			}
		}
		/* (a * x) + (b * x) -> (a + b) * x and (x * c) + x -> x * (c + 1) */
		{
			int left_muls[16];
			int right_muls[16];
			int left_count = collect_class_nodes(graph, a, IR_MUL, left_muls, 16);
			int right_count = collect_class_nodes(graph, b, IR_MUL, right_muls, 16);
			int li;
			int ri;
			for (li = 0; li < left_count; li += 1)
			{
				int la = egraph_find(graph, graph->nodes[left_muls[li]].children[0]);
				int lb = egraph_find(graph, graph->nodes[left_muls[li]].children[1]);
				long long factor;
				for (ri = 0; ri < right_count; ri += 1)
				{
					int ra = egraph_find(graph, graph->nodes[right_muls[ri]].children[0]);
					int rb = egraph_find(graph, graph->nodes[right_muls[ri]].children[1]);
					if (la == ra)
					{
						egraph_union(graph, owner,
						             add_node(opt, IR_MUL, type, la, add_node(opt, IR_ADD, type, lb, rb)));
					}
					if (la == rb)
					{
						egraph_union(graph, owner,
						             add_node(opt, IR_MUL, type, la, add_node(opt, IR_ADD, type, lb, ra)));
					}
					if (lb == ra)
					{
						egraph_union(graph, owner,
						             add_node(opt, IR_MUL, type, lb, add_node(opt, IR_ADD, type, la, rb)));
					}
					if (lb == rb)
					{
						egraph_union(graph, owner,
						             add_node(opt, IR_MUL, type, lb, add_node(opt, IR_ADD, type, la, ra)));
					}
				}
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
		/* Associativity: (x + y) + z -> x + (y + z). Match the first few ADDs
		   and any ADD carrying a constant or product so folding and factoring
		   see reassociated groupings without combinatorial blowup. */
		{
			int adds[16];
			int add_count = collect_class_nodes(graph, a, IR_ADD, adds, 16);
			int emitted = 0;
			int index;
			for (index = 0; index < add_count; index += 1)
			{
				int x = egraph_find(graph, graph->nodes[adds[index]].children[0]);
				int y = egraph_find(graph, graph->nodes[adds[index]].children[1]);
				int interesting = is_constant(opt, y, NULL) || has_b || y == b ||
				                  egraph_find_node(graph, y, IR_MUL) >= 0;
				if (!interesting && emitted >= 3) continue;
				egraph_union(graph, owner, add_node(opt, IR_ADD, type, x, add_node(opt, IR_ADD, type, y, b)));
				emitted += 1;
				if (emitted >= 8) break;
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
			int adds[16];
			int add_count = collect_class_nodes(graph, a, IR_ADD, adds, 16);
			int index;
			for (index = 0; index < add_count; index += 1)
			{
				int x = egraph_find(graph, graph->nodes[adds[index]].children[0]);
				int y = egraph_find(graph, graph->nodes[adds[index]].children[1]);
				if (y == b) egraph_union(graph, owner, x);
				if (x == b) egraph_union(graph, owner, y);
			}
		}
		/* (x * c) - x -> x * (c - 1) */
		{
			int muls[16];
			int mul_count = collect_class_nodes(graph, a, IR_MUL, muls, 16);
			int index;
			for (index = 0; index < mul_count; index += 1)
			{
				int x = egraph_find(graph, graph->nodes[muls[index]].children[0]);
				int y = egraph_find(graph, graph->nodes[muls[index]].children[1]);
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
			unsigned long long unsigned_b = mask_to_bits(constant_b, bits);
			int shift = power_of_two_log(unsigned_b);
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
			int muls[16];
			int mul_count = collect_class_nodes(graph, a, IR_MUL, muls, 16);
			int index;
			for (index = 0; index < mul_count; index += 1)
			{
				int x = egraph_find(graph, graph->nodes[muls[index]].children[0]);
				int y = egraph_find(graph, graph->nodes[muls[index]].children[1]);
				long long inner_constant;
				if (is_constant(opt, y, &inner_constant))
				{
					egraph_union(graph, owner,
					             add_node(opt, IR_MUL, type, x,
					                      add_constant(opt, type,
					                                   (long long)((unsigned long long)inner_constant *
					                                               (unsigned long long)constant_b))));
				}
				else if (is_constant(opt, x, &inner_constant))
				{
					egraph_union(graph, owner,
					             add_node(opt, IR_MUL, type, y,
					                      add_constant(opt, type,
					                                   (long long)((unsigned long long)inner_constant *
					                                               (unsigned long long)constant_b))));
				}
			}
		}
		/* x * (y + z) -> x*y + x*z */
		{
			int adds[4];
			int add_count = collect_class_nodes(graph, b, IR_ADD, adds, 4);
			int index;
			for (index = 0; index < add_count; index += 1)
			{
				int y = egraph_find(graph, graph->nodes[adds[index]].children[0]);
				int z = egraph_find(graph, graph->nodes[adds[index]].children[1]);
				if (index >= 2 && !has_a && !is_constant(opt, y, NULL) && !is_constant(opt, z, NULL)) continue;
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
			int shift = power_of_two_log(mask_to_bits(constant_b, bits));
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
		/* A divisor of -1 never reaches here: it traps on INT_MIN, so its
		   division enters the e-graph opaque. */
		if (has_b && constant_b == 1) egraph_union(graph, owner, a);
		if (has_b && type == IRT_I32 && opt->options->divide_by_multiplying)
		{
			egraph_union(graph, owner, constant_quotient(opt, a, constant_b, 1));
		}
		break;

	case IR_UREM:
	case IR_SREM:
		if (has_b && node.op == IR_UREM)
		{
			unsigned long long unsigned_b = mask_to_bits(constant_b, bits);
			int shift = power_of_two_log(unsigned_b);
			if (shift > 0 && shift < bits)
			{
				egraph_union(graph, owner,
				             add_node(opt, IR_AND, type, a, add_constant(opt, type, (long long)(unsigned_b - 1ull))));
			}
			if (unsigned_b == 1ull) egraph_union(graph, owner, add_constant(opt, type, 0));
		}
		if (has_b && node.op == IR_SREM && constant_b == 1)
		{
			egraph_union(graph, owner, add_constant(opt, type, 0));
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
			int ors[16];
			int or_count = collect_class_nodes(graph, a, IR_OR, ors, 16);
			int index;
			for (index = 0; index < or_count; index += 1)
			{
				int x = egraph_find(graph, graph->nodes[ors[index]].children[0]);
				int y = egraph_find(graph, graph->nodes[ors[index]].children[1]);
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
			int left_ands[16];
			int right_ands[16];
			int left_count = collect_class_nodes(graph, a, IR_AND, left_ands, 16);
			int right_count = collect_class_nodes(graph, b, IR_AND, right_ands, 16);
			int li;
			int ri;
			for (li = 0; li < left_count; li += 1)
			{
				int la = egraph_find(graph, graph->nodes[left_ands[li]].children[0]);
				int lb = egraph_find(graph, graph->nodes[left_ands[li]].children[1]);
				for (ri = 0; ri < right_count; ri += 1)
				{
					int ra = egraph_find(graph, graph->nodes[right_ands[ri]].children[0]);
					int rb = egraph_find(graph, graph->nodes[right_ands[ri]].children[1]);
					if (la == ra)
					{
						egraph_union(graph, owner, add_node(opt, IR_AND, type, la, add_node(opt, IR_OR, type, lb, rb)));
					}
					if (la == rb)
					{
						egraph_union(graph, owner, add_node(opt, IR_AND, type, la, add_node(opt, IR_OR, type, lb, ra)));
					}
					if (lb == ra)
					{
						egraph_union(graph, owner, add_node(opt, IR_AND, type, lb, add_node(opt, IR_OR, type, la, rb)));
					}
					if (lb == rb)
					{
						egraph_union(graph, owner, add_node(opt, IR_AND, type, lb, add_node(opt, IR_OR, type, la, ra)));
					}
				}
			}
			/* x | (x & y) -> x */
			for (ri = 0; ri < right_count; ri += 1)
			{
				int ra = egraph_find(graph, graph->nodes[right_ands[ri]].children[0]);
				int rb = egraph_find(graph, graph->nodes[right_ands[ri]].children[1]);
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
			int shifts[8];
			int shift_count = collect_class_nodes(graph, a, IR_SHL, shifts, 8);
			int index;
			for (index = 0; index < shift_count; index += 1)
			{
				int x = egraph_find(graph, graph->nodes[shifts[index]].children[0]);
				int y = egraph_find(graph, graph->nodes[shifts[index]].children[1]);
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
		if (has_b)
		{
			int shifts[8];
			int shift_count = collect_class_nodes(graph, a, node.op, shifts, 8);
			int index;
			for (index = 0; index < shift_count; index += 1)
			{
				int x = egraph_find(graph, graph->nodes[shifts[index]].children[0]);
				int y = egraph_find(graph, graph->nodes[shifts[index]].children[1]);
				long long inner_constant;
				if (is_constant(opt, y, &inner_constant) && inner_constant >= 0 && inner_constant < bits &&
				    constant_b >= 0 && constant_b < bits - inner_constant)
				{
					egraph_union(graph, owner,
					             add_node(opt, (IrOp)node.op, type, x,
					                      add_constant(opt, type, inner_constant + constant_b)));
				}
			}
		}
		break;

	case IR_NEG:
	{
		int nodes[8];
		int count = collect_class_nodes(graph, a, IR_NEG, nodes, 8);
		int index;
		for (index = 0; index < count; index += 1)
		{
			egraph_union(graph, owner, egraph_find(graph, graph->nodes[nodes[index]].children[0]));
		}
		/* -(x - y) -> y - x */
		count = collect_class_nodes(graph, a, IR_SUB, nodes, 8);
		for (index = 0; index < count; index += 1)
		{
			egraph_union(graph, owner,
			             add_node(opt, IR_SUB, type, egraph_find(graph, graph->nodes[nodes[index]].children[1]),
			                      egraph_find(graph, graph->nodes[nodes[index]].children[0])));
		}
		egraph_union(graph, owner, add_node(opt, IR_SUB, type, add_constant(opt, type, 0), a));
		break;
	}

	case IR_NOT:
	{
		int nodes[8];
		int count = collect_class_nodes(graph, a, IR_NOT, nodes, 8);
		int index;
		for (index = 0; index < count; index += 1)
		{
			egraph_union(graph, owner, egraph_find(graph, graph->nodes[nodes[index]].children[0]));
		}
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
		for (index = 0; index < snapshot; index += 1)
		{
			if (opt->graph.node_canonical[index]) apply_rules(opt, index);
		}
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

static int reaches_class(EGraph* graph, const Extraction* extraction, int class_id, int target, int* visit, int mark,
                         int depth)
{
	int owner = egraph_find(graph, class_id);
	int node_id;
	ENode* node;
	int child;
	if (owner < 0 || depth > 128) return 1;
	if (owner == target) return 1;
	if (visit[owner] == mark) return 0;
	visit[owner] = mark;
	node_id = extraction->class_node[owner];
	if (node_id < 0) return 1;
	node = &graph->nodes[node_id];
	for (child = 0; child < node->child_count; child += 1)
	{
		if (reaches_class(graph, extraction, node->children[child], target, visit, mark, depth + 1)) return 1;
	}
	return 0;
}

static void mark_reachable_dag(EGraph* graph, const Extraction* extraction, int class_id, unsigned char* seen,
                               int* parents, int depth)
{
	int owner = egraph_find(graph, class_id);
	int node_id;
	ENode* node;
	int child;
	if (owner < 0 || depth > 128) return;
	parents[owner] += 1;
	if (seen[owner]) return;
	seen[owner] = 1;
	node_id = extraction->class_node[owner];
	if (node_id < 0) return;
	node = &graph->nodes[node_id];
	for (child = 0; child < node->child_count; child += 1)
	{
		mark_reachable_dag(graph, extraction, node->children[child], seen, parents, depth + 1);
	}
}

static void mark_subtree(EGraph* graph, const Extraction* extraction, int class_id, int* stamp, int mark, int depth)
{
	int owner = egraph_find(graph, class_id);
	int node_id;
	ENode* node;
	int child;
	if (owner < 0 || depth > 128 || stamp[owner] == mark) return;
	stamp[owner] = mark;
	node_id = extraction->class_node[owner];
	if (node_id < 0) return;
	node = &graph->nodes[node_id];
	for (child = 0; child < node->child_count; child += 1)
	{
		mark_subtree(graph, extraction, node->children[child], stamp, mark, depth + 1);
	}
}

static long long dag_cost_rec(EGraph* graph, const Extraction* extraction, const int* parents, const int* own_stamp,
                              int own_mark, int class_id, int forbidden, int* stamp, int mark, int* reach_stamp,
                              int* reach_mark, long long limit, int depth)
{
	int owner = egraph_find(graph, class_id);
	int node_id;
	ENode* node;
	long long cost;
	int child;
	int external_uses;
	if (owner < 0 || owner == forbidden || depth > 128) return COST_INFINITE;
	if (stamp[owner] == mark) return 0;
	stamp[owner] = mark;
	node_id = extraction->class_node[owner];
	if (node_id < 0) return COST_INFINITE;
	node = &graph->nodes[node_id];
	if (node->op == EOP_OPAQUE) return 0;
	/* A class already demanded elsewhere in the function is computed anyway,
	   so reusing it has zero marginal cost once acyclicity is verified. */
	external_uses = parents != NULL ? parents[owner] - (own_stamp[owner] == own_mark ? 1 : 0) : 0;
	if (external_uses > 0)
	{
		*reach_mark += 1;
		for (child = 0; child < node->child_count; child += 1)
		{
			if (reaches_class(graph, extraction, node->children[child], forbidden, reach_stamp, *reach_mark, depth + 1))
			{
				return COST_INFINITE;
			}
		}
		return 0;
	}
	cost = opt_op_cost((IrOp)node->op, (IrType)node->type);
	if (cost > limit) return COST_INFINITE;
	for (child = 0; child < node->child_count; child += 1)
	{
		long long sub = dag_cost_rec(graph, extraction, parents, own_stamp, own_mark, node->children[child], forbidden,
		                             stamp, mark, reach_stamp, reach_mark, limit - cost, depth + 1);
		if (sub >= COST_INFINITE) return COST_INFINITE;
		cost += sub;
		if (cost > limit) return COST_INFINITE;
	}
	return cost;
}

/* Evaluates a candidate node for `owner` using deduplicated DAG cost, where
   each shared subexpression class is paid for once, while keeping the same
   phi-depth and arrival-latency tie-breaker as tree extraction. Rejects any
   candidate that can reach `owner` so the extracted graph stays acyclic. */
static long long dag_node_cost(EGraph* graph, IrFunc* function, const int* arrival, const Extraction* extraction,
                               const int* parents, const int* own_stamp, int own_mark, int owner, int node_id,
                               int* stamp, int* cur_stamp, int* reach_stamp, int* reach_mark, long long limit,
                               int* depth_out, int* latency_out)
{
	ENode* node = &graph->nodes[node_id];
	long long cost;
	int depth = NO_PHI;
	int latency = 0;
	int operation = 0;
	int child;
	int mark;
	if (node->op == EOP_OPAQUE)
	{
		IrInst* value = &function->insts[(int)node->imm];
		if (value->op == IR_PHI && value->block != IR_NONE) depth = function->blocks[value->block].loop_depth;
		else latency = arrival[(int)node->imm];
		*depth_out = depth;
		*latency_out = latency;
		return 0;
	}
	cost = opt_op_cost((IrOp)node->op, (IrType)node->type);
	if (cost > limit) return COST_INFINITE;
	operation = (int)cost;
	*cur_stamp += 1;
	mark = *cur_stamp;
	for (child = 0; child < node->child_count; child += 1)
	{
		int child_class = egraph_find(graph, node->children[child]);
		long long sub = dag_cost_rec(graph, extraction, parents, own_stamp, own_mark, child_class, owner, stamp, mark,
		                             reach_stamp, reach_mark, limit - cost, 0);
		int child_depth;
		int child_latency;
		if (sub >= COST_INFINITE) return COST_INFINITE;
		cost += sub;
		if (cost > limit) return COST_INFINITE;
		child_depth = extraction->class_phi_depth[child_class];
		child_latency = extraction->class_phi_latency[child_class] + operation;
		if (child_depth > depth || (child_depth == depth && child_latency > latency))
		{
			depth = child_depth;
			latency = child_latency;
		}
	}
	*depth_out = depth;
	*latency_out = latency;
	return cost;
}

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
   held until the last. A second pass refines choices by deduplicated DAG cost
   so rewrites that share an operand (such as magic-multiply division) are not
   penalised for each use of that operand. */
static void extract_best(Optimiser* opt, Extraction* extraction)
{
	EGraph* graph = &opt->graph;
	IrFunc* function = opt->func;
	int changed = 1;
	int rounds = 0;
	int index;
	size_t classes = (size_t)(graph->class_count > 0 ? graph->class_count : 1);
	int* arrival = (int*)xcalloc((size_t)(function->inst_count > 0 ? function->inst_count : 1), sizeof(int));
	int* stamp;
	int cur_stamp = 0;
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

	while (changed && rounds < graph->class_count + 64)
	{
		changed = 0;
		rounds += 1;
		for (index = 0; index < graph->node_count; index += 1)
		{
			ENode* node;
			int owner;
			long long cost;
			int depth = NO_PHI;
			int latency = 0;
			int operation = 0;
			int child;
			if (!graph->node_canonical[index]) continue;
			node = &graph->nodes[index];
			owner = egraph_find(graph, graph->node_class[index]);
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

	/* Refine multi-node classes by exact deduplicated DAG cost, counting
	   classes already demanded elsewhere in the function as free to reuse. */
	{
		IntVec roots;
		unsigned char* seen = (unsigned char*)xcalloc(classes, 1);
		int* parents = (int*)xcalloc(classes, sizeof(int));
		int* own_stamp = (int*)xcalloc(classes, sizeof(int));
		int own_mark = 0;
		int* reach_stamp = (int*)xcalloc(classes, sizeof(int));
		int reach_mark = 0;
		intvec_init(&roots);
		for (index = 0; index < function->rpo.count; index += 1)
		{
			int block = function->rpo.data[index];
			int cursor;
			for (cursor = 0; cursor < function->blocks[block].instructions.count; cursor += 1)
			{
				int id = function->blocks[block].instructions.data[cursor];
				int count;
				int arg;
				if (ir_inst_is_pure(function, id) && function->insts[id].op != IR_PHI &&
				    function->insts[id].op != IR_ARG && function->insts[id].type != IRT_VOID)
				{
					continue;
				}
				count = ir_arg_count(function, id);
				for (arg = 0; arg < count; arg += 1)
				{
					int operand = ir_arg(function, id, arg);
					int cls;
					if (operand == IR_NONE) continue;
					cls = opt->class_of_value[operand];
					if (cls != EG_NO_CLASS) intvec_push(&roots, egraph_find(graph, cls));
				}
			}
		}
		stamp = (int*)xcalloc(classes, sizeof(int));
		changed = 1;
		for (rounds = 0; changed && rounds < 4; rounds += 1)
		{
			int owner;
			memset(seen, 0, classes);
			memset(parents, 0, classes * sizeof(int));
			for (index = 0; index < roots.count; index += 1)
			{
				mark_reachable_dag(graph, extraction, roots.data[index], seen, parents, 0);
			}
			changed = 0;
			for (owner = 0; owner < graph->class_count; owner += 1)
			{
				IntVec* list;
				int best_node;
				long long best_cost;
				int best_depth;
				int best_latency;
				int cursor;
				if (!graph->classes[owner].is_alive) continue;
				list = &graph->classes[owner].nodes;
				if (list->count <= 1) continue;
				best_node = extraction->class_node[owner];
				if (best_node < 0) continue;
				own_mark += 1;
				mark_subtree(graph, extraction, owner, own_stamp, own_mark, 0);
				best_cost = dag_node_cost(graph, function, arrival, extraction, parents, own_stamp, own_mark, owner,
				                          best_node, stamp, &cur_stamp, reach_stamp, &reach_mark, COST_INFINITE - 1,
				                          &best_depth, &best_latency);
				for (cursor = 0; cursor < list->count; cursor += 1)
				{
					int candidate = list->data[cursor];
					int depth;
					int latency;
					long long cost;
					if (candidate == best_node) continue;
					cost = dag_node_cost(graph, function, arrival, extraction, parents, own_stamp, own_mark, owner,
					                     candidate, stamp, &cur_stamp, reach_stamp, &reach_mark, best_cost, &depth,
					                     &latency);
					if (cost < best_cost || (cost == best_cost && cost < COST_INFINITE &&
					                         (depth < best_depth || (depth == best_depth && latency < best_latency))))
					{
						best_node = candidate;
						best_cost = cost;
						best_depth = depth;
						best_latency = latency;
					}
				}
				if (best_node != extraction->class_node[owner])
				{
					extraction->class_node[owner] = best_node;
					extraction->class_cost[owner] = best_cost;
					extraction->class_phi_depth[owner] = best_depth;
					extraction->class_phi_latency[owner] = best_latency;
					changed = 1;
				}
			}
		}
		intvec_free(&roots);
		xfree(reach_stamp);
		xfree(own_stamp);
		xfree(parents);
		xfree(seen);
		xfree(stamp);
	}
	xfree(arrival);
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
} Rebuilder;

/* Marks a class whose operands are still being built, so a cycle is seen. */
#define MATERIALISING (-2)

/* Builds the chosen expression of a class and everything it reads. A chain can
   be as long as the function, so the walk keeps its own stack. */
static int materialise(Rebuilder* rebuilder, int class_id)
{
	EGraph* graph = &rebuilder->opt->graph;
	int* materialised = rebuilder->materialised;
	int root = egraph_find(graph, class_id);
	IntVec pending;
	int failed = 0;

	if (materialised[root] != IR_NONE) return materialised[root];
	intvec_init(&pending);
	intvec_push(&pending, root);
	while (pending.count > 0 && !failed)
	{
		int owner = pending.data[pending.count - 1];
		int node_id = rebuilder->extraction->class_node[owner];
		ENode* node;
		int children[3];
		int child;
		int id;

		if (materialised[owner] >= 0)
		{
			pending.count -= 1;
			continue;
		}
		if (node_id < 0)
		{
			failed = 1;
			break;
		}
		node = &graph->nodes[node_id];
		if (node->op == EOP_OPAQUE)
		{
			materialised[owner] = (int)node->imm;
			pending.count -= 1;
			continue;
		}
		materialised[owner] = MATERIALISING;
		for (child = 0; child < node->child_count; child += 1)
		{
			int operand = egraph_find(graph, node->children[child]);
			children[child] = materialised[operand];
			if (children[child] >= 0) continue;
			if (children[child] == MATERIALISING) failed = 1;
			else intvec_push(&pending, operand);
			break;
		}
		if (child < node->child_count) continue;

		id = ir_make(rebuilder->func, (IrOp)node->op, (IrType)node->type, node->child_count > 0 ? children[0] : IR_NONE,
		             node->child_count > 1 ? children[1] : IR_NONE, node->child_count > 2 ? children[2] : IR_NONE);
		rebuilder->func->insts[id].imm = node->imm;
		rebuilder->func->insts[id].symbol = node->symbol;
		materialised[owner] = id;
		intvec_push(&rebuilder->created, id);
		pending.count -= 1;
	}
	while (pending.count > 0)
	{
		pending.count -= 1;
		if (materialised[pending.data[pending.count]] == MATERIALISING)
		{
			materialised[pending.data[pending.count]] = IR_NONE;
		}
	}
	intvec_free(&pending);
	return materialised[root];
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
			if (ir_inst_is_pure(function, id)) continue;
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
	xfree(fill);
}

static void schedule_free(Scheduler* scheduler)
{
	intvec_free(&scheduler->ready);
	xfree(scheduler->reader_list);
	xfree(scheduler->reader_start);
	xfree(scheduler->readers);
	xfree(scheduler->escapes);
	xfree(scheduler->live);
	xfree(scheduler->done);
	xfree(scheduler->emitted);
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
	for (index = snapshot->block_count; index < function->block_count; index += 1)
	{
		intvec_free(&function->blocks[index].instructions);
		intvec_free(&function->blocks[index].preds);
		intvec_free(&function->blocks[index].succs);
	}
	function->block_count = snapshot->block_count;
	for (index = 0; index < snapshot->block_count; index += 1)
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
	xfree(snapshot->block_instructions);
	intvec_free(&snapshot->extra);
	xfree(snapshot->insts);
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

	xfree(block_of);
	xfree(position_of);
	return ok;
}

/* --------------------------------------------------- load forwarding & CFG */

static void replace_inst_uses(IrFunc* function, int from, int to)
{
	int index;
	for (index = 0; index < function->inst_count; index += 1)
	{
		int count = ir_arg_count(function, index);
		int argument;
		for (argument = 0; argument < count; argument += 1)
		{
			if (ir_arg(function, index, argument) == from) ir_set_arg(function, index, argument, to);
		}
	}
}

static void replace_arguments(IrFunc* function, int id, const int* replaced)
{
	int count = ir_arg_count(function, id);
	int argument;
	for (argument = 0; argument < count; argument += 1)
	{
		int value = ir_arg(function, id, argument);
		if (value >= 0 && replaced[value] != value) ir_set_arg(function, id, argument, replaced[value]);
	}
}

static int same_address_expr(IrFunc* function, int left, int right, int depth)
{
	IrInst* a;
	IrInst* b;
	if (left == right) return 1;
	if (depth > 8 || left < 0 || right < 0 || left >= function->inst_count || right >= function->inst_count) return 0;
	a = &function->insts[left];
	b = &function->insts[right];
	if (a->op != b->op || a->type != b->type || a->imm != b->imm) return 0;
	switch (a->op)
	{
	case IR_CONST:
	case IR_FRAME_ADDR:
	case IR_ARGS_ADDR: return 1;
	case IR_GLOBAL_ADDR: return a->symbol != NULL && b->symbol != NULL && strcmp(a->symbol, b->symbol) == 0;
	case IR_ADD:
	case IR_MUL:
		return (same_address_expr(function, a->arg0, b->arg0, depth + 1) &&
		        same_address_expr(function, a->arg1, b->arg1, depth + 1)) ||
		       (same_address_expr(function, a->arg0, b->arg1, depth + 1) &&
		        same_address_expr(function, a->arg1, b->arg0, depth + 1));
	case IR_SUB:
	case IR_SHL:
		return same_address_expr(function, a->arg0, b->arg0, depth + 1) &&
		       same_address_expr(function, a->arg1, b->arg1, depth + 1);
	case IR_SEXT:
	case IR_ZEXT: return same_address_expr(function, a->arg0, b->arg0, depth + 1);
	default: return 0;
	}
}

#define LOAD_CACHE_SIZE 16

typedef struct
{
	int addr;
	long long offset;
	unsigned char type;
	int value;
} LoadEntry;

typedef struct
{
	LoadEntry entries[LOAD_CACHE_SIZE];
	int count;
} LoadCache;

/* Eliminates redundant non-volatile loads and forwards store values within a
   block and across single-predecessor dominator chains. Any store, call, block
   memory op or volatile access conservatively invalidates earlier entries, so
   no alias assumptions are needed. */
static void forward_loads(IrFunc* function)
{
	LoadCache* caches;
	int* replaced;
	unsigned char* visited;
	int changed = 0;
	int order;
	ir_analyze(function);
	if (function->rpo.count == 0) return;
	caches = (LoadCache*)xcalloc((size_t)(function->block_count > 0 ? function->block_count : 1), sizeof(LoadCache));
	visited = (unsigned char*)xcalloc((size_t)(function->block_count > 0 ? function->block_count : 1), 1);
	/* The value that stands in for each forwarded load. A value already seen
	   has been replaced itself, so one step always reaches the final value. */
	replaced = (int*)xmalloc(sizeof(int) * (size_t)function->inst_count);
	for (order = 0; order < function->inst_count; order += 1) replaced[order] = order;

	for (order = 0; order < function->rpo.count; order += 1)
	{
		int block = function->rpo.data[order];
		IrBlock* info = &function->blocks[block];
		LoadCache* cache = &caches[block];
		int cursor;
		if (info->preds.count == 1 && visited[info->preds.data[0]])
		{
			*cache = caches[info->preds.data[0]];
		}
		visited[block] = 1;
		for (cursor = 0; cursor < info->instructions.count; cursor += 1)
		{
			int id = info->instructions.data[cursor];
			IrInst* inst = &function->insts[id];
			replace_arguments(function, id, replaced);
			if ((inst->flags & IR_FLAG_VOLATILE) != 0)
			{
				cache->count = 0;
				continue;
			}
			if (inst->op == IR_CALL || inst->op == IR_MEMCPY || inst->op == IR_MEMSET || inst->op == IR_INTRIN)
			{
				cache->count = 0;
				continue;
			}
			if (inst->op == IR_STORE)
			{
				cache->count = 0;
				if (inst->arg0 != IR_NONE && inst->arg1 != IR_NONE)
				{
					cache->entries[0].addr = inst->arg0;
					cache->entries[0].offset = inst->imm;
					cache->entries[0].type = inst->type;
					cache->entries[0].value = inst->arg1;
					cache->count = 1;
				}
				continue;
			}
			if (inst->op == IR_LOAD && inst->arg0 != IR_NONE)
			{
				int entry;
				int found = -1;
				for (entry = 0; entry < cache->count; entry += 1)
				{
					if (cache->entries[entry].type == inst->type && cache->entries[entry].offset == inst->imm &&
					    same_address_expr(function, cache->entries[entry].addr, inst->arg0, 0))
					{
						found = cache->entries[entry].value;
						break;
					}
				}
				if (found != -1)
				{
					replaced[id] = found;
					inst->op = IR_NOP;
					inst->type = IRT_VOID;
					inst->arg0 = IR_NONE;
					inst->arg1 = IR_NONE;
					changed = 1;
					continue;
				}
				if (cache->count == LOAD_CACHE_SIZE)
				{
					memmove(&cache->entries[0], &cache->entries[1], (LOAD_CACHE_SIZE - 1) * sizeof(LoadEntry));
					cache->count = LOAD_CACHE_SIZE - 1;
				}
				cache->entries[cache->count].addr = inst->arg0;
				cache->entries[cache->count].offset = inst->imm;
				cache->entries[cache->count].type = inst->type;
				cache->entries[cache->count].value = id;
				cache->count += 1;
			}
		}
	}
	xfree(visited);
	xfree(caches);
	if (changed)
	{
		/* A phi can read a value from further on. */
		for (order = 0; order < function->inst_count; order += 1) replace_arguments(function, order, replaced);
	}
	xfree(replaced);
	if (changed)
	{
		for (order = 0; order < function->rpo.count; order += 1)
		{
			IrBlock* info = &function->blocks[function->rpo.data[order]];
			int write = 0;
			int cursor;
			for (cursor = 0; cursor < info->instructions.count; cursor += 1)
			{
				int id = info->instructions.data[cursor];
				if (function->insts[id].op == IR_NOP) continue;
				info->instructions.data[write] = id;
				write += 1;
			}
			info->instructions.count = write;
		}
		ir_remove_dead_code(function);
		ir_analyze(function);
	}
}

static void insert_before_terminator(IrFunc* function, int block, int instruction);

static int block_is_pure_arm(IrFunc* function, int pred, int arm, int* target_out)
{
	IrBlock* info = &function->blocks[arm];
	IrInst* last;
	int cursor;
	if (arm == pred || info->preds.count != 1 || info->preds.data[0] != pred) return 0;
	if (info->instructions.count == 0 || info->instructions.count > 6) return 0;
	last = &function->insts[info->instructions.data[info->instructions.count - 1]];
	if (last->op != IR_JUMP || last->target0 == arm || last->target0 == pred || last->target0 == IR_NONE) return 0;
	for (cursor = 0; cursor < info->instructions.count - 1; cursor += 1)
	{
		int id = info->instructions.data[cursor];
		IrInst* inst = &function->insts[id];
		if (inst->op == IR_NOP) continue;
		/* An intrinsic may be there for a processor the branch has checked for. */
		if (!ir_inst_is_pure(function, id) || inst->op == IR_PHI || inst->op == IR_VEC) return 0;
	}
	*target_out = last->target0;
	return 1;
}

static int phi_input_from(IrFunc* function, int phi, int pred)
{
	int index;
	for (index = 0; index < ir_arg_count(function, phi); index += 1)
	{
		if (ir_phi_pred(function, phi, index) == pred) return ir_arg(function, phi, index);
	}
	return IR_NONE;
}

/* Converts small pure if-triangles and if-diamonds into IR_SELECT so that
   simple conditionals become cmov instead of branches and loops containing
   them become straight-line bodies eligible for unrolling and vectorisation. */
static void if_convert(IrFunc* function)
{
	int pass;
	int changed = 1;
	for (pass = 0; changed && pass < 16; pass += 1)
	{
		int order;
		changed = 0;
		ir_analyze(function);
		for (order = 0; order < function->rpo.count && !changed; order += 1)
		{
			int block = function->rpo.data[order];
			IrBlock* info = &function->blocks[block];
			int term_id;
			IrInst* branch;
			int cond;
			int t_blk;
			int f_blk;
			int t_target = IR_NONE;
			int f_target = IR_NONE;
			int t_pure;
			int f_pure;
			int join = IR_NONE;
			int true_pred = IR_NONE;
			int false_pred = IR_NONE;
			int move_t = 0;
			int move_f = 0;
			int cursor;
			int ok = 1;
			if (info->instructions.count == 0) continue;
			term_id = info->instructions.data[info->instructions.count - 1];
			branch = &function->insts[term_id];
			if (branch->op != IR_BRANCH || branch->arg0 == IR_NONE) continue;
			cond = branch->arg0;
			if (function->insts[cond].type < IRT_I8 || function->insts[cond].type > IRT_I64) continue;
			t_blk = branch->target0;
			f_blk = branch->target1;
			if (t_blk == IR_NONE || f_blk == IR_NONE || t_blk == f_blk) continue;
			t_pure = block_is_pure_arm(function, block, t_blk, &t_target);
			f_pure = block_is_pure_arm(function, block, f_blk, &f_target);
			if (t_pure && t_target == f_blk)
			{
				join = f_blk;
				true_pred = t_blk;
				false_pred = block;
				move_t = 1;
			}
			else if (f_pure && f_target == t_blk)
			{
				join = t_blk;
				true_pred = block;
				false_pred = f_blk;
				move_f = 1;
			}
			else if (t_pure && f_pure && t_target == f_target)
			{
				join = t_target;
				true_pred = t_blk;
				false_pred = f_blk;
				move_t = 1;
				move_f = 1;
			}
			else
			{
				continue;
			}
			/* Check every phi in join can become a valid IR_SELECT. */
			for (cursor = 0; cursor < function->blocks[join].instructions.count; cursor += 1)
			{
				int phi = function->blocks[join].instructions.data[cursor];
				IrInst* pinst = &function->insts[phi];
				int v_true;
				int v_false;
				if (pinst->op != IR_PHI) break;
				if (pinst->type < IRT_I8 || ir_type_is_vector((IrType)pinst->type))
				{
					ok = 0;
					break;
				}
				v_true = phi_input_from(function, phi, true_pred);
				v_false = phi_input_from(function, phi, false_pred);
				if (v_true == IR_NONE || v_false == IR_NONE || function->insts[v_true].type != pinst->type ||
				    function->insts[v_false].type != pinst->type)
				{
					ok = 0;
					break;
				}
			}
			if (!ok) continue;

			if (move_t)
			{
				IrBlock* arm = &function->blocks[t_blk];
				for (cursor = 0; cursor < arm->instructions.count - 1; cursor += 1)
				{
					insert_before_terminator(function, block, arm->instructions.data[cursor]);
				}
				arm->instructions.data[0] = arm->instructions.data[arm->instructions.count - 1];
				arm->instructions.count = 1;
			}
			if (move_f)
			{
				IrBlock* arm = &function->blocks[f_blk];
				for (cursor = 0; cursor < arm->instructions.count - 1; cursor += 1)
				{
					insert_before_terminator(function, block, arm->instructions.data[cursor]);
				}
				arm->instructions.data[0] = arm->instructions.data[arm->instructions.count - 1];
				arm->instructions.count = 1;
			}

			{
				int only_two = function->blocks[join].preds.count == 2;
				int write = 0;
				IntVec* jlist = &function->blocks[join].instructions;
				for (cursor = 0; cursor < jlist->count; cursor += 1)
				{
					int phi = jlist->data[cursor];
					if (function->insts[phi].op == IR_PHI)
					{
						IrType ptype = (IrType)function->insts[phi].type;
						int v_true = phi_input_from(function, phi, true_pred);
						int v_false = phi_input_from(function, phi, false_pred);
						int chosen = v_true == v_false ? v_true
						                               : ir_make(function, IR_SELECT, ptype, cond, v_true, v_false);
						if (chosen != v_true) insert_before_terminator(function, block, chosen);
						if (only_two)
						{
							replace_inst_uses(function, phi, chosen);
							function->insts[phi].op = IR_NOP;
							function->insts[phi].type = IRT_VOID;
							continue;
						}
						{
							IntVec pairs;
							int input;
							intvec_init(&pairs);
							for (input = 0; input < ir_arg_count(function, phi); input += 1)
							{
								int pred = ir_phi_pred(function, phi, input);
								if (pred == true_pred || pred == false_pred) continue;
								intvec_push(&pairs, pred);
								intvec_push(&pairs, ir_arg(function, phi, input));
							}
							intvec_push(&pairs, block);
							intvec_push(&pairs, chosen);
							ir_set_extra(function, phi, pairs.data, pairs.count);
							intvec_free(&pairs);
						}
					}
					jlist->data[write] = phi;
					write += 1;
				}
				jlist->count = write;
			}
			branch = &function->insts[term_id];
			branch->op = IR_JUMP;
			branch->arg0 = IR_NONE;
			branch->target0 = join;
			branch->target1 = IR_NONE;
			changed = 1;
		}
	}
	ir_remove_dead_code(function);
	ir_analyze(function);
}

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

/* Drops the phi inputs that come from blocks no longer predecessors, and
   collapses the phis left with a single value. */
static void prune_phis(IrFunc* function)
{
	int order;
	ir_analyze(function);
	for (order = 0; order < function->rpo.count; order += 1)
	{
		int block = function->rpo.data[order];
		IrBlock* info = &function->blocks[block];
		int write = 0;
		int cursor;
		for (cursor = 0; cursor < info->instructions.count; cursor += 1)
		{
			int id = info->instructions.data[cursor];
			if (function->insts[id].op == IR_PHI)
			{
				IntVec pairs;
				int input;
				int same = IR_NONE;
				int trivial = 1;
				intvec_init(&pairs);
				for (input = 0; input < ir_arg_count(function, id); input += 1)
				{
					int pred = ir_phi_pred(function, id, input);
					int val = ir_arg(function, id, input);
					if (!intvec_contains(&info->preds, pred)) continue;
					intvec_push(&pairs, pred);
					intvec_push(&pairs, val);
					if (val != id)
					{
						if (same == IR_NONE) same = val;
						else if (same != val) trivial = 0;
					}
				}
				if (trivial && same != IR_NONE)
				{
					replace_inst_uses(function, id, same);
					function->insts[id].op = IR_NOP;
					function->insts[id].type = IRT_VOID;
					intvec_free(&pairs);
					continue;
				}
				ir_set_extra(function, id, pairs.data, pairs.count);
				intvec_free(&pairs);
			}
			info->instructions.data[write] = id;
			write += 1;
		}
		info->instructions.count = write;
	}
	ir_remove_dead_code(function);
	ir_analyze(function);
}

static IrInst* block_terminator(IrFunc* function, int block)
{
	IntVec* list = &function->blocks[block].instructions;
	return list->count > 0 ? &function->insts[list->data[list->count - 1]] : NULL;
}

/* Finds what a block that only tests a phi tests: it holds phis, constants
   and at most one comparison of a phi with a constant, and ends in a branch on
   the phi or the comparison. `escapes` marks the values read outside their
   block, which such a block may not make. */
static int tested_phi(IrFunc* function, int block, const unsigned char* escapes, int* comparison)
{
	IntVec* list = &function->blocks[block].instructions;
	IrInst* branch = block_terminator(function, block);
	int cursor;
	int condition;
	*comparison = IR_NONE;
	if (branch == NULL || branch->op != IR_BRANCH || branch->target0 == branch->target1) return IR_NONE;
	/* Going round a loop's header would give the loop a second way in. */
	for (cursor = 0; cursor < function->blocks[block].preds.count; cursor += 1)
	{
		if (ir_dominates(function, block, function->blocks[block].preds.data[cursor])) return IR_NONE;
	}
	condition = branch->arg0;
	for (cursor = 0; cursor < list->count - 1; cursor += 1)
	{
		int id = list->data[cursor];
		IrInst* inst = &function->insts[id];
		if (escapes[id]) return IR_NONE;
		if (inst->op == IR_PHI || inst->op == IR_CONST) continue;
		if (id != condition || (inst->op != IR_NE && inst->op != IR_EQ)) return IR_NONE;
		if (function->insts[inst->arg1].op != IR_CONST) return IR_NONE;
		*comparison = id;
		condition = inst->arg0;
	}
	if (function->insts[condition].op != IR_PHI || function->insts[condition].block != block) return IR_NONE;
	return condition;
}

/* Where a value whose block `pred` ends by going to a block of tested_phi
   comes from there: a phi of that block gives its input. */
static int value_along(IrFunc* function, int value, int block, int pred)
{
	if (function->insts[value].op != IR_PHI || function->insts[value].block != block) return value;
	return phi_input_from(function, value, pred);
}

/* Jump threading. `a || b` as a condition makes a phi of 1 and b, and a branch
   on it. Coming from a, that branch always goes the same way, so a's block can
   go there itself; the phi is then b alone, and nothing is made into 0 or 1 to
   be tested. The same goes for the constants an inlined function returns. */
static void thread_jumps(IrFunc* function)
{
	int pass;
	int changed = 1;
	for (pass = 0; pass < 16 && changed; pass += 1)
	{
		unsigned char* escapes = (unsigned char*)xcalloc((size_t)function->inst_count + 1, 1);
		int order;
		int index;
		changed = 0;
		for (order = 0; order < function->rpo.count; order += 1)
		{
			int block = function->rpo.data[order];
			IntVec* list = &function->blocks[block].instructions;
			int cursor;
			for (cursor = 0; cursor < list->count; cursor += 1)
			{
				int id = list->data[cursor];
				int is_phi = function->insts[id].op == IR_PHI;
				for (index = 0; index < ir_arg_count(function, id); index += 1)
				{
					int value = ir_arg(function, id, index);
					int home;
					if (value == IR_NONE) continue;
					home = function->insts[value].block;
					/* A phi in a successor reads another phi along an edge that
					   a threaded jump takes the place of. */
					if (is_phi && function->insts[value].op == IR_PHI && ir_phi_pred(function, id, index) == home &&
					    home != block)
						continue;
					if (is_phi || home != block) escapes[value] = 1;
				}
			}
		}
		for (order = 0; order < function->rpo.count; order += 1)
		{
			int block = function->rpo.data[order];
			int comparison;
			int phi = tested_phi(function, block, escapes, &comparison);
			int input;
			if (phi == IR_NONE) continue;
			for (input = 0; input < ir_arg_count(function, phi); input += 1)
			{
				int pred = ir_phi_pred(function, phi, input);
				IrInst* value = &function->insts[ir_arg(function, phi, input)];
				IrInst* jump = block_terminator(function, pred);
				IrInst* branch = block_terminator(function, block);
				IrBlock* successor;
				long long taken;
				int target;
				int cursor;
				if (value->op != IR_CONST || jump == NULL) continue;
				/* Two edges between the same two blocks would leave a phi unable
				   to tell them apart. */
				if (jump->op != IR_JUMP && jump->op != IR_BRANCH) continue;
				if ((jump->target0 == block) == (jump->op == IR_BRANCH && jump->target1 == block)) continue;
				taken = wrap_constant((IrType)value->type, (unsigned long long)value->imm);
				if (comparison != IR_NONE)
				{
					IrInst* bound = &function->insts[function->insts[comparison].arg1];
					taken = taken == wrap_constant((IrType)bound->type, (unsigned long long)bound->imm);
					if (function->insts[comparison].op == IR_NE) taken = !taken;
				}
				target = taken != 0 ? branch->target0 : branch->target1;
				if (target == pred || (jump->op == IR_BRANCH && (jump->target0 == target || jump->target1 == target)))
					continue;
				successor = &function->blocks[target];
				/* Nor may a phi keep an input from an edge this pass has moved. */
				if (successor->instructions.count > 0 &&
				    function->insts[successor->instructions.data[0]].op == IR_PHI &&
				    phi_input_from(function, successor->instructions.data[0], pred) != IR_NONE)
					continue;
				for (cursor = 0; cursor < successor->instructions.count; cursor += 1)
				{
					int id = successor->instructions.data[cursor];
					IntVec pairs;
					int moved;
					if (function->insts[id].op != IR_PHI) break;
					intvec_init(&pairs);
					for (index = 0; index < ir_arg_count(function, id); index += 1)
					{
						intvec_push(&pairs, ir_phi_pred(function, id, index));
						intvec_push(&pairs, ir_arg(function, id, index));
					}
					moved = value_along(function, phi_input_from(function, id, block), block, pred);
					intvec_push(&pairs, pred);
					intvec_push(&pairs, moved);
					ir_set_extra(function, id, pairs.data, pairs.count);
					intvec_free(&pairs);
					if (function->insts[moved].op != IR_PHI || function->insts[moved].block != pred) escapes[moved] = 1;
				}
				if (jump->target0 == block) jump->target0 = target;
				else jump->target1 = target;
				changed = 1;
			}
		}
		xfree(escapes);
		if (changed) prune_phis(function);
	}
}

/* Folds branches with constant or identical targets, prunes unreachable phi
   predecessors and collapses trivial phis. */
static void fold_branches(IrFunc* function)
{
	int pass;
	for (pass = 0; pass < 16; pass += 1)
	{
		int changed = 0;
		int order;
		for (order = 0; order < function->rpo.count; order += 1)
		{
			int block = function->rpo.data[order];
			IrBlock* info = &function->blocks[block];
			IrInst* last;
			int chosen;
			if (info->instructions.count == 0) continue;
			last = &function->insts[info->instructions.data[info->instructions.count - 1]];
			if (last->op != IR_BRANCH) continue;
			if (last->target0 == last->target1)
			{
				chosen = last->target0;
			}
			else if (last->arg0 != IR_NONE && function->insts[last->arg0].op == IR_CONST)
			{
				chosen = function->insts[last->arg0].imm != 0 ? last->target0 : last->target1;
			}
			else
			{
				continue;
			}
			last->op = IR_JUMP;
			last->arg0 = IR_NONE;
			last->target0 = chosen;
			last->target1 = IR_NONE;
			changed = 1;
		}
		if (!changed) break;
		prune_phis(function);
	}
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
	unsigned char is_unsigned;
	int body_size;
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
			if (counter->phi != value || block >= counter->body_size || !counter->body[block]) continue;
			if (block == counter->header)
			{
				/* Before the header's branch runs, the counter can hold its
				   entry value from the preheader as well as one step past the
				   last iteration, so an unknown entry leaves it unbounded. */
				long long init_value;
				if (function->insts[counter->init].op != IR_CONST) return 0;
				init_value = counter->is_unsigned && size < 8
				                 ? (long long)mask_to_bits(function->insts[counter->init].imm, size * 8)
				                 : function->insts[counter->init].imm;
				*low = counter->low < init_value ? counter->low : init_value;
				*high = counter->high + counter->step;
				if (init_value > *high) *high = init_value;
			}
			else
			{
				*low = counter->low;
				*high = counter->high;
			}
			return *low >= -max - 1 && *high <= max && *low <= *high;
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
	return same_address_expr(function, left, right, 0);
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
                        int body_size, Counter* counter)
{
	IrInst* test = &function->insts[branch->arg0];
	int phi = test->arg0;
	IrType type = (IrType)function->insts[phi].type;
	int is_unsigned = test->op == IR_ULT || test->op == IR_ULE;
	long long max = type == IRT_I64 ? 0x7fffffffffffffffLL : 0x7fffffffLL;
	IrInst* bound = &function->insts[test->arg1];
	IrInst* increment;
	int init = IR_NONE;
	int next = IR_NONE;
	int input;
	long long step;
	long long low;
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
	if (is_unsigned)
	{
		unsigned long long umax = type == IRT_I64 ? 0x7fffffffffffffffULL : 0xffffffffULL;
		unsigned long long uhigh;
		if (bound->op == IR_CONST)
		{
			unsigned long long ubound = type == IRT_I32 ? mask_to_bits(bound->imm, 32) : (unsigned long long)bound->imm;
			if (ubound > umax) return 0;
			if (test->op == IR_ULT && ubound == 0) return 0;
			uhigh = test->op == IR_ULT ? ubound - 1ull : ubound;
		}
		else if (test->op == IR_ULT && type == IRT_I32)
		{
			uhigh = umax - 1ull;
		}
		else
		{
			return 0;
		}
		if (uhigh > umax - (unsigned long long)step) return 0;
		high = (long long)uhigh;
		if (function->insts[init].op == IR_CONST)
		{
			unsigned long long uinit = type == IRT_I32 ? mask_to_bits(function->insts[init].imm, 32)
			                                           : (unsigned long long)function->insts[init].imm;
			if (uinit > umax) return 0;
			low = (long long)uinit;
		}
		else
		{
			low = 0;
		}
	}
	else
	{
		if (bound->op == IR_CONST)
		{
			if (test->op == IR_SLT && bound->imm == -max - 1) return 0;
			high = test->op == IR_SLT ? bound->imm - 1 : bound->imm;
		}
		else if (test->op == IR_SLT) high = max - 1;
		else return 0;
		/* The increment after the last iteration must not wrap. */
		if (high > max - step) return 0;
		low = function->insts[init].op == IR_CONST ? function->insts[init].imm : -max - 1;
	}
	counter->phi = phi;
	counter->header = header;
	counter->preheader = preheader;
	counter->latch = latch;
	counter->init = init;
	counter->step = step;
	counter->low = low;
	counter->high = high;
	counter->is_unsigned = (unsigned char)is_unsigned;
	counter->body_size = body_size;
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
		if ((test->op != IR_SLT && test->op != IR_SLE && test->op != IR_ULT && test->op != IR_ULE) ||
		    function->insts[test->arg0].op != IR_PHI || function->insts[test->arg0].block != header)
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
		if (make_counter(function, header, preheader, latch, branch, body, function->block_count, &counters[count]))
			count += 1;
		else xfree(body);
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
			if (!counter->body[block]) continue;
			/* A non-negative counter dividing or taking remainder by a power
			   of two needs no signed bias. */
			if (!counter->is_unsigned && counter->low >= 0 && block != counter->header)
			{
				for (cursor = 0; cursor < info->instructions.count; cursor += 1)
				{
					int id = info->instructions.data[cursor];
					IrInst* inst = &function->insts[id];
					if ((inst->op == IR_SREM || inst->op == IR_SDIV) && inst->arg0 == counter->phi &&
					    inst->arg1 != IR_NONE && function->insts[inst->arg1].op == IR_CONST &&
					    function->insts[inst->arg1].imm > 1)
					{
						int shift = power_of_two_log((unsigned long long)function->insts[inst->arg1].imm);
						int bits = ir_type_size((IrType)inst->type) * 8;
						if (shift > 0 && shift < bits)
						{
							long long cval = inst->op == IR_SREM ? (function->insts[inst->arg1].imm - 1) : shift;
							int cinst = ir_make(function, IR_CONST, (IrType)inst->type, IR_NONE, IR_NONE, IR_NONE);
							int moved;
							function->insts[cinst].imm = cval;
							function->insts[cinst].block = block;
							inst = &function->insts[id];
							inst->op = (unsigned char)(inst->op == IR_SREM ? IR_AND : IR_SHR);
							inst->arg1 = cinst;
							intvec_push(&info->instructions, 0);
							for (moved = info->instructions.count - 1; moved > cursor; moved -= 1)
							{
								info->instructions.data[moved] = info->instructions.data[moved - 1];
							}
							info->instructions.data[cursor] = cinst;
							cursor += 1;
						}
					}
				}
			}
			if (info->loop_depth != depth) continue;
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
	for (index = 0; index < counter_count; index += 1) xfree(counters[index].body);
	xfree(counters);
	ir_analyze(function);
}

/* --------------------------------------------------------------- unrolling */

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

/* ------------------------------------------------- SSE2 loop vectorisation */

#define VEC_MAX_LOADS 16
#define VEC_MAX_REDS 4
#define VEC_MAX_GROUPS 8
#define VEC_MAX_TERMS 8

enum
{
	VEC_RED_NONE = 0,
	VEC_RED_ADD,
	VEC_RED_AND,
	VEC_RED_OR,
	VEC_RED_XOR,
	VEC_RED_SMAX,
	VEC_RED_SMIN
};

typedef struct
{
	int phi;
	int init;
	int next;
	int kind;
	int scale; /* optional loop-invariant multiplier factored out of RED_ADD */
	int bias_terms[VEC_MAX_TERMS];
	int bias_count;
	int var_terms[VEC_MAX_TERMS];
	int var_count;
} VecReduction;

typedef struct
{
	int id;
	Affine affine;
	int group;
	long long group_disp;
	int needs_alias_check;
	int before_store;
} VecMemAccess;

static IrType vec_type_for(IrType scalar, int* out_vf, int* out_elem_size)
{
	switch (scalar)
	{
	case IRT_I32:
		*out_vf = 4;
		*out_elem_size = 4;
		return IRT_V4I32;
	case IRT_I64:
		*out_vf = 2;
		*out_elem_size = 8;
		return IRT_V2I64;
	case IRT_F32:
		*out_vf = 4;
		*out_elem_size = 4;
		return IRT_V4F32;
	case IRT_F64:
		*out_vf = 2;
		*out_elem_size = 8;
		return IRT_V2F64;
	default:
		*out_vf = 0;
		*out_elem_size = 0;
		return IRT_VOID;
	}
}

static int vec_in_body(const Counter* counter, int block)
{
	return block != IR_NONE && block < counter->body_size && counter->body[block] != 0;
}

static int vec_is_invariant(IrFunc* function, const Counter* counter, int id, int depth)
{
	IrInst* inst;
	int arg;
	int count;
	if (id == IR_NONE || depth > 24) return 0;
	inst = &function->insts[id];
	if (!vec_in_body(counter, inst->block)) return 1;
	if (inst->op == IR_CONST || inst->op == IR_FCONST || inst->op == IR_GLOBAL_ADDR || inst->op == IR_FRAME_ADDR)
	{
		return 1;
	}
	if (inst->op == IR_PHI || !ir_inst_is_pure(function, id)) return 0;
	count = ir_arg_count(function, id);
	for (arg = 0; arg < count; arg += 1)
	{
		if (!vec_is_invariant(function, counter, ir_arg(function, id, arg), depth + 1)) return 0;
	}
	return 1;
}

static int vec_hoist_invariant(IrFunc* function, int target_block, const Counter* counter, int id, int* hoist_map,
                               int orig_count)
{
	IrOp op;
	IrType type;
	long long imm;
	const char* symbol;
	int a0;
	int a1;
	int a2;
	int copy;
	if (id == IR_NONE) return IR_NONE;
	if (id < orig_count && hoist_map[id] != IR_NONE) return hoist_map[id];
	if (!vec_in_body(counter, function->insts[id].block)) return id;
	op = (IrOp)function->insts[id].op;
	type = (IrType)function->insts[id].type;
	imm = function->insts[id].imm;
	symbol = function->insts[id].symbol;
	a0 = vec_hoist_invariant(function, target_block, counter, function->insts[id].arg0, hoist_map, orig_count);
	a1 = vec_hoist_invariant(function, target_block, counter, function->insts[id].arg1, hoist_map, orig_count);
	a2 = vec_hoist_invariant(function, target_block, counter, function->insts[id].arg2, hoist_map, orig_count);
	copy = ir_make(function, op, type, a0, a1, a2);
	function->insts[copy].imm = imm;
	function->insts[copy].symbol = symbol;
	insert_before_terminator(function, target_block, copy);
	if (id < orig_count) hoist_map[id] = copy;
	return copy;
}

static int vec_decompose(IrFunc* function, const Counter* counter, const Counter* counters, int counter_count,
                         int block, int value, long long scale, int widened, Affine* affine, int depth)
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
	if (vec_is_invariant(function, counter, value, 0))
	{
		return affine_term(function, affine, value, scale, widened);
	}
	switch (inst->op)
	{
	case IR_ADD:
	case IR_SUB:
		return vec_decompose(function, counter, counters, counter_count, block, inst->arg0, scale, widened, affine,
		                     depth + 1) &&
		       vec_decompose(function, counter, counters, counter_count, block, inst->arg1,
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
		return vec_decompose(function, counter, counters, counter_count, block, inst->arg0, scale * factor, widened,
		                     affine, depth + 1);
	case IR_SEXT:
	{
		long long low;
		long long high;
		int inner = inst->arg0;
		if (widened || inst->type != IRT_I64) return 0;
		if (value_bounds(function, counters, counter_count, block, inner, &low, &high, 0))
		{
			return vec_decompose(function, counter, counters, counter_count, block, inner, scale, 1, affine, depth + 1);
		}
		/* Signed 32-bit `inv + i` inside sext: signed overflow is undefined in C,
		   so when `!counter->is_unsigned` the address is affine in `i`. */
		if (!counter->is_unsigned && function->insts[inner].type == IRT_I32)
		{
			if (inner == counter->phi)
			{
				affine->coefficient = (long long)((unsigned long long)affine->coefficient + (unsigned long long)scale);
				return 1;
			}
			if (function->insts[inner].op == IR_ADD)
			{
				int a = function->insts[inner].arg0;
				int b = function->insts[inner].arg1;
				if (a == counter->phi && vec_is_invariant(function, counter, b, 0))
				{
					affine->coefficient = (long long)((unsigned long long)affine->coefficient +
					                                  (unsigned long long)scale);
					return affine_term(function, affine, b, scale, 1);
				}
				if (b == counter->phi && vec_is_invariant(function, counter, a, 0))
				{
					affine->coefficient = (long long)((unsigned long long)affine->coefficient +
					                                  (unsigned long long)scale);
					return affine_term(function, affine, a, scale, 1);
				}
			}
		}
		return 0;
	}
	case IR_ZEXT:
		if (widened || inst->type != IRT_I64 || !counter->is_unsigned) return 0;
		if (inst->arg0 == counter->phi)
		{
			affine->coefficient = (long long)((unsigned long long)affine->coefficient + (unsigned long long)scale);
			return 1;
		}
		return 0;
	default: return 0;
	}
}

static int vec_affine_start(IrFunc* function, int target_block, const Counter* counter, const Affine* affine,
                            int* hoist_map, int orig_count)
{
	int total = IR_NONE;
	int index;
	if (affine->constant != 0)
	{
		total = append_value(function, target_block, IR_CONST, IRT_I64, IR_NONE, IR_NONE, affine->constant);
	}
	for (index = 0; index <= affine->count; index += 1)
	{
		int is_init = index == affine->count;
		int raw = is_init ? counter->init : affine->terms[index];
		long long scale = is_init ? affine->coefficient : affine->scales[index];
		int value;
		if (scale == 0) continue;
		value = vec_hoist_invariant(function, target_block, counter, raw, hoist_map, orig_count);
		if (function->insts[value].type != IRT_I64)
		{
			IrOp ext = (is_init && counter->is_unsigned) ? IR_ZEXT : IR_SEXT;
			value = append_value(function, target_block, ext, IRT_I64, value, IR_NONE, 0);
		}
		if (scale != 1)
		{
			int factor = append_value(function, target_block, IR_CONST, IRT_I64, IR_NONE, IR_NONE, scale);
			value = append_value(function, target_block, IR_MUL, IRT_I64, value, factor, 0);
		}
		if (total == IR_NONE) total = value;
		else total = append_value(function, target_block, IR_ADD, IRT_I64, total, value, 0);
	}
	if (total == IR_NONE)
	{
		total = append_value(function, target_block, IR_CONST, IRT_I64, IR_NONE, IR_NONE, 0);
	}
	return total;
}

/* Identifies a unique global or stack-slot base in an affine address, or 0. */
static int vec_underlying_object(IrFunc* function, const Affine* affine, int* out_kind, const char** out_sym,
                                 long long* out_slot)
{
	int index;
	int found = 0;
	*out_kind = 0;
	*out_sym = NULL;
	*out_slot = -1;
	for (index = 0; index < affine->count; index += 1)
	{
		IrInst* term = &function->insts[affine->terms[index]];
		if (term->op == IR_GLOBAL_ADDR || term->op == IR_FRAME_ADDR)
		{
			if (affine->scales[index] != 1 || affine->widened[index] != 0 || found) return 0;
			found = 1;
			if (term->op == IR_GLOBAL_ADDR)
			{
				*out_kind = 1;
				*out_sym = term->symbol;
			}
			else
			{
				*out_kind = 2;
				*out_slot = term->imm;
			}
		}
	}
	return found;
}

static int vec_objects_disjoint(IrFunc* function, const Affine* left, const Affine* right)
{
	int lkind = 0;
	int rkind = 0;
	const char* lsym = NULL;
	const char* rsym = NULL;
	long long lslot = -1;
	long long rslot = -1;
	if (!vec_underlying_object(function, left, &lkind, &lsym, &lslot)) return 0;
	if (!vec_underlying_object(function, right, &rkind, &rsym, &rslot)) return 0;
	if (lkind != rkind) return 1;
	if (lkind == 1) return lsym != NULL && rsym != NULL && strcmp(lsym, rsym) != 0;
	return lslot != rslot;
}

static int vec_inv_addr_disjoint(IrFunc* function, const Counter* counter, const Counter* counters, int counter_count,
                                 int block, int addr, const Affine* store_affine)
{
	Affine inv_aff;
	memset(&inv_aff, 0, sizeof(inv_aff));
	if (!vec_decompose(function, counter, counters, counter_count, block, addr, 1, 0, &inv_aff, 0)) return 0;
	if (inv_aff.coefficient != 0) return 0;
	return vec_objects_disjoint(function, &inv_aff, store_affine);
}

static int vec_same_val(IrFunc* function, int left, int right)
{
	if (left == right) return 1;
	if (left == IR_NONE || right == IR_NONE) return 0;
	return function->insts[left].op == IR_CONST && function->insts[right].op == IR_CONST &&
	       function->insts[left].type == function->insts[right].type &&
	       function->insts[left].imm == function->insts[right].imm;
}

/* Returns +1 for signed i32 max(a, b), -1 for signed i32 min(a, b), 0 otherwise. */
static int vec_match_select_minmax(IrFunc* function, int select_id, int* out_a, int* out_b)
{
	IrInst* inst = &function->insts[select_id];
	IrInst* cmp;
	int c0;
	int c1;
	int t;
	int f;
	if (inst->op != IR_SELECT || inst->type != IRT_I32 || inst->arg0 == IR_NONE) return 0;
	cmp = &function->insts[inst->arg0];
	if (cmp->op != IR_SLT && cmp->op != IR_SLE) return 0;
	c0 = cmp->arg0;
	c1 = cmp->arg1;
	if (c0 == IR_NONE || c1 == IR_NONE || function->insts[c0].type != IRT_I32 || function->insts[c1].type != IRT_I32)
	{
		return 0;
	}
	t = inst->arg1;
	f = inst->arg2;
	if (vec_same_val(function, c0, f) && vec_same_val(function, c1, t))
	{
		*out_a = f;
		*out_b = t;
		return 1;
	}
	if (vec_same_val(function, c0, t) && vec_same_val(function, c1, f))
	{
		*out_a = t;
		*out_b = f;
		return -1;
	}
	return 0;
}

static int vec_references(IrFunc* function, const Counter* counter, int root, int target, int depth)
{
	IrInst* inst;
	int arg;
	int count;
	if (root == IR_NONE || depth > 24) return 0;
	if (root == target) return 1;
	inst = &function->insts[root];
	if (!vec_in_body(counter, inst->block) || inst->op == IR_PHI) return 0;
	count = ir_arg_count(function, root);
	for (arg = 0; arg < count; arg += 1)
	{
		if (vec_references(function, counter, ir_arg(function, root, arg), target, depth + 1)) return 1;
	}
	return 0;
}

static int vec_flatten_add(IrFunc* function, const Counter* counter, int id, int red_phi, int* phi_hits,
                           int* bias_terms, int* bias_count, int* var_terms, int* var_count, int depth)
{
	IrInst* inst = &function->insts[id];
	if (depth > 16) return 0;
	if (id == red_phi)
	{
		*phi_hits += 1;
		return *phi_hits <= 1;
	}
	if (vec_is_invariant(function, counter, id, 0))
	{
		if (*bias_count >= VEC_MAX_TERMS) return 0;
		bias_terms[*bias_count] = id;
		*bias_count += 1;
		return 1;
	}
	if (inst->op == IR_ADD && vec_in_body(counter, inst->block))
	{
		return vec_flatten_add(function, counter, inst->arg0, red_phi, phi_hits, bias_terms, bias_count, var_terms,
		                       var_count, depth + 1) &&
		       vec_flatten_add(function, counter, inst->arg1, red_phi, phi_hits, bias_terms, bias_count, var_terms,
		                       var_count, depth + 1);
	}
	if (vec_references(function, counter, id, red_phi, 0)) return 0;
	if (*var_count >= VEC_MAX_TERMS) return 0;
	var_terms[*var_count] = id;
	*var_count += 1;
	return 1;
}

static int vec_match_reduction(IrFunc* function, const Counter* counter, int phi_id, VecReduction* out)
{
	IrInst* phi = &function->insts[phi_id];
	IrType type = (IrType)phi->type;
	int init = IR_NONE;
	int next = IR_NONE;
	int input;
	if (type != IRT_I32 && type != IRT_I64) return 0;
	if (ir_arg_count(function, phi_id) != 2) return 0;
	for (input = 0; input < 2; input += 1)
	{
		if (ir_phi_pred(function, phi_id, input) == counter->preheader) init = ir_arg(function, phi_id, input);
		if (ir_phi_pred(function, phi_id, input) == counter->latch) next = ir_arg(function, phi_id, input);
	}
	if (init == IR_NONE || next == IR_NONE || vec_in_body(counter, function->insts[init].block)) return 0;
	if (!vec_in_body(counter, function->insts[next].block)) return 0;

	memset(out, 0, sizeof(*out));
	out->phi = phi_id;
	out->init = init;
	out->next = next;
	out->scale = IR_NONE;

	{
		IrInst* ninst = &function->insts[next];
		if (ninst->op == IR_ADD)
		{
			int phi_hits = 0;
			if (!vec_flatten_add(function, counter, next, phi_id, &phi_hits, out->bias_terms, &out->bias_count,
			                     out->var_terms, &out->var_count, 0) ||
			    phi_hits != 1 || out->var_count == 0)
			{
				return 0;
			}
			out->kind = VEC_RED_ADD;
			/* Multiplication distributes exactly over addition mod 2^W, so a
			   loop-invariant factor can be multiplied once after the loop. */
			if (out->var_count == 1 && function->insts[out->var_terms[0]].op == IR_MUL &&
			    vec_in_body(counter, function->insts[out->var_terms[0]].block))
			{
				int mul_id = out->var_terms[0];
				int m0 = function->insts[mul_id].arg0;
				int m1 = function->insts[mul_id].arg1;
				if (vec_is_invariant(function, counter, m1, 0) && !vec_references(function, counter, m0, phi_id, 0))
				{
					out->scale = m1;
					out->var_terms[0] = m0;
				}
				else if (vec_is_invariant(function, counter, m0, 0) &&
				         !vec_references(function, counter, m1, phi_id, 0))
				{
					out->scale = m0;
					out->var_terms[0] = m1;
				}
			}
			return 1;
		}
		if (ninst->op == IR_AND || ninst->op == IR_OR || ninst->op == IR_XOR)
		{
			int other = ninst->arg0 == phi_id ? ninst->arg1 : ninst->arg1 == phi_id ? ninst->arg0 : IR_NONE;
			if (other == IR_NONE || vec_references(function, counter, other, phi_id, 0)) return 0;
			out->kind = ninst->op == IR_AND ? VEC_RED_AND : ninst->op == IR_OR ? VEC_RED_OR : VEC_RED_XOR;
			out->var_terms[0] = other;
			out->var_count = 1;
			return 1;
		}
		if (ninst->op == IR_SELECT && type == IRT_I32)
		{
			int a = IR_NONE;
			int b = IR_NONE;
			int dir = vec_match_select_minmax(function, next, &a, &b);
			int other;
			if (dir == 0) return 0;
			other = a == phi_id ? b : b == phi_id ? a : IR_NONE;
			if (other == IR_NONE || vec_references(function, counter, other, phi_id, 0)) return 0;
			out->kind = dir > 0 ? VEC_RED_SMAX : VEC_RED_SMIN;
			out->var_terms[0] = other;
			out->var_count = 1;
			return 1;
		}
	}
	return 0;
}

static int vec_find_mem(const VecMemAccess* list, int count, int id)
{
	int index;
	for (index = 0; index < count; index += 1)
	{
		if (list[index].id == id) return index;
	}
	return -1;
}

static int vec_find_int(const int* list, int count, int id)
{
	int index;
	for (index = 0; index < count; index += 1)
	{
		if (list[index] == id) return index;
	}
	return -1;
}

static int vec_check_expr(IrFunc* function, const Counter* counter, int id, IrType scalar_type,
                          const VecMemAccess* stride_loads, int stride_load_count, const int* inv_loads,
                          int inv_load_count, int* out_ops, int depth)
{
	IrInst* inst;
	int bits;
	if (id == IR_NONE || depth > 24 || *out_ops > 32) return 0;
	inst = &function->insts[id];
	if ((IrType)inst->type != scalar_type) return 0;
	if (vec_is_invariant(function, counter, id, 0)) return 1;
	if (vec_find_int(inv_loads, inv_load_count, id) >= 0) return 1;
	if (vec_find_mem(stride_loads, stride_load_count, id) >= 0)
	{
		*out_ops += 1;
		return 1;
	}
	if (inst->op == IR_PHI || id == counter->phi) return 0;
	bits = ir_type_size(scalar_type) * 8;
	switch (inst->op)
	{
	case IR_ADD:
	case IR_SUB:
	case IR_AND:
	case IR_OR:
	case IR_XOR:
		if (scalar_type != IRT_I32 && scalar_type != IRT_I64) return 0;
		*out_ops += 1;
		return vec_check_expr(function, counter, inst->arg0, scalar_type, stride_loads, stride_load_count, inv_loads,
		                      inv_load_count, out_ops, depth + 1) &&
		       vec_check_expr(function, counter, inst->arg1, scalar_type, stride_loads, stride_load_count, inv_loads,
		                      inv_load_count, out_ops, depth + 1);
	case IR_MUL:
		if (scalar_type != IRT_I32) return 0;
		*out_ops += 3;
		return vec_check_expr(function, counter, inst->arg0, scalar_type, stride_loads, stride_load_count, inv_loads,
		                      inv_load_count, out_ops, depth + 1) &&
		       vec_check_expr(function, counter, inst->arg1, scalar_type, stride_loads, stride_load_count, inv_loads,
		                      inv_load_count, out_ops, depth + 1);
	case IR_SHL:
	case IR_SHR:
	case IR_SAR:
		if (scalar_type != IRT_I32 && scalar_type != IRT_I64) return 0;
		if (inst->op == IR_SAR && scalar_type != IRT_I32) return 0;
		if (inst->arg1 == IR_NONE || function->insts[inst->arg1].op != IR_CONST) return 0;
		if (function->insts[inst->arg1].imm < 0 || function->insts[inst->arg1].imm >= bits) return 0;
		*out_ops += 1;
		return vec_check_expr(function, counter, inst->arg0, scalar_type, stride_loads, stride_load_count, inv_loads,
		                      inv_load_count, out_ops, depth + 1);
	case IR_FADD:
	case IR_FSUB:
	case IR_FMUL:
	case IR_FDIV:
		if (scalar_type != IRT_F32 && scalar_type != IRT_F64) return 0;
		*out_ops += 1;
		return vec_check_expr(function, counter, inst->arg0, scalar_type, stride_loads, stride_load_count, inv_loads,
		                      inv_load_count, out_ops, depth + 1) &&
		       vec_check_expr(function, counter, inst->arg1, scalar_type, stride_loads, stride_load_count, inv_loads,
		                      inv_load_count, out_ops, depth + 1);
	case IR_SELECT:
	{
		int a = IR_NONE;
		int b = IR_NONE;
		if (scalar_type != IRT_I32 || vec_match_select_minmax(function, id, &a, &b) == 0) return 0;
		*out_ops += 2;
		return vec_check_expr(function, counter, a, scalar_type, stride_loads, stride_load_count, inv_loads,
		                      inv_load_count, out_ops, depth + 1) &&
		       vec_check_expr(function, counter, b, scalar_type, stride_loads, stride_load_count, inv_loads,
		                      inv_load_count, out_ops, depth + 1);
	}
	default: return 0;
	}
}

typedef struct
{
	IrFunc* func;
	const Counter* counter;
	IrType vec_type;
	int vec_pre;
	int vec_body;
	int orig_count;
	int* hoist_map;
	int* splat_map;
	int* vec_map;
	const VecMemAccess* stride_loads;
	int stride_load_count;
	const int* inv_loads;
	int inv_load_count;
	const int* group_phi;
	int lane_offset;
} VecEmitter;

static int vec_emit_expr(VecEmitter* em, int id)
{
	IrFunc* function = em->func;
	int idx;
	if (id < em->orig_count && em->vec_map[id] != IR_NONE) return em->vec_map[id];
	if (vec_is_invariant(function, em->counter, id, 0))
	{
		int splat;
		if (id < em->orig_count && em->splat_map[id] != IR_NONE) return em->splat_map[id];
		splat = append_value(function, em->vec_pre, IR_VSPLAT, em->vec_type,
		                     vec_hoist_invariant(function, em->vec_pre, em->counter, id, em->hoist_map, em->orig_count),
		                     IR_NONE, 0);
		if (id < em->orig_count) em->splat_map[id] = splat;
		return splat;
	}
	idx = vec_find_int(em->inv_loads, em->inv_load_count, id);
	if (idx >= 0)
	{
		int splat;
		int addr;
		int loaded;
		long long disp;
		IrType ltype;
		if (id < em->orig_count && em->splat_map[id] != IR_NONE) return em->splat_map[id];
		disp = function->insts[id].imm;
		ltype = (IrType)function->insts[id].type;
		addr = vec_hoist_invariant(function, em->vec_pre, em->counter, function->insts[id].arg0, em->hoist_map,
		                           em->orig_count);
		loaded = append_value(function, em->vec_pre, IR_LOAD, ltype, addr, IR_NONE, disp);
		splat = append_value(function, em->vec_pre, IR_VSPLAT, em->vec_type, loaded, IR_NONE, 0);
		if (id < em->orig_count) em->splat_map[id] = splat;
		return splat;
	}
	idx = vec_find_mem(em->stride_loads, em->stride_load_count, id);
	if (idx >= 0)
	{
		int g = em->stride_loads[idx].group;
		long long disp = em->stride_loads[idx].group_disp + (long long)em->lane_offset;
		int vload = append_value(function, em->vec_body, IR_LOAD, em->vec_type, em->group_phi[g], IR_NONE, disp);
		if (id < em->orig_count) em->vec_map[id] = vload;
		return vload;
	}
	{
		IrOp op = (IrOp)function->insts[id].op;
		int a0 = function->insts[id].arg0;
		int a1 = function->insts[id].arg1;
		int result = IR_NONE;
		if (op == IR_SHL || op == IR_SHR || op == IR_SAR)
		{
			long long count = function->insts[a1].imm;
			int vleft = vec_emit_expr(em, a0);
			IrOp vop = op == IR_SHL ? IR_VSHL_IMM : op == IR_SHR ? IR_VSHR_IMM : IR_VSAR_IMM;
			result = append_value(function, em->vec_body, vop, em->vec_type, vleft, IR_NONE, count);
		}
		else if (op == IR_SELECT)
		{
			int sa = IR_NONE;
			int sb = IR_NONE;
			int dir = vec_match_select_minmax(function, id, &sa, &sb);
			int va = vec_emit_expr(em, sa);
			int vb = vec_emit_expr(em, sb);
			result = append_value(function, em->vec_body, dir > 0 ? IR_VSMAX : IR_VSMIN, em->vec_type, va, vb, 0);
		}
		else
		{
			int va = vec_emit_expr(em, a0);
			int vb = vec_emit_expr(em, a1);
			result = append_value(function, em->vec_body, op, em->vec_type, va, vb, 0);
		}
		if (id < em->orig_count) em->vec_map[id] = result;
		return result;
	}
}

/* Marks `red_phi`'s reduction chain instructions so we can check that `red_phi`
   is not also read by an unrelated instruction inside the loop. */
static void vec_mark_red_chain(IrFunc* function, const Counter* counter, int id, int red_phi, unsigned char* chain_mark,
                               int depth)
{
	IrInst* inst;
	if (id == IR_NONE || depth > 16 || !vec_in_body(counter, function->insts[id].block)) return;
	inst = &function->insts[id];
	if (inst->op == IR_ADD)
	{
		if (vec_references(function, counter, id, red_phi, 0))
		{
			chain_mark[id] = 1;
			vec_mark_red_chain(function, counter, inst->arg0, red_phi, chain_mark, depth + 1);
			vec_mark_red_chain(function, counter, inst->arg1, red_phi, chain_mark, depth + 1);
		}
	}
	else if (inst->op == IR_SELECT)
	{
		chain_mark[id] = 1;
		if (inst->arg0 != IR_NONE) chain_mark[inst->arg0] = 1;
	}
	else
	{
		chain_mark[id] = 1;
	}
}

static IrOp vec_red_combine_op(int kind)
{
	switch (kind)
	{
	case VEC_RED_ADD: return IR_ADD;
	case VEC_RED_AND: return IR_AND;
	case VEC_RED_OR: return IR_OR;
	case VEC_RED_XOR: return IR_XOR;
	case VEC_RED_SMAX: return IR_VSMAX;
	default: return IR_VSMIN;
	}
}

static IrOp vec_red_horiz_op(int kind)
{
	switch (kind)
	{
	case VEC_RED_ADD: return IR_VHADD;
	case VEC_RED_AND: return IR_VHAND;
	case VEC_RED_OR: return IR_VHOR;
	case VEC_RED_XOR: return IR_VHXOR;
	case VEC_RED_SMAX: return IR_VHMAX;
	default: return IR_VHMIN;
	}
}

/* Opt-in (-msse2) 128-bit SSE2 loop vectoriser. Targets single-chain unit-step
   counted loops with integer reductions (exact mod 2^W) and/or contiguous
   stride-1 stores (i32/i64/f32/f64, with static disjointness or runtime
   no-overlap guards). Leaves the original loop intact as the 0..step-1 scalar
   remainder (and alias-fallback path). */
static void vectorize_loops(IrFunc* function, unsigned char** out_skip, int* out_skip_count)
{
	Counter* counters;
	int counter_count;
	int index;
	IntVec body_insts;
	IntVec chain;
	unsigned char* skip = NULL;
	int skip_cap = 0;

	ir_analyze(function);
	ir_remove_dead_code(function);
	counter_count = find_counters(function, &counters);
	intvec_init(&body_insts);
	intvec_init(&chain);

	for (index = 0; index < counter_count; index += 1)
	{
		Counter* counter = &counters[index];
		int header_id = counter->header;
		IntVec* header = &function->blocks[header_id].instructions;
		int branch = header->data[header->count - 1];
		int test_id = function->insts[branch].arg0;
		IrOp test_op = (IrOp)function->insts[test_id].op;
		int bound = function->insts[test_id].arg1;
		IrType ctype = (IrType)function->insts[counter->phi].type;
		int block = function->insts[branch].target0;
		int blocks = 1;
		int loop_blocks = 0;
		int shaped = block != header_id;
		int cursor;
		VecReduction reds[VEC_MAX_REDS];
		int red_count = 0;
		VecMemAccess stride_loads[VEC_MAX_LOADS];
		int stride_load_count = 0;
		int inv_loads[VEC_MAX_LOADS];
		int inv_load_count = 0;
		VecMemAccess store_access;
		int has_store = 0;
		int store_seen = 0;
		IrType scalar_type = IRT_VOID;
		IrType vec_type = IRT_VOID;
		int vf = 0;
		int elem_size = 0;
		int total_ops = 0;
		int orig_count = function->inst_count;
		int r;
		int valid = 1;

		if (counter->step != 1 || (test_op != IR_SLT && test_op != IR_ULT)) continue;
		if (!vec_is_invariant(function, counter, bound, 0)) continue;
		if (!vec_is_invariant(function, counter, counter->init, 0)) continue;

		intvec_clear(&body_insts);
		intvec_clear(&chain);
		while (shaped && block != header_id)
		{
			IntVec* list = &function->blocks[block].instructions;
			int last;
			if (!vec_in_body(counter, block) || function->blocks[block].preds.count != 1 || list->count == 0 ||
			    blocks > counter->body_size)
			{
				shaped = 0;
				break;
			}
			last = list->data[list->count - 1];
			if (function->insts[last].op != IR_JUMP ||
			    (function->insts[last].target0 == header_id && block != counter->latch))
			{
				shaped = 0;
				break;
			}
			for (cursor = 0; cursor < list->count - 1; cursor += 1)
			{
				if (function->insts[list->data[cursor]].op == IR_PHI) shaped = 0;
				intvec_push(&body_insts, list->data[cursor]);
			}
			intvec_push(&chain, block);
			blocks += 1;
			block = function->insts[last].target0;
		}
		for (cursor = 0; cursor < counter->body_size; cursor += 1) loop_blocks += counter->body[cursor];
		if (!shaped || blocks != loop_blocks || body_insts.count == 0 || body_insts.count > 64) continue;

		/* Reject if any non-header-PHI instruction defined in the loop is used outside. */
		{
			int b;
			for (b = 0; b < function->rpo.count && valid; b += 1)
			{
				int bid = function->rpo.data[b];
				IntVec* list = &function->blocks[bid].instructions;
				if (vec_in_body(counter, bid)) continue;
				for (cursor = 0; cursor < list->count && valid; cursor += 1)
				{
					int uid = list->data[cursor];
					int arg;
					for (arg = 0; arg < ir_arg_count(function, uid); arg += 1)
					{
						int op = ir_arg(function, uid, arg);
						if (op == IR_NONE) continue;
						if (vec_in_body(counter, function->insts[op].block) &&
						    !(function->insts[op].block == header_id && function->insts[op].op == IR_PHI))
						{
							valid = 0;
							break;
						}
					}
				}
			}
		}
		if (!valid) continue;

		/* Inspect header instructions: only counter->phi, matched reduction phis,
		   test_id, and branch are permitted (plus pure ops only used inside). */
		for (cursor = 0; cursor < header->count - 1 && valid; cursor += 1)
		{
			int id = header->data[cursor];
			if (id == counter->phi || id == test_id || function->insts[id].op == IR_NOP) continue;
			if (function->insts[id].op == IR_PHI)
			{
				if (red_count >= VEC_MAX_REDS || !vec_match_reduction(function, counter, id, &reds[red_count]))
				{
					valid = 0;
					break;
				}
				red_count += 1;
			}
			else if (!ir_inst_is_pure(function, id))
			{
				valid = 0;
			}
		}
		if (!valid) continue;

		/* Verify each reduction PHI is used inside the loop ONLY in its own chain. */
		for (r = 0; r < red_count && valid; r += 1)
		{
			unsigned char* chain_mark = (unsigned char*)xcalloc((size_t)orig_count, 1);
			vec_mark_red_chain(function, counter, reds[r].next, reds[r].phi, chain_mark, 0);
			for (cursor = 0; cursor < body_insts.count && valid; cursor += 1)
			{
				int id = body_insts.data[cursor];
				int arg;
				if (chain_mark[id]) continue;
				for (arg = 0; arg < ir_arg_count(function, id); arg += 1)
				{
					if (ir_arg(function, id, arg) == reds[r].phi) valid = 0;
				}
			}
			for (cursor = 0; cursor < header->count - 1 && valid; cursor += 1)
			{
				int id = header->data[cursor];
				int arg;
				if (id == reds[r].phi || chain_mark[id]) continue;
				for (arg = 0; arg < ir_arg_count(function, id); arg += 1)
				{
					if (ir_arg(function, id, arg) == reds[r].phi) valid = 0;
				}
			}
			xfree(chain_mark);
		}
		if (!valid) continue;

		/* Determine the common vectorisable lane type and check effectful instructions. */
		memset(&store_access, 0, sizeof(store_access));
		for (cursor = 0; cursor < body_insts.count && valid; cursor += 1)
		{
			int id = body_insts.data[cursor];
			IrInst* inst = &function->insts[id];
			if (inst->op == IR_NOP) continue;
			if (ir_type_is_vector((IrType)inst->type))
			{
				valid = 0;
				break;
			}
			if (inst->op == IR_STORE)
			{
				IrType stype = (IrType)inst->type;
				int svf = 0;
				int ses = 0;
				if (has_store || (inst->flags & IR_FLAG_VOLATILE) != 0)
				{
					valid = 0;
					break;
				}
				if (vec_type_for(stype, &svf, &ses) == IRT_VOID)
				{
					valid = 0;
					break;
				}
				if (scalar_type == IRT_VOID) scalar_type = stype;
				else if (scalar_type != stype)
				{
					valid = 0;
					break;
				}
				memset(&store_access, 0, sizeof(store_access));
				store_access.id = id;
				if (!vec_decompose(function, counter, counters, counter_count, inst->block, inst->arg0, 1, 0,
				                   &store_access.affine, 0) ||
				    store_access.affine.coefficient != ses)
				{
					valid = 0;
					break;
				}
				store_access.affine.constant = (long long)((unsigned long long)store_access.affine.constant +
				                                           (unsigned long long)inst->imm);
				has_store = 1;
			}
			else if (inst->op == IR_LOAD)
			{
				IrType ltype = (IrType)inst->type;
				int lvf = 0;
				int les = 0;
				if ((inst->flags & IR_FLAG_VOLATILE) != 0 || vec_type_for(ltype, &lvf, &les) == IRT_VOID)
				{
					valid = 0;
					break;
				}
				if (scalar_type == IRT_VOID) scalar_type = ltype;
				else if (scalar_type != ltype)
				{
					valid = 0;
					break;
				}
			}
			else if (!ir_inst_is_pure(function, id))
			{
				valid = 0;
				break;
			}
		}
		if (!valid || (!has_store && red_count == 0) || scalar_type == IRT_VOID) continue;
		vec_type = vec_type_for(scalar_type, &vf, &elem_size);
		if (vec_type == IRT_VOID) continue;
		for (r = 0; r < red_count; r += 1)
		{
			if ((IrType)function->insts[reds[r].phi].type != scalar_type) valid = 0;
		}
		if (!valid) continue;

		/* Classify all loads as stride-1 or loop-invariant non-aliasing. */
		for (cursor = 0; cursor < body_insts.count && valid; cursor += 1)
		{
			int id = body_insts.data[cursor];
			IrInst* inst = &function->insts[id];
			Affine aff;
			if (inst->op == IR_STORE) store_seen = 1;
			if (inst->op != IR_LOAD) continue;
			if (vec_is_invariant(function, counter, inst->arg0, 0))
			{
				if (has_store && !vec_inv_addr_disjoint(function, counter, counters, counter_count, inst->block,
				                                        inst->arg0, &store_access.affine))
				{
					valid = 0;
					break;
				}
				if (inv_load_count >= VEC_MAX_LOADS)
				{
					valid = 0;
					break;
				}
				inv_loads[inv_load_count] = id;
				inv_load_count += 1;
				continue;
			}
			memset(&aff, 0, sizeof(aff));
			if (!vec_decompose(function, counter, counters, counter_count, inst->block, inst->arg0, 1, 0, &aff, 0) ||
			    aff.coefficient != elem_size)
			{
				valid = 0;
				break;
			}
			aff.constant = (long long)((unsigned long long)aff.constant + (unsigned long long)inst->imm);
			if (stride_load_count >= VEC_MAX_LOADS)
			{
				valid = 0;
				break;
			}
			stride_loads[stride_load_count].id = id;
			stride_loads[stride_load_count].affine = aff;
			stride_loads[stride_load_count].group = -1;
			stride_loads[stride_load_count].group_disp = 0;
			stride_loads[stride_load_count].needs_alias_check = 0;
			stride_loads[stride_load_count].before_store = has_store && !store_seen;
			if (has_store)
			{
				if (same_shape(function, &aff, &store_access.affine))
				{
					if (aff.constant != store_access.affine.constant)
					{
						/* Same base with non-zero displacement (e.g. a[i] = a[i-1]): loop-carried dependence. */
						valid = 0;
						break;
					}
				}
				else if (!vec_objects_disjoint(function, &aff, &store_access.affine))
				{
					stride_loads[stride_load_count].needs_alias_check = 1;
				}
			}
			stride_load_count += 1;
		}
		if (!valid || (!has_store && stride_load_count == 0)) continue;

		/* Verify every reduction expression and store value is vectorisable. */
		if (has_store)
		{
			if (!vec_check_expr(function, counter, function->insts[store_access.id].arg1, scalar_type, stride_loads,
			                    stride_load_count, inv_loads, inv_load_count, &total_ops, 0))
			{
				valid = 0;
			}
		}
		for (r = 0; r < red_count && valid; r += 1)
		{
			int t;
			for (t = 0; t < reds[r].var_count && valid; t += 1)
			{
				if (!vec_check_expr(function, counter, reds[r].var_terms[t], scalar_type, stride_loads,
				                    stride_load_count, inv_loads, inv_load_count, &total_ops, 0))
				{
					valid = 0;
				}
			}
		}
		if (!valid || total_ops > 32) continue;

		/* Group pointer PHIs that share the same affine shape. */
		{
			Affine group_aff[VEC_MAX_GROUPS];
			int group_count = 0;
			int store_group = -1;
			long long store_group_disp = 0;
			int i;
			int unroll;
			int vec_step;
			int need_alias = 0;

			if (has_store)
			{
				group_aff[0] = store_access.affine;
				store_group = 0;
				store_group_disp = 0;
				group_count = 1;
			}
			for (i = 0; i < stride_load_count && valid; i += 1)
			{
				int g;
				for (g = 0; g < group_count; g += 1)
				{
					if (same_shape(function, &group_aff[g], &stride_loads[i].affine)) break;
				}
				if (g == group_count)
				{
					if (group_count >= VEC_MAX_GROUPS)
					{
						valid = 0;
						break;
					}
					group_aff[group_count] = stride_loads[i].affine;
					group_count += 1;
				}
				stride_loads[i].group = g;
				stride_loads[i].group_disp = (long long)((unsigned long long)stride_loads[i].affine.constant -
				                                         (unsigned long long)group_aff[g].constant);
				if (stride_loads[i].needs_alias_check) need_alias = 1;
			}
			if (!valid || group_count == 0) continue;

			unroll = (!has_store && total_ops <= 2 && red_count == 1 && group_count == 1) ? 4
			         : ((!has_store && total_ops <= 12 && red_count <= 2) ||
			            (has_store && total_ops <= 6 && group_count <= 3 && red_count == 0))
			             ? 2
			             : 1;
			vec_step = vf * unroll;

			/* Build the vectorised CFG: preheader -> vec_guard -> vec_check ->
			   vec_pre -> vec_body -> vec_post -> scalar_pre -> header. */
			{
				int vec_guard = ir_block_new(function, "vec.guard");
				int vec_check = ir_block_new(function, "vec.check");
				int vec_pre = ir_block_new(function, "vec.pre");
				int vec_body = ir_block_new(function, "vec.body");
				int vec_post = ir_block_new(function, "vec.post");
				int scalar_pre = ir_block_new(function, "vec.rem");
				int* hoist_map = (int*)xmalloc(sizeof(int) * (size_t)orig_count);
				int* splat_map = (int*)xmalloc(sizeof(int) * (size_t)orig_count);
				int* vec_map = (int*)xmalloc(sizeof(int) * (size_t)orig_count);
				int group_start[VEC_MAX_GROUPS];
				int group_phi[VEC_MAX_GROUPS];
				int red_acc[VEC_MAX_REDS][4];
				int red_acc_next[VEC_MAX_REDS][4];
				int red_after[VEC_MAX_REDS];
				int has_trips;
				int trips;
				int min_step;
				int enough;
				int vec_trips;
				int vec_trips_i64;
				int byte_span;
				int vec_end;
				int end_ptr0;
				int ptr0_next = IR_NONE;
				int i_start;
				int g;
				int u;

				for (i = 0; i < orig_count; i += 1)
				{
					hoist_map[i] = IR_NONE;
					splat_map[i] = IR_NONE;
				}

				/* Redirect preheader -> vec_guard. */
				{
					IntVec* plist = &function->blocks[counter->preheader].instructions;
					IrInst* term = &function->insts[plist->data[plist->count - 1]];
					if (term->op == IR_JUMP && term->target0 == header_id) term->target0 = vec_guard;
					else if (term->op == IR_BRANCH)
					{
						if (term->target0 == header_id) term->target0 = vec_guard;
						if (term->target1 == header_id) term->target1 = vec_guard;
					}
				}

				/* vec_guard: verify init < bound so bound - init is exact and positive. */
				ir_emit_branch(function, vec_guard, IR_NONE, vec_check, scalar_pre);
				{
					int hinit = vec_hoist_invariant(function, vec_guard, counter, counter->init, hoist_map, orig_count);
					int hbound = vec_hoist_invariant(function, vec_guard, counter, bound, hoist_map, orig_count);
					IntVec* glist;
					has_trips = append_value(function, vec_guard, test_op, IRT_I32, hinit, hbound, 0);
					glist = &function->blocks[vec_guard].instructions;
					function->insts[glist->data[glist->count - 1]].arg0 = has_trips;

					/* vec_check: verify trips >= vec_step, plus runtime alias checks if needed. */
					trips = ir_emit(function, vec_check, IR_SUB, ctype, hbound, hinit, IR_NONE);
				}
				min_step = ir_emit_const(function, vec_check, ctype, (long long)vec_step);
				enough = ir_emit(function, vec_check, IR_ULE, IRT_I32, min_step, trips, IR_NONE);
				vec_trips = ir_emit(function, vec_check, IR_AND, ctype, trips,
				                    ir_emit_const(function, vec_check, ctype, -(long long)vec_step), IR_NONE);
				vec_trips_i64 = ctype == IRT_I64
				                    ? vec_trips
				                    : ir_emit(function, vec_check, IR_ZEXT, IRT_I64, vec_trips, IR_NONE, IR_NONE);
				byte_span = ir_emit(function, vec_check, IR_MUL, IRT_I64, vec_trips_i64,
				                    ir_emit_const(function, vec_check, IRT_I64, (long long)elem_size), IR_NONE);

				/* Place a placeholder jump in vec_check so append_value can insert before it. */
				ir_emit_branch(function, vec_check, enough, vec_pre, scalar_pre);
				if (need_alias)
				{
					int dst_start = vec_affine_start(function, vec_check, counter, &group_aff[store_group], hoist_map,
					                                 orig_count);
					int dst_end = append_value(function, vec_check, IR_ADD, IRT_I64, dst_start, byte_span, 0);
					int alias_ok = enough;
					group_start[store_group] = dst_start;
					for (g = 0; g < group_count; g += 1)
					{
						if (g != store_group) group_start[g] = IR_NONE;
					}
					for (i = 0; i < stride_load_count; i += 1)
					{
						int lg = stride_loads[i].group;
						int src_start;
						int src_end;
						int same_base;
						int before_dst;
						int after_dst;
						int ok;
						if (!stride_loads[i].needs_alias_check) continue;
						if (group_start[lg] == IR_NONE)
						{
							group_start[lg] = vec_affine_start(function, vec_check, counter, &group_aff[lg], hoist_map,
							                                   orig_count);
						}
						src_start = group_start[lg];
						if (stride_loads[i].group_disp != 0)
						{
							src_start = append_value(function, vec_check, IR_ADD, IRT_I64, src_start,
							                         append_value(function, vec_check, IR_CONST, IRT_I64, IR_NONE,
							                                      IR_NONE, stride_loads[i].group_disp),
							                         0);
						}
						src_end = append_value(function, vec_check, IR_ADD, IRT_I64, src_start, byte_span, 0);
						same_base = append_value(function, vec_check, IR_EQ, IRT_I32, dst_start, src_start, 0);
						before_dst = append_value(function, vec_check, IR_ULE, IRT_I32, dst_end, src_start, 0);
						after_dst = append_value(function, vec_check, IR_ULE, IRT_I32, src_end, dst_start, 0);
						ok = append_value(function, vec_check, IR_OR, IRT_I32, same_base,
						                  append_value(function, vec_check, IR_OR, IRT_I32, before_dst, after_dst, 0),
						                  0);
						alias_ok = append_value(function, vec_check, IR_AND, IRT_I32, alias_ok, ok, 0);
					}
					{
						IntVec* clist = &function->blocks[vec_check].instructions;
						function->insts[clist->data[clist->count - 1]].arg0 = alias_ok;
					}
				}
				else
				{
					for (g = 0; g < group_count; g += 1) group_start[g] = IR_NONE;
				}

				/* vec_pre: compute remaining start pointers, end pointer, vector accumulator inits. */
				ir_emit_jump(function, vec_pre, vec_body);
				vec_end = append_value(function, vec_pre, IR_ADD, ctype, counter->init, vec_trips, 0);
				for (g = 0; g < group_count; g += 1)
				{
					if (group_start[g] == IR_NONE)
					{
						group_start[g] = vec_affine_start(function, vec_pre, counter, &group_aff[g], hoist_map,
						                                  orig_count);
					}
				}
				end_ptr0 = append_value(function, vec_pre, IR_ADD, IRT_I64, group_start[0], byte_span, 0);

				/* vec_body: pointer PHIs + vector reduction accumulator PHIs. */
				ir_emit_branch(function, vec_body, IR_NONE, vec_body, vec_post);
				for (g = 0; g < group_count; g += 1)
				{
					int pairs[4];
					pairs[0] = vec_pre;
					pairs[1] = group_start[g];
					pairs[2] = vec_body;
					pairs[3] = IR_NONE;
					group_phi[g] = ir_emit_phi(function, vec_body, IRT_I64, pairs, 2);
				}
				for (r = 0; r < red_count; r += 1)
				{
					int v_init;
					if (reds[r].kind == VEC_RED_ADD || reds[r].kind == VEC_RED_OR || reds[r].kind == VEC_RED_XOR)
					{
						v_init = append_value(function, vec_pre, IR_VZERO, vec_type, IR_NONE, IR_NONE, 0);
					}
					else if (reds[r].kind == VEC_RED_AND)
					{
						int all_ones = append_value(function, vec_pre, IR_CONST, scalar_type, IR_NONE, IR_NONE, -1);
						v_init = append_value(function, vec_pre, IR_VSPLAT, vec_type, all_ones, IR_NONE, 0);
					}
					else
					{
						v_init = append_value(function, vec_pre, IR_VSPLAT, vec_type, reds[r].init, IR_NONE, 0);
					}
					for (u = 0; u < unroll; u += 1)
					{
						int pairs[4];
						pairs[0] = vec_pre;
						pairs[1] = v_init;
						pairs[2] = vec_body;
						pairs[3] = IR_NONE;
						red_acc[r][u] = ir_emit_phi(function, vec_body, vec_type, pairs, 2);
					}
				}

				/* Emit vector body for u = 0 .. unroll - 1. */
				for (u = 0; u < unroll; u += 1)
				{
					VecEmitter em;
					for (i = 0; i < orig_count; i += 1) vec_map[i] = IR_NONE;
					em.func = function;
					em.counter = counter;
					em.vec_type = vec_type;
					em.vec_pre = vec_pre;
					em.vec_body = vec_body;
					em.orig_count = orig_count;
					em.hoist_map = hoist_map;
					em.splat_map = splat_map;
					em.vec_map = vec_map;
					em.stride_loads = stride_loads;
					em.stride_load_count = stride_load_count;
					em.inv_loads = inv_loads;
					em.inv_load_count = inv_load_count;
					em.group_phi = group_phi;
					em.lane_offset = u * 16;

					if (has_store)
					{
						int sval;
						/* A load the loop makes before the store must not see
						   the stored value, whatever reads it. */
						for (i = 0; i < stride_load_count; i += 1)
						{
							if (stride_loads[i].before_store) vec_emit_expr(&em, stride_loads[i].id);
						}
						sval = vec_emit_expr(&em, function->insts[store_access.id].arg1);
						append_value(function, vec_body, IR_STORE, vec_type, group_phi[store_group], sval,
						             store_group_disp + (long long)(u * 16));
					}
					for (r = 0; r < red_count; r += 1)
					{
						IrOp combine = vec_red_combine_op(reds[r].kind);
						int acc = red_acc[r][u];
						int t;
						for (t = 0; t < reds[r].var_count; t += 1)
						{
							int vterm = vec_emit_expr(&em, reds[r].var_terms[t]);
							acc = append_value(function, vec_body, combine, vec_type, acc, vterm, 0);
						}
						ir_set_arg(function, red_acc[r][u], 1, acc);
						red_acc_next[r][u] = acc;
					}
				}

				/* Advance pointers and test ptr0_next != end_ptr0. */
				for (g = 0; g < group_count; g += 1)
				{
					int step_bytes = append_value(function, vec_body, IR_CONST, IRT_I64, IR_NONE, IR_NONE,
					                              (long long)((unsigned long long)vec_step *
					                                          (unsigned long long)elem_size));
					int pnext = append_value(function, vec_body, IR_ADD, IRT_I64, group_phi[g], step_bytes, 0);
					ir_set_arg(function, group_phi[g], 1, pnext);
					if (g == 0) ptr0_next = pnext;
				}
				{
					int cont = append_value(function, vec_body, IR_NE, IRT_I32, ptr0_next, end_ptr0, 0);
					IntVec* blist = &function->blocks[vec_body].instructions;
					function->insts[blist->data[blist->count - 1]].arg0 = cont;
				}

				/* vec_post: horizontal combine + apply factored scale/bias + combine with init. */
				ir_emit_jump(function, vec_post, scalar_pre);
				for (r = 0; r < red_count; r += 1)
				{
					int acc = red_acc_next[r][0];
					int horiz;
					if (unroll == 4)
					{
						IrOp cop = vec_red_combine_op(reds[r].kind);
						int a01 = append_value(function, vec_post, cop, vec_type, red_acc_next[r][0],
						                       red_acc_next[r][1], 0);
						int a23 = append_value(function, vec_post, cop, vec_type, red_acc_next[r][2],
						                       red_acc_next[r][3], 0);
						acc = append_value(function, vec_post, cop, vec_type, a01, a23, 0);
					}
					else if (unroll == 2)
					{
						acc = append_value(function, vec_post, vec_red_combine_op(reds[r].kind), vec_type,
						                   red_acc_next[r][0], red_acc_next[r][1], 0);
					}
					horiz = append_value(function, vec_post, vec_red_horiz_op(reds[r].kind), scalar_type, acc, IR_NONE,
					                     0);
					if (reds[r].kind == VEC_RED_ADD)
					{
						if (reds[r].scale != IR_NONE)
						{
							int hscale = vec_hoist_invariant(function, vec_pre, counter, reds[r].scale, hoist_map,
							                                 orig_count);
							horiz = append_value(function, vec_post, IR_MUL, scalar_type, horiz, hscale, 0);
						}
						if (reds[r].bias_count > 0)
						{
							int bsum = vec_hoist_invariant(function, vec_pre, counter, reds[r].bias_terms[0], hoist_map,
							                               orig_count);
							int t;
							int trips_s = vec_trips;
							for (t = 1; t < reds[r].bias_count; t += 1)
							{
								int bt = vec_hoist_invariant(function, vec_pre, counter, reds[r].bias_terms[t],
								                             hoist_map, orig_count);
								bsum = append_value(function, vec_pre, IR_ADD, scalar_type, bsum, bt, 0);
							}
							if (ctype != scalar_type)
							{
								trips_s = append_value(function, vec_post, ctype == IRT_I32 ? IR_ZEXT : IR_TRUNC,
								                       scalar_type, vec_trips, IR_NONE, 0);
							}
							horiz = append_value(function, vec_post, IR_ADD, scalar_type, horiz,
							                     append_value(function, vec_post, IR_MUL, scalar_type, trips_s, bsum,
							                                  0),
							                     0);
						}
						red_after[r] = append_value(function, vec_post, IR_ADD, scalar_type, reds[r].init, horiz, 0);
					}
					else if (reds[r].kind == VEC_RED_AND || reds[r].kind == VEC_RED_OR || reds[r].kind == VEC_RED_XOR)
					{
						red_after[r] = append_value(function, vec_post, vec_red_combine_op(reds[r].kind), scalar_type,
						                            reds[r].init, horiz, 0);
					}
					else
					{
						red_after[r] = horiz;
					}
				}

				/* scalar_pre: merge vec_guard, vec_check, vec_post and jump to original header. */
				ir_emit_jump(function, scalar_pre, header_id);
				{
					int pairs[6];
					pairs[0] = vec_guard;
					pairs[1] = counter->init;
					pairs[2] = vec_check;
					pairs[3] = counter->init;
					pairs[4] = vec_post;
					pairs[5] = vec_end;
					i_start = ir_emit_phi(function, scalar_pre, ctype, pairs, 3);
				}
				for (r = 0; r < red_count; r += 1)
				{
					int pairs[6];
					int r_start;
					int input;
					pairs[0] = vec_guard;
					pairs[1] = reds[r].init;
					pairs[2] = vec_check;
					pairs[3] = reds[r].init;
					pairs[4] = vec_post;
					pairs[5] = red_after[r];
					r_start = ir_emit_phi(function, scalar_pre, scalar_type, pairs, 3);
					for (input = 0; input < ir_arg_count(function, reds[r].phi); input += 1)
					{
						if (ir_phi_pred(function, reds[r].phi, input) == counter->preheader)
						{
							ir_phi_set_pred(function, reds[r].phi, input, scalar_pre);
							ir_set_arg(function, reds[r].phi, input, r_start);
						}
					}
				}
				{
					int input;
					for (input = 0; input < ir_arg_count(function, counter->phi); input += 1)
					{
						if (ir_phi_pred(function, counter->phi, input) == counter->preheader)
						{
							ir_phi_set_pred(function, counter->phi, input, scalar_pre);
							ir_set_arg(function, counter->phi, input, i_start);
						}
					}
				}

				if (function->block_count > skip_cap)
				{
					int old_cap = skip_cap;
					skip_cap = function->block_count + 16;
					skip = (unsigned char*)xrealloc(skip, (size_t)skip_cap);
					memset(skip + old_cap, 0, (size_t)(skip_cap - old_cap));
				}
				skip[header_id] = 1;
				skip[vec_body] = 1;

				xfree(vec_map);
				xfree(splat_map);
				xfree(hoist_map);
			}
		}
	}

	intvec_free(&chain);
	intvec_free(&body_insts);
	for (index = 0; index < counter_count; index += 1) xfree(counters[index].body);
	xfree(counters);
	ir_analyze(function);
	*out_skip = skip;
	*out_skip_count = skip_cap;
}

/* A counted loop whose iteration is the header's test and then a chain of
   blocks, each the only successor of the one before, running back to the
   header, runs several iterations per test. When the trip count is a constant
   multiple of eight, four or two the loop is unrolled in place with no
   remainder; otherwise, for a unit-step `<` loop whose bound is loop-invariant,
   a four-wide unrolled pre-loop handles multiples of four and falls into the
   original loop for the remaining 0..3 iterations. Only a 64-bit target runs
   this (opt_defaults). */
static void unroll_exact_multiple(IrFunc* function, Counter* counter, IntVec* chain, IntVec* phis, IntVec* iteration,
                                  IntVec* merged, const unsigned char* variant, int factor)
{
	int cursor;
	int copy;
	int* map;
	int* next;

	intvec_clear(merged);
	for (cursor = 0; cursor < chain->count; cursor += 1)
	{
		IntVec* list = &function->blocks[chain->data[cursor]].instructions;
		int moved;
		for (moved = 0; moved < list->count - 1; moved += 1)
		{
			intvec_push(merged, list->data[moved]);
			function->insts[list->data[moved]].block = counter->latch;
		}
		if (chain->data[cursor] == counter->latch) intvec_push(merged, list->data[list->count - 1]);
		else
		{
			list->data[0] = list->data[list->count - 1];
			list->count = 1;
		}
	}
	intvec_clear(&function->blocks[counter->latch].instructions);
	for (cursor = 0; cursor < merged->count; cursor += 1)
	{
		intvec_push(&function->blocks[counter->latch].instructions, merged->data[cursor]);
	}

	map = (int*)xmalloc(sizeof(int) * (size_t)function->inst_count);
	next = (int*)xmalloc(sizeof(int) * (size_t)(phis->count > 0 ? phis->count : 1));
	for (cursor = 0; cursor < function->inst_count; cursor += 1) map[cursor] = cursor;
	for (copy = 1; copy <= factor; copy += 1)
	{
		for (cursor = 0; cursor < phis->count; cursor += 1)
		{
			int phi = phis->data[cursor];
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
		for (cursor = 0; cursor < phis->count; cursor += 1) map[phis->data[cursor]] = next[cursor];
		for (cursor = 0; cursor < iteration->count; cursor += 1)
		{
			int id = iteration->data[cursor];
			if (variant[id]) map[id] = copy_renamed(function, counter->latch, id, map);
		}
	}
	xfree(next);
	xfree(map);
}

static int can_unroll_with_remainder(IrFunc* function, Counter* counter, IntVec* body_insts, int bound,
                                     int header_extra)
{
	int bound_block = function->insts[bound].block;
	int cursor;
	if (header_extra > 1) return 0;
	if (bound_block == IR_NONE || (bound_block < counter->body_size && counter->body[bound_block])) return 0;

	/* Every operand of body_insts must be defined outside the loop,
	   in phis, or earlier in body_insts (not in the header). */
	for (cursor = 0; cursor < body_insts->count; cursor += 1)
	{
		int id = body_insts->data[cursor];
		int arg;
		for (arg = 0; arg < ir_arg_count(function, id); arg += 1)
		{
			int op = ir_arg(function, id, arg);
			if (op == IR_NONE) continue;
			if (function->insts[op].block == counter->header && function->insts[op].op != IR_PHI) return 0;
		}
	}
	return 1;
}

static void emit_unrolled_preloop(IrFunc* function, Counter* counter, IntVec* phis, IntVec* body_insts,
                                  const unsigned char* variant, int test_id, IrOp test_op, int bound)
{
	int orig_inst_count = function->inst_count;
	int guard = ir_block_new(function, "unroll.guard");
	int u_header = ir_block_new(function, "unroll.header");
	int u_body = ir_block_new(function, "unroll.body");
	IrBlock* pre = &function->blocks[counter->preheader];
	IrInst* pre_term = &function->insts[pre->instructions.data[pre->instructions.count - 1]];
	IrType ctype = (IrType)function->insts[counter->phi].type;
	IrType test_type = (IrType)function->insts[test_id].type;
	int ok_val;
	int diff;
	int mask_c;
	int aligned;
	int raw_bound;
	int main_bound;
	int* u_phis = (int*)xmalloc(sizeof(int) * (size_t)(phis->count > 0 ? phis->count : 1));
	int u_counter = IR_NONE;
	int u_cond;
	int* map;
	int* next;
	int cursor;
	int copy;

	if (pre_term->target0 == counter->header) pre_term->target0 = guard;
	if (pre_term->target1 == counter->header) pre_term->target1 = guard;

	ok_val = ir_emit(function, guard, test_op, test_type, counter->init, bound, IR_NONE);
	diff = ir_emit(function, guard, IR_SUB, ctype, bound, counter->init, IR_NONE);
	mask_c = ir_emit_const(function, guard, ctype, -4LL);
	aligned = ir_emit(function, guard, IR_AND, ctype, diff, mask_c, IR_NONE);
	raw_bound = ir_emit(function, guard, IR_ADD, ctype, counter->init, aligned, IR_NONE);
	main_bound = ir_emit(function, guard, IR_SELECT, ctype, ok_val, raw_bound, counter->init);
	ir_emit_jump(function, guard, u_header);

	for (cursor = 0; cursor < phis->count; cursor += 1)
	{
		int phi = phis->data[cursor];
		int init_val = phi_input_from(function, phi, counter->preheader);
		int pairs[4];
		int input;
		pairs[0] = guard;
		pairs[1] = init_val;
		pairs[2] = u_body;
		pairs[3] = IR_NONE;
		u_phis[cursor] = ir_emit_phi(function, u_header, (IrType)function->insts[phi].type, pairs, 2);
		if (phi == counter->phi) u_counter = u_phis[cursor];
		for (input = 0; input < ir_arg_count(function, phi); input += 1)
		{
			if (ir_phi_pred(function, phi, input) == counter->preheader)
			{
				ir_phi_set_pred(function, phi, input, u_header);
				ir_set_arg(function, phi, input, u_phis[cursor]);
			}
		}
	}
	u_cond = ir_emit(function, u_header, test_op, test_type, u_counter, main_bound, IR_NONE);
	ir_emit_branch(function, u_header, u_cond, u_body, counter->header);
	ir_emit_jump(function, u_body, u_header);

	map = (int*)xmalloc(sizeof(int) * (size_t)orig_inst_count);
	next = (int*)xmalloc(sizeof(int) * (size_t)(phis->count > 0 ? phis->count : 1));
	for (cursor = 0; cursor < orig_inst_count; cursor += 1) map[cursor] = cursor;
	for (cursor = 0; cursor < phis->count; cursor += 1) map[phis->data[cursor]] = u_phis[cursor];
	for (copy = 0; copy < 4; copy += 1)
	{
		for (cursor = 0; cursor < body_insts->count; cursor += 1)
		{
			int id = body_insts->data[cursor];
			if (copy == 0 || variant[id]) map[id] = copy_renamed(function, u_body, id, map);
		}
		for (cursor = 0; cursor < phis->count; cursor += 1)
		{
			int phi = phis->data[cursor];
			int latch_val = phi_input_from(function, phi, counter->latch);
			next[cursor] = latch_val != IR_NONE ? map[latch_val] : u_phis[cursor];
		}
		if (copy < 3)
		{
			for (cursor = 0; cursor < phis->count; cursor += 1) map[phis->data[cursor]] = next[cursor];
		}
		else
		{
			for (cursor = 0; cursor < phis->count; cursor += 1) ir_set_arg(function, u_phis[cursor], 1, next[cursor]);
		}
	}
	xfree(next);
	xfree(map);
	xfree(u_phis);
}

static void unroll_loops(IrFunc* function, int limit, const unsigned char* skip_headers, int skip_count)
{
	Counter* counters;
	int counter_count;
	int index;
	IntVec iteration;
	IntVec body_insts;
	IntVec phis;
	IntVec chain;
	IntVec merged;
	ir_analyze(function);
	/* Addresses the strength reduction replaced would otherwise be copied too. */
	ir_remove_dead_code(function);
	counter_count = find_counters(function, &counters);
	intvec_init(&iteration);
	intvec_init(&body_insts);
	intvec_init(&phis);
	intvec_init(&chain);
	intvec_init(&merged);
	for (index = 0; index < counter_count; index += 1)
	{
		Counter* counter = &counters[index];
		IntVec* header = &function->blocks[counter->header].instructions;
		int branch = header->data[header->count - 1];
		int test_id = function->insts[branch].arg0;
		IrOp test_op = (IrOp)function->insts[test_id].op;
		int bound = function->insts[test_id].arg1;
		int block = function->insts[branch].target0;
		int blocks = 1;
		int loop_blocks = 0;
		int size = 0;
		int shaped = block != counter->header;
		int const_trips = function->insts[counter->init].op == IR_CONST && function->insts[bound].op == IR_CONST;
		int factor = 1;
		int cursor;
		unsigned char* variant;
		unsigned long long trips = 0;
		if (skip_headers != NULL && counter->header < skip_count && skip_headers[counter->header]) continue;
		if (const_trips)
		{
			if (counter->high < counter->low) continue;
			trips = ((unsigned long long)counter->high - (unsigned long long)counter->low) /
			            (unsigned long long)counter->step +
			        1ull;
		}

		intvec_clear(&iteration);
		intvec_clear(&body_insts);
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
			if (block >= counter->body_size || !counter->body[block] || function->blocks[block].preds.count != 1 ||
			    list->count == 0 || blocks > counter->body_size)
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
				intvec_push(&body_insts, list->data[cursor]);
			}
			intvec_push(&chain, block);
			blocks += 1;
			block = function->insts[last].target0;
		}
		for (cursor = 0; cursor < counter->body_size; cursor += 1) loop_blocks += counter->body[cursor];
		if (!shaped || loop_blocks != blocks) continue;

		/* What depends on the phis, or touches memory, differs between copies. */
		variant = (unsigned char*)xcalloc((size_t)function->inst_count, 1);
		for (cursor = 0; cursor < phis.count; cursor += 1) variant[phis.data[cursor]] = 1;
		for (cursor = 0; cursor < iteration.count; cursor += 1)
		{
			int id = iteration.data[cursor];
			int count = ir_arg_count(function, id);
			int argument;
			int depends = !ir_inst_is_pure(function, id);
			for (argument = 0; argument < count; argument += 1)
			{
				int value = ir_arg(function, id, argument);
				if (value != IR_NONE && variant[value]) depends = 1;
			}
			variant[id] = (unsigned char)depends;
			size += depends;
		}
		if (const_trips)
		{
			for (factor = 8; factor > 1; factor /= 2)
			{
				if (trips % (unsigned long long)factor == 0 && size * factor <= limit) break;
			}
		}
		if (const_trips && factor >= 2)
		{
			unroll_exact_multiple(function, counter, &chain, &phis, &iteration, &merged, variant, factor);
			xfree(variant);
			continue;
		}

		/* Dynamic or non-multiple trip count: 4x unrolled pre-loop feeding
		   the original loop as its 0..3 iteration remainder. */
		if (counter->step == 1 && (test_op == IR_SLT || test_op == IR_ULT) && size > 0 && size * 4 <= limit &&
		    (!const_trips || trips >= 8) &&
		    can_unroll_with_remainder(function, counter, &body_insts, bound, iteration.count - body_insts.count))
		{
			emit_unrolled_preloop(function, counter, &phis, &body_insts, variant, test_id, test_op, bound);
		}
		xfree(variant);
	}
	intvec_free(&merged);
	intvec_free(&chain);
	intvec_free(&phis);
	intvec_free(&body_insts);
	intvec_free(&iteration);
	for (index = 0; index < counter_count; index += 1) xfree(counters[index].body);
	xfree(counters);
	ir_analyze(function);
}

/* ------------------------------------------------------------------ driver */

static int value_is_pure(IrFunc* function, int id)
{
	IrOp op = (IrOp)function->insts[id].op;
	if (op == IR_PHI || op == IR_ARG) return 0;
	return ir_inst_is_pure(function, id) && function->insts[id].type != IRT_VOID;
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
	forward_loads(function);
	if (options->thread_jumps) thread_jumps(function);
	if (options->if_convert) if_convert(function);
	{
		unsigned char* skip_unroll = NULL;
		int skip_unroll_count = 0;
		if (options->vectorize_sse2) vectorize_loops(function, &skip_unroll, &skip_unroll_count);
		if (options->reduce_strength) reduce_strength(function);
		if (options->unroll_limit > 0) unroll_loops(function, options->unroll_limit, skip_unroll, skip_unroll_count);
		xfree(skip_unroll);
	}
	forward_loads(function);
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
		xfree(earliest_of);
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
				if (early)
				{
					for (argument = count - 1; argument >= 0; argument -= 1)
					{
						int operand = ir_arg(function, id, argument);
						if (operand != IR_NONE) intvec_push(&pending, operand);
					}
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
		fold_branches(function);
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
	xfree(use_blocks);
	xfree(placement.block_of);
	xfree(placement.pinned);
	intvec_free(&rebuilder.created);
	xfree(rebuilder.materialised);
	xfree(extraction.class_cost);
	xfree(extraction.class_node);
	xfree(extraction.class_phi_depth);
	xfree(extraction.class_phi_latency);
	xfree(optimiser.class_of_value);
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

/* Whether a function has instructions a processor may lack. Such a function is
   only inlined into another one: elsewhere the call may be guarded by a check
   of the processor, and its instructions could move above that. */
static int uses_intrinsics(IrFunc* function)
{
	int id;
	for (id = 0; id < function->inst_count; id += 1)
	{
		if (function->insts[id].op == IR_VEC || ir_type_size((IrType)function->insts[id].type) > 16) return 1;
	}
	return 0;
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
	xfree(slot_map);
	xfree(block_map);
	xfree(value_map);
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
		int caller_has_intrinsics;
		if (caller->entry == IR_NONE) continue;
		caller_has_intrinsics = uses_intrinsics(caller);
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
			if (!caller_has_intrinsics && uses_intrinsics(callee)) continue;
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

/* Makes a call to memcpy with a small constant size, or to memset clearing
   that much, the instruction that does the same. */
static void expand_block_calls(IrModule* module, IrFunc* function)
{
	int id;
	for (id = 0; id < function->inst_count; id += 1)
	{
		IrInst* inst = &function->insts[id];
		int copying;
		int args[3];
		int index;
		if (inst->op != IR_CALL || inst->block == IR_NONE || inst->symbol == NULL || inst->arg0 != IR_NONE) continue;
		copying = strcmp(inst->symbol, "memcpy") == 0;
		if (!copying && strcmp(inst->symbol, "memset") != 0) continue;
		if (inst->extra_count != 3 || defined_function(module, inst->symbol) != NULL) continue;
		for (index = 0; index < 3; index += 1) args[index] = ir_arg(function, id, index);
		if (function->insts[args[0]].type != ir_pointer_type()) continue;
		if (inst->type != IRT_VOID && inst->type != ir_pointer_type()) continue;
		if (function->insts[args[2]].op != IR_CONST) continue;
		if (function->insts[args[2]].imm < 1 || function->insts[args[2]].imm > IR_SMALL_BLOCK) continue;
		if (copying && function->insts[args[1]].type != ir_pointer_type()) continue;
		if (!copying && (function->insts[args[1]].op != IR_CONST || (function->insts[args[1]].imm & 0xff) != 0))
			continue;
		if (inst->type != IRT_VOID) replace_inst_uses(function, id, args[0]);
		inst->op = copying ? IR_MEMCPY : IR_MEMSET;
		inst->type = IRT_VOID;
		inst->symbol = NULL;
		inst->arg0 = args[0];
		inst->arg1 = args[1];
		inst->imm = function->insts[args[2]].imm;
		inst->extra_count = 0;
	}
}

void opt_module(IrModule* module, const OptOptions* options, OptStats* stats)
{
	IrFunc* function;
	if (options->level > 0 && options->expand_blocks)
	{
		for (function = module->functions; function != NULL; function = function->next)
			expand_block_calls(module, function);
	}
	if (options->level > 0 && options->inline_limit > 0) inline_module(module, options);
	for (function = module->functions; function != NULL; function = function->next)
	{
		opt_function(function, options, stats);
	}
}
