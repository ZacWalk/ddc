#ifndef DDC_OPT_H
#define DDC_OPT_H

#include "ir.h"

typedef struct
{
	int level;                 /* 0 disables the optimiser */
	int max_nodes;             /* e-graph node budget per function */
	int node_growth;           /* and per node a function starts with; 0 leaves only max_nodes */
	int max_iterations;        /* saturation rounds */
	int inline_limit;          /* instructions a callee may have to be inlined; 0 disables inlining */
	int expand_blocks;         /* do small memcpy and memset calls in place */
	int thread_jumps;          /* send a jump past a branch whose outcome it decides */
	int if_convert;            /* turn small pure diamonds/triangles into IR_SELECT (cmov on win64) */
	int reduce_strength;       /* turn array addresses in counted loops into pointers that step */
	int divide_by_multiplying; /* rewrite 32-bit division by a constant as 64-bit multiplication */
	int unroll_limit;          /* instructions the copies of an unrolled loop may total; 0 disables unrolling */
	int vectorize_sse2;        /* opt-in (-msse2) 128-bit SSE2 loop vectorisation on win64 */
} OptOptions;

typedef struct
{
	int functions;
	int egraph_nodes;
	int egraph_classes;
	int iterations;
	int saturated;
	int instructions_before;
	int instructions_after;
	long long cost_before;
	long long cost_after;
} OptStats;

void opt_defaults(OptOptions* options, int level);
void opt_function(IrFunc* function, const OptOptions* options, OptStats* stats);
void opt_module(IrModule* module, const OptOptions* options, OptStats* stats);

/* Modelled cost of a single operation on the target microarchitecture. */
int opt_op_cost(IrOp op, IrType type);
/* Total modelled cost of a function, weighted by loop depth. */
long long opt_function_cost(IrFunc* function);

#endif
