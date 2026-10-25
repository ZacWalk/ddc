#ifndef DDC_OPT_H
#define DDC_OPT_H

#include "ir.h"

typedef struct {
    int level;          /* 0 disables the optimiser */
    int max_nodes;      /* e-graph node budget per function */
    int max_iterations; /* saturation rounds */
} OptOptions;

typedef struct {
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

void opt_defaults(OptOptions *options, int level);
void opt_function(IrFunc *function, const OptOptions *options, OptStats *stats);
void opt_module(IrModule *module, const OptOptions *options, OptStats *stats);

/* Modelled cost of a single operation on the target microarchitecture. */
int opt_op_cost(IrOp op, IrType type);
/* Total modelled cost of a function, weighted by loop depth. */
long long opt_function_cost(IrFunc *function);

#endif
