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
        which subsumes loop invariant code motion and partial redundancy. */
#include "opt.h"

#include "egraph.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void opt_defaults(OptOptions *options, int level) {
    memset(options, 0, sizeof(*options));
    options->level = level;
    options->max_nodes = level >= 3 ? 400000 : 120000;
    options->max_iterations = level >= 3 ? 30 : 12;
}

/* ------------------------------------------------------------- cost  model */

/* Latencies and issue costs approximate AMD Zen 3. The absolute numbers matter
   less than their ratios, which is what extraction compares. */
int opt_op_cost(IrOp op, IrType type) {
    int wide = ir_type_size(type) > 4;
    switch (op) {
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

long long opt_function_cost(IrFunc *function) {
    long long total = 0;
    int index;
    for (index = 0; index < function->rpo.count; index += 1) {
        int block = function->rpo.data[index];
        int depth = function->blocks[block].loop_depth;
        long long weight = 1;
        int cursor;
        int step;
        for (step = 0; step < depth && step < 6; step += 1) weight *= 8;
        for (cursor = 0; cursor < function->blocks[block].instructions.count; cursor += 1) {
            int id = function->blocks[block].instructions.data[cursor];
            IrInst *inst = &function->insts[id];
            total += weight * opt_op_cost((IrOp)inst->op, (IrType)inst->type);
        }
    }
    return total;
}

/* ------------------------------------------------------------------- rules */

typedef struct {
    EGraph graph;
    IrFunc *func;
    int *class_of_value; /* IR instruction id -> e-class, or EG_NO_CLASS */
    int *value_of_node;  /* opaque e-node -> IR instruction id */
    const OptOptions *options;
} Optimiser;

static int class_type(Optimiser *opt, int class_id) {
    return opt->graph.classes[egraph_find(&opt->graph, class_id)].type;
}

static int add_node(Optimiser *opt, IrOp op, IrType type, int a, int b) {
    int children[2];
    children[0] = a;
    children[1] = b;
    return egraph_add(&opt->graph, (unsigned short)op, type, children, b >= 0 ? 2 : 1, 0, NULL);
}

static int add_constant(Optimiser *opt, IrType type, long long value) {
    return egraph_add_constant(&opt->graph, type, value);
}

static int is_constant(Optimiser *opt, int class_id, long long *value) {
    return egraph_class_is_constant(&opt->graph, class_id, value);
}

static int power_of_two_log(unsigned long long value) {
    int shift = 0;
    if (value == 0 || (value & (value - 1)) != 0) return -1;
    while ((value >> shift) != 1) shift += 1;
    return shift;
}

/* Applies every rewrite whose left hand side matches this node. Each match adds
   the right hand side to the graph and unions it with the node's class. */
static void apply_rules(Optimiser *opt, int node_id) {
    EGraph *graph = &opt->graph;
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

    switch (node.op) {
    case IR_ADD:
        /* Commutativity keeps the mirrored form available to later rules. */
        egraph_union(graph, owner, add_node(opt, IR_ADD, type, b, a));
        if (has_b && constant_b == 0) egraph_union(graph, owner, a);
        if (has_a && constant_a == 0) egraph_union(graph, owner, b);
        if (a == b) {
            egraph_union(graph, owner,
                         add_node(opt, IR_SHL, type, a, add_constant(opt, type, 1)));
        }
        /* (x + c1) + c2 -> x + (c1 + c2) */
        if (has_b) {
            int inner = egraph_find_node(graph, a, IR_ADD);
            if (inner >= 0) {
                int x = egraph_find(graph, graph->nodes[inner].children[0]);
                int y = egraph_find(graph, graph->nodes[inner].children[1]);
                long long inner_constant;
                if (is_constant(opt, y, &inner_constant)) {
                    egraph_union(graph, owner,
                                 add_node(opt, IR_ADD, type, x,
                                          add_constant(opt, type, inner_constant + constant_b)));
                }
            }
        }
        /* x + (-y) -> x - y */
        {
            int negated = egraph_find_node(graph, b, IR_NEG);
            if (negated >= 0) {
                egraph_union(graph, owner,
                             add_node(opt, IR_SUB, type, a,
                                      egraph_find(graph, graph->nodes[negated].children[0])));
            }
        }
        /* (a * x) + (b * x) -> (a + b) * x  */
        {
            int left_mul = egraph_find_node(graph, a, IR_MUL);
            int right_mul = egraph_find_node(graph, b, IR_MUL);
            if (left_mul >= 0 && right_mul >= 0) {
                int la = egraph_find(graph, graph->nodes[left_mul].children[0]);
                int lb = egraph_find(graph, graph->nodes[left_mul].children[1]);
                int ra = egraph_find(graph, graph->nodes[right_mul].children[0]);
                int rb = egraph_find(graph, graph->nodes[right_mul].children[1]);
                if (la == ra) {
                    egraph_union(graph, owner,
                                 add_node(opt, IR_MUL, type, la, add_node(opt, IR_ADD, type, lb, rb)));
                }
                if (lb == rb) {
                    egraph_union(graph, owner,
                                 add_node(opt, IR_MUL, type, lb, add_node(opt, IR_ADD, type, la, ra)));
                }
            }
            /* (x * c) + x -> x * (c + 1) */
            if (left_mul >= 0) {
                int la = egraph_find(graph, graph->nodes[left_mul].children[0]);
                int lb = egraph_find(graph, graph->nodes[left_mul].children[1]);
                long long factor;
                if (la == b && is_constant(opt, lb, &factor)) {
                    egraph_union(graph, owner,
                                 add_node(opt, IR_MUL, type, b, add_constant(opt, type, factor + 1)));
                }
                if (lb == b && is_constant(opt, la, &factor)) {
                    egraph_union(graph, owner,
                                 add_node(opt, IR_MUL, type, b, add_constant(opt, type, factor + 1)));
                }
            }
        }
        /* Associativity: (x + y) + z -> x + (y + z) */
        {
            int inner = egraph_find_node(graph, a, IR_ADD);
            if (inner >= 0) {
                int x = egraph_find(graph, graph->nodes[inner].children[0]);
                int y = egraph_find(graph, graph->nodes[inner].children[1]);
                egraph_union(graph, owner,
                             add_node(opt, IR_ADD, type, x, add_node(opt, IR_ADD, type, y, b)));
            }
        }
        break;

    case IR_SUB:
        if (a == b) egraph_union(graph, owner, add_constant(opt, type, 0));
        if (has_b && constant_b == 0) egraph_union(graph, owner, a);
        if (has_a && constant_a == 0) {
            egraph_union(graph, owner, add_node(opt, IR_NEG, type, b, EG_NO_CLASS));
        }
        /* x - c -> x + (-c) lets the addition rules take over. */
        if (has_b) {
            egraph_union(graph, owner,
                         add_node(opt, IR_ADD, type, a, add_constant(opt, type, -constant_b)));
        }
        /* (x + y) - y -> x  and  (x + y) - x -> y */
        {
            int inner = egraph_find_node(graph, a, IR_ADD);
            if (inner >= 0) {
                int x = egraph_find(graph, graph->nodes[inner].children[0]);
                int y = egraph_find(graph, graph->nodes[inner].children[1]);
                if (y == b) egraph_union(graph, owner, x);
                if (x == b) egraph_union(graph, owner, y);
            }
        }
        /* (x * c) - x -> x * (c - 1) */
        {
            int inner = egraph_find_node(graph, a, IR_MUL);
            if (inner >= 0) {
                int x = egraph_find(graph, graph->nodes[inner].children[0]);
                int y = egraph_find(graph, graph->nodes[inner].children[1]);
                long long factor;
                if (x == b && is_constant(opt, y, &factor)) {
                    egraph_union(graph, owner,
                                 add_node(opt, IR_MUL, type, b, add_constant(opt, type, factor - 1)));
                }
                if (y == b && is_constant(opt, x, &factor)) {
                    egraph_union(graph, owner,
                                 add_node(opt, IR_MUL, type, b, add_constant(opt, type, factor - 1)));
                }
            }
        }
        break;

    case IR_MUL:
        egraph_union(graph, owner, add_node(opt, IR_MUL, type, b, a));
        if (has_b && constant_b == 0) egraph_union(graph, owner, add_constant(opt, type, 0));
        if (has_b && constant_b == 1) egraph_union(graph, owner, a);
        if (has_b && constant_b == -1) {
            egraph_union(graph, owner, add_node(opt, IR_NEG, type, a, EG_NO_CLASS));
        }
        if (has_b) {
            int shift = power_of_two_log((unsigned long long)constant_b);
            if (shift > 0 && shift < bits) {
                egraph_union(graph, owner,
                             add_node(opt, IR_SHL, type, a, add_constant(opt, type, shift)));
            }
            /* x * (2^k + 1) -> (x << k) + x, which the backend folds into lea. */
            if (constant_b > 2) {
                int plus = power_of_two_log((unsigned long long)(constant_b - 1));
                int minus = power_of_two_log((unsigned long long)(constant_b + 1));
                if (plus > 0 && plus < bits) {
                    egraph_union(graph, owner,
                                 add_node(opt, IR_ADD, type,
                                          add_node(opt, IR_SHL, type, a,
                                                   add_constant(opt, type, plus)),
                                          a));
                }
                if (minus > 0 && minus < bits) {
                    egraph_union(graph, owner,
                                 add_node(opt, IR_SUB, type,
                                          add_node(opt, IR_SHL, type, a,
                                                   add_constant(opt, type, minus)),
                                          a));
                }
            }
        }
        /* (x * c1) * c2 -> x * (c1 * c2) */
        if (has_b) {
            int inner = egraph_find_node(graph, a, IR_MUL);
            if (inner >= 0) {
                int x = egraph_find(graph, graph->nodes[inner].children[0]);
                int y = egraph_find(graph, graph->nodes[inner].children[1]);
                long long inner_constant;
                if (is_constant(opt, y, &inner_constant)) {
                    egraph_union(graph, owner,
                                 add_node(opt, IR_MUL, type, x,
                                          add_constant(opt, type, inner_constant * constant_b)));
                }
            }
        }
        /* x * (y + z) -> x*y + x*z */
        {
            int sum = egraph_find_node(graph, b, IR_ADD);
            if (sum >= 0) {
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
        if (has_b) {
            int shift = power_of_two_log((unsigned long long)constant_b);
            if (shift > 0 && shift < bits) {
                egraph_union(graph, owner,
                             add_node(opt, IR_SHR, type, a, add_constant(opt, type, shift)));
            }
        }
        break;

    case IR_SDIV:
        if (has_b && constant_b == 1) egraph_union(graph, owner, a);
        if (has_b && constant_b == -1) {
            egraph_union(graph, owner, add_node(opt, IR_NEG, type, a, EG_NO_CLASS));
        }
        break;

    case IR_UREM:
        if (has_b) {
            int shift = power_of_two_log((unsigned long long)constant_b);
            if (shift > 0 && shift < bits) {
                egraph_union(graph, owner,
                             add_node(opt, IR_AND, type, a,
                                      add_constant(opt, type, constant_b - 1)));
            }
            if (constant_b == 1) egraph_union(graph, owner, add_constant(opt, type, 0));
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
            if (inner >= 0) {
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
            if (left_and >= 0 && right_and >= 0) {
                int la = egraph_find(graph, graph->nodes[left_and].children[0]);
                int lb = egraph_find(graph, graph->nodes[left_and].children[1]);
                int ra = egraph_find(graph, graph->nodes[right_and].children[0]);
                int rb = egraph_find(graph, graph->nodes[right_and].children[1]);
                if (la == ra) {
                    egraph_union(graph, owner,
                                 add_node(opt, IR_AND, type, la, add_node(opt, IR_OR, type, lb, rb)));
                }
            }
            /* x | (x & y) -> x */
            if (right_and >= 0) {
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
        if (has_b && constant_b == -1) {
            egraph_union(graph, owner, add_node(opt, IR_NOT, type, a, EG_NO_CLASS));
        }
        break;

    case IR_SHL:
        if (has_b && constant_b == 0) egraph_union(graph, owner, a);
        /* (x << c1) << c2 -> x << (c1 + c2) */
        if (has_b) {
            int inner = egraph_find_node(graph, a, IR_SHL);
            if (inner >= 0) {
                int x = egraph_find(graph, graph->nodes[inner].children[0]);
                int y = egraph_find(graph, graph->nodes[inner].children[1]);
                long long inner_constant;
                if (is_constant(opt, y, &inner_constant) && inner_constant + constant_b < bits) {
                    egraph_union(graph, owner,
                                 add_node(opt, IR_SHL, type, x,
                                          add_constant(opt, type, inner_constant + constant_b)));
                }
            }
            if (constant_b > 0 && constant_b < bits) {
                egraph_union(graph, owner,
                             add_node(opt, IR_MUL, type, a,
                                      add_constant(opt, type, 1LL << constant_b)));
            }
        }
        break;

    case IR_SHR:
    case IR_SAR:
        if (has_b && constant_b == 0) egraph_union(graph, owner, a);
        break;

    case IR_NEG: {
        int inner = egraph_find_node(graph, a, IR_NEG);
        if (inner >= 0) egraph_union(graph, owner, egraph_find(graph, graph->nodes[inner].children[0]));
        /* -(x - y) -> y - x */
        inner = egraph_find_node(graph, a, IR_SUB);
        if (inner >= 0) {
            egraph_union(graph, owner,
                         add_node(opt, IR_SUB, type,
                                  egraph_find(graph, graph->nodes[inner].children[1]),
                                  egraph_find(graph, graph->nodes[inner].children[0])));
        }
        egraph_union(graph, owner, add_node(opt, IR_SUB, type, add_constant(opt, type, 0), a));
        break;
    }

    case IR_NOT: {
        int inner = egraph_find_node(graph, a, IR_NOT);
        if (inner >= 0) egraph_union(graph, owner, egraph_find(graph, graph->nodes[inner].children[0]));
        egraph_union(graph, owner, add_node(opt, IR_XOR, type, a, add_constant(opt, class_type(opt, a), -1)));
        break;
    }

    case IR_EQ:
    case IR_NE:
        egraph_union(graph, owner, add_node(opt, (IrOp)node.op, type, b, a));
        if (a == b) {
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
        if (has_a) {
            int chosen = constant_a != 0 ? egraph_find(graph, node.children[1])
                                         : egraph_find(graph, node.children[2]);
            egraph_union(graph, owner, chosen);
        }
        if (node.child_count == 3 &&
            egraph_find(graph, node.children[1]) == egraph_find(graph, node.children[2])) {
            egraph_union(graph, owner, egraph_find(graph, node.children[1]));
        }
        break;

    default: break;
    }

    /* Whenever a class is known to be constant, make the constant available. */
    if (graph->classes[owner].has_const) {
        egraph_union(graph, owner, add_constant(opt, type, graph->classes[owner].const_value));
    }
}

static int saturate(Optimiser *opt, int *saturated_out) {
    int iteration;
    for (iteration = 0; iteration < opt->options->max_iterations; iteration += 1) {
        int before_nodes = opt->graph.node_count;
        int before_merges = opt->graph.merges;
        int snapshot = opt->graph.node_count;
        int index;
        for (index = 0; index < snapshot; index += 1) apply_rules(opt, index);
        egraph_rebuild(&opt->graph);
        if (opt->graph.node_count == before_nodes && opt->graph.merges == before_merges) {
            if (saturated_out != NULL) *saturated_out = 1;
            return iteration + 1;
        }
        if (opt->graph.node_count >= opt->graph.node_limit) return iteration + 1;
    }
    return opt->options->max_iterations;
}

/* -------------------------------------------------------------- extraction */

#define COST_INFINITE 0x3fffffffLL

typedef struct {
    long long *class_cost;
    int *class_node;
} Extraction;

static void extract_best(Optimiser *opt, Extraction *extraction) {
    EGraph *graph = &opt->graph;
    int changed = 1;
    int rounds = 0;
    int index;

    extraction->class_cost = (long long *)xmalloc(sizeof(long long) * (size_t)(graph->class_count > 0 ? graph->class_count : 1));
    extraction->class_node = (int *)xmalloc(sizeof(int) * (size_t)(graph->class_count > 0 ? graph->class_count : 1));
    for (index = 0; index < graph->class_count; index += 1) {
        extraction->class_cost[index] = COST_INFINITE;
        extraction->class_node[index] = -1;
    }

    while (changed && rounds < 64) {
        changed = 0;
        rounds += 1;
        for (index = 0; index < graph->node_count; index += 1) {
            ENode *node = &graph->nodes[index];
            int owner = egraph_find(graph, graph->node_class[index]);
            long long cost;
            int child;
            if (node->op == EOP_OPAQUE) {
                cost = 0;
            } else {
                cost = opt_op_cost((IrOp)node->op, (IrType)node->type);
            }
            for (child = 0; child < node->child_count; child += 1) {
                int child_class = egraph_find(graph, node->children[child]);
                long long child_cost = extraction->class_cost[child_class];
                if (child_cost >= COST_INFINITE) {
                    cost = COST_INFINITE;
                    break;
                }
                cost += child_cost;
            }
            if (cost < extraction->class_cost[owner]) {
                extraction->class_cost[owner] = cost;
                extraction->class_node[owner] = index;
                changed = 1;
            }
        }
    }
}

/* --------------------------------------------------- rebuilding into the IR */

typedef struct {
    Optimiser *opt;
    IrFunc *func;
    Extraction *extraction;
    int *materialised; /* e-class -> IR instruction id */
    IntVec created;    /* new instruction ids in topological order */
    unsigned char *is_new;
    int depth_guard;
} Rebuilder;

static int materialise(Rebuilder *rebuilder, int class_id);

static int materialise_children(Rebuilder *rebuilder, ENode *node, int *out) {
    int child;
    for (child = 0; child < node->child_count; child += 1) {
        out[child] = materialise(rebuilder, node->children[child]);
        if (out[child] == IR_NONE) return 0;
    }
    return 1;
}

static int materialise(Rebuilder *rebuilder, int class_id) {
    EGraph *graph = &rebuilder->opt->graph;
    int owner = egraph_find(graph, class_id);
    int node_id;
    ENode *node;
    int children[3];
    int id;

    if (rebuilder->materialised[owner] != IR_NONE) return rebuilder->materialised[owner];
    node_id = rebuilder->extraction->class_node[owner];
    if (node_id < 0) return IR_NONE;
    node = &graph->nodes[node_id];

    if (node->op == EOP_OPAQUE) {
        rebuilder->materialised[owner] = (int)node->imm;
        return (int)node->imm;
    }

    rebuilder->depth_guard += 1;
    if (rebuilder->depth_guard > 100000) {
        rebuilder->depth_guard -= 1;
        return IR_NONE;
    }
    if (!materialise_children(rebuilder, node, children)) {
        rebuilder->depth_guard -= 1;
        return IR_NONE;
    }
    rebuilder->depth_guard -= 1;

    id = ir_make(rebuilder->func, (IrOp)node->op, (IrType)node->type,
                 node->child_count > 0 ? children[0] : IR_NONE,
                 node->child_count > 1 ? children[1] : IR_NONE,
                 node->child_count > 2 ? children[2] : IR_NONE);
    rebuilder->func->insts[id].imm = node->imm;
    rebuilder->func->insts[id].symbol = node->symbol;
    rebuilder->materialised[owner] = id;
    intvec_push(&rebuilder->created, id);
    return id;
}

/* ---------------------------------------------------------------- placement */

typedef struct {
    int *block_of;   /* instruction -> block, IR_NONE when unplaced */
    unsigned char *pinned;
} Placement;

/* Latest legal block: the dominator-tree meet of every use. */
static int compute_latest(IrFunc *function, Placement *placement, int value, IntVec *use_blocks) {
    int result = IR_NONE;
    int index;
    (void)placement;
    (void)value;
    for (index = 0; index < use_blocks->count; index += 1) {
        result = result == IR_NONE ? use_blocks->data[index]
                                   : ir_dom_lca(function, result, use_blocks->data[index]);
    }
    return result;
}

/* Earliest legal block: the deepest operand definition. Computed bottom up so a
   value never floats above anything it depends on. */
static int compute_earliest(IrFunc *function, const int *earliest_of, int value) {
    int result = function->entry;
    int count = ir_arg_count(function, value);
    int index;
    for (index = 0; index < count; index += 1) {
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
static int pick_block(IrFunc *function, int earliest, int latest) {
    int best = latest;
    int cursor = latest;
    if (latest == IR_NONE) return earliest;
    while (cursor != IR_NONE) {
        if (function->blocks[cursor].loop_depth < function->blocks[best].loop_depth) best = cursor;
        if (cursor == earliest) break;
        if (cursor == function->entry) break;
        cursor = function->blocks[cursor].idom;
    }
    return best;
}

/* ---------------------------------------------------- snapshot and recovery */

typedef struct {
    IrInst *insts;
    int inst_count;
    IntVec extra;
    IntVec *block_instructions;
    int block_count;
} IrSnapshot;

static void snapshot_take(IrFunc *function, IrSnapshot *snapshot) {
    int index;
    snapshot->inst_count = function->inst_count;
    snapshot->insts = (IrInst *)xmalloc(sizeof(IrInst) * (size_t)(function->inst_count > 0 ? function->inst_count : 1));
    memcpy(snapshot->insts, function->insts, sizeof(IrInst) * (size_t)function->inst_count);
    intvec_init(&snapshot->extra);
    for (index = 0; index < function->extra.count; index += 1) {
        intvec_push(&snapshot->extra, function->extra.data[index]);
    }
    snapshot->block_count = function->block_count;
    snapshot->block_instructions = (IntVec *)xcalloc((size_t)(function->block_count > 0 ? function->block_count : 1), sizeof(IntVec));
    for (index = 0; index < function->block_count; index += 1) {
        int cursor;
        intvec_init(&snapshot->block_instructions[index]);
        for (cursor = 0; cursor < function->blocks[index].instructions.count; cursor += 1) {
            intvec_push(&snapshot->block_instructions[index],
                        function->blocks[index].instructions.data[cursor]);
        }
    }
}

static void snapshot_restore(IrFunc *function, IrSnapshot *snapshot) {
    int index;
    memcpy(function->insts, snapshot->insts, sizeof(IrInst) * (size_t)snapshot->inst_count);
    function->inst_count = snapshot->inst_count;
    intvec_clear(&function->extra);
    for (index = 0; index < snapshot->extra.count; index += 1) {
        intvec_push(&function->extra, snapshot->extra.data[index]);
    }
    for (index = 0; index < snapshot->block_count && index < function->block_count; index += 1) {
        int cursor;
        intvec_clear(&function->blocks[index].instructions);
        for (cursor = 0; cursor < snapshot->block_instructions[index].count; cursor += 1) {
            intvec_push(&function->blocks[index].instructions,
                        snapshot->block_instructions[index].data[cursor]);
        }
    }
    ir_analyze(function);
}

static void snapshot_free(IrSnapshot *snapshot) {
    int index;
    for (index = 0; index < snapshot->block_count; index += 1) {
        intvec_free(&snapshot->block_instructions[index]);
    }
    free(snapshot->block_instructions);
    intvec_free(&snapshot->extra);
    free(snapshot->insts);
}

/* Every operand must be defined in a block that dominates its use, and, within
   one block, earlier in the instruction list. Extraction merges expressions
   from unrelated blocks, so this is checked rather than assumed. */
static int verify_ssa_dominance(IrFunc *function) {
    int *block_of = (int *)xmalloc(sizeof(int) * (size_t)(function->inst_count > 0 ? function->inst_count : 1));
    int *position_of = (int *)xmalloc(sizeof(int) * (size_t)(function->inst_count > 0 ? function->inst_count : 1));
    int index;
    int ok = 1;

    for (index = 0; index < function->inst_count; index += 1) {
        block_of[index] = IR_NONE;
        position_of[index] = -1;
    }
    for (index = 0; index < function->rpo.count; index += 1) {
        int block = function->rpo.data[index];
        int cursor;
        for (cursor = 0; cursor < function->blocks[block].instructions.count; cursor += 1) {
            int id = function->blocks[block].instructions.data[cursor];
            block_of[id] = block;
            position_of[id] = cursor;
        }
    }

    for (index = 0; ok && index < function->rpo.count; index += 1) {
        int block = function->rpo.data[index];
        int cursor;
        for (cursor = 0; ok && cursor < function->blocks[block].instructions.count; cursor += 1) {
            int id = function->blocks[block].instructions.data[cursor];
            int count = ir_arg_count(function, id);
            int argument;
            for (argument = 0; argument < count; argument += 1) {
                int operand = ir_arg(function, id, argument);
                int defining;
                if (operand == IR_NONE) continue;
                defining = block_of[operand];
                if (defining == IR_NONE) {
                    ok = 0;
                    break;
                }
                if (function->insts[id].op == IR_PHI) {
                    int pred = ir_phi_pred(function, id, argument);
                    if (pred < 0 || pred >= function->block_count) {
                        ok = 0;
                        break;
                    }
                    if (!ir_dominates(function, defining, pred)) {
                        ok = 0;
                        break;
                    }
                    continue;
                }
                if (defining == block) {
                    if (position_of[operand] >= cursor) {
                        ok = 0;
                        break;
                    }
                } else if (!ir_dominates(function, defining, block)) {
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

/* ------------------------------------------------------------------ driver */

static int value_is_pure(IrFunc *function, int id) {
    IrOp op = (IrOp)function->insts[id].op;
    if (op == IR_PHI || op == IR_ARG) return 0;
    return ir_is_pure(op) && function->insts[id].type != IRT_VOID;
}

/* Inserts every pure instruction into the e-graph, bottom up. */
static int import_value(Optimiser *opt, int id, int depth) {
    IrFunc *function = opt->func;
    IrInst *inst;
    int children[3];
    int count;
    int index;

    if (id == IR_NONE) return EG_NO_CLASS;
    if (opt->class_of_value[id] != EG_NO_CLASS) return opt->class_of_value[id];
    if (depth > 4096) return EG_NO_CLASS;

    inst = &function->insts[id];
    if (!value_is_pure(function, id)) {
        int class_id = egraph_add(&opt->graph, EOP_OPAQUE, (IrType)inst->type, NULL, 0, id, NULL);
        opt->class_of_value[id] = class_id;
        return class_id;
    }

    count = ir_arg_count(function, id);
    if (count > 3) count = 3;
    for (index = 0; index < count; index += 1) {
        int operand = ir_arg(function, id, index);
        children[index] = import_value(opt, operand, depth + 1);
        if (children[index] == EG_NO_CLASS) {
            int class_id = egraph_add(&opt->graph, EOP_OPAQUE, (IrType)inst->type, NULL, 0, id, NULL);
            opt->class_of_value[id] = class_id;
            return class_id;
        }
    }
    {
        int class_id = egraph_add(&opt->graph, inst->op, (IrType)inst->type, children, count,
                                  inst->imm, inst->symbol);
        opt->class_of_value[id] = class_id;
        return class_id;
    }
}

void opt_function(IrFunc *function, const OptOptions *options, OptStats *stats) {
    Optimiser optimiser;
    Extraction extraction;
    Rebuilder rebuilder;
    Placement placement;
    IntVec *use_blocks;
    IrSnapshot snapshot;
    int rolled_back = 0;
    int index;
    int original_count;

    if (options->level <= 0) return;
    ir_analyze(function);
    if (function->rpo.count == 0) return;
    snapshot_take(function, &snapshot);

    original_count = function->inst_count;
    if (stats != NULL) {
        stats->functions += 1;
        stats->cost_before += opt_function_cost(function);
        for (index = 0; index < function->rpo.count; index += 1) {
            stats->instructions_before +=
                function->blocks[function->rpo.data[index]].instructions.count;
        }
    }

    memset(&optimiser, 0, sizeof(optimiser));
    optimiser.func = function;
    optimiser.options = options;
    egraph_init(&optimiser.graph, options->max_nodes);
    optimiser.class_of_value = (int *)xmalloc(sizeof(int) * (size_t)original_count);
    for (index = 0; index < original_count; index += 1) optimiser.class_of_value[index] = EG_NO_CLASS;

    /* Import the operands of everything that stays pinned. */
    for (index = 0; index < function->rpo.count; index += 1) {
        int block = function->rpo.data[index];
        int cursor;
        for (cursor = 0; cursor < function->blocks[block].instructions.count; cursor += 1) {
            int id = function->blocks[block].instructions.data[cursor];
            int count = ir_arg_count(function, id);
            int argument;
            if (value_is_pure(function, id)) {
                import_value(&optimiser, id, 0);
                continue;
            }
            for (argument = 0; argument < count; argument += 1) {
                import_value(&optimiser, ir_arg(function, id, argument), 0);
            }
        }
    }
    egraph_rebuild(&optimiser.graph);

    {
        int saturated = 0;
        int iterations = saturate(&optimiser, &saturated);
        if (stats != NULL) {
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
    rebuilder.materialised = (int *)xmalloc(sizeof(int) * (size_t)(optimiser.graph.class_count > 0 ? optimiser.graph.class_count : 1));
    for (index = 0; index < optimiser.graph.class_count; index += 1) rebuilder.materialised[index] = IR_NONE;
    intvec_init(&rebuilder.created);

    /* Pinned instructions keep their operands, but each operand is replaced by
       the cheapest equivalent expression. */
    for (index = 0; index < function->rpo.count; index += 1) {
        int block = function->rpo.data[index];
        int cursor;
        for (cursor = 0; cursor < function->blocks[block].instructions.count; cursor += 1) {
            int id = function->blocks[block].instructions.data[cursor];
            int count;
            int argument;
            if (value_is_pure(function, id)) continue;
            count = ir_arg_count(function, id);
            for (argument = 0; argument < count; argument += 1) {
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
    placement.block_of = (int *)xmalloc(sizeof(int) * (size_t)function->inst_count);
    placement.pinned = (unsigned char *)xcalloc((size_t)function->inst_count, 1);
    for (index = 0; index < function->inst_count; index += 1) placement.block_of[index] = IR_NONE;
    for (index = 0; index < function->rpo.count; index += 1) {
        int block = function->rpo.data[index];
        int cursor;
        for (cursor = 0; cursor < function->blocks[block].instructions.count; cursor += 1) {
            int id = function->blocks[block].instructions.data[cursor];
            placement.block_of[id] = block;
            placement.pinned[id] = 1;
        }
    }

    use_blocks = (IntVec *)xcalloc((size_t)function->inst_count, sizeof(IntVec));
    for (index = 0; index < function->inst_count; index += 1) intvec_init(&use_blocks[index]);
    for (index = 0; index < function->rpo.count; index += 1) {
        int block = function->rpo.data[index];
        int cursor;
        for (cursor = 0; cursor < function->blocks[block].instructions.count; cursor += 1) {
            int id = function->blocks[block].instructions.data[cursor];
            int count = ir_arg_count(function, id);
            int argument;
            for (argument = 0; argument < count; argument += 1) {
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
        int *earliest_of = (int *)xmalloc(sizeof(int) * (size_t)function->inst_count);
        for (index = 0; index < function->inst_count; index += 1) {
            earliest_of[index] = placement.pinned[index] ? placement.block_of[index] : IR_NONE;
        }
        for (index = 0; index < rebuilder.created.count; index += 1) {
            int id = rebuilder.created.data[index];
            earliest_of[id] = compute_earliest(function, earliest_of, id);
        }
        for (index = rebuilder.created.count - 1; index >= 0; index -= 1) {
            int id = rebuilder.created.data[index];
            int latest = compute_latest(function, &placement, id, &use_blocks[id]);
            int earliest = earliest_of[id];
            int chosen;
            int count;
            int argument;
            if (latest == IR_NONE) {
                placement.block_of[id] = earliest;
                continue;
            }
            chosen = ir_dominates(function, earliest, latest) ? pick_block(function, earliest, latest)
                                                             : earliest;
            placement.block_of[id] = chosen;
            count = ir_arg_count(function, id);
            for (argument = 0; argument < count; argument += 1) {
                int operand = ir_arg(function, id, argument);
                if (operand == IR_NONE) continue;
                intvec_push_unique(&use_blocks[operand], chosen);
            }
        }
        free(earliest_of);
    }

    /* Emit the new instructions into their blocks, each one just before the
       first pinned consumer, so dependencies stay in order. Anything still
       unplaced at the end of a block is flushed before the terminator. */
    {
        unsigned char *emitted = (unsigned char *)xcalloc((size_t)function->inst_count, 1);
        IntVec rebuilt;
        IntVec pending;
        intvec_init(&rebuilt);
        intvec_init(&pending);
        for (index = 0; index < function->inst_count; index += 1) {
            emitted[index] = placement.pinned[index];
        }
        for (index = 0; index < function->rpo.count; index += 1) {
            int block = function->rpo.data[index];
            int cursor;
            int pinned_count = function->blocks[block].instructions.count;
            intvec_clear(&rebuilt);
            for (cursor = 0; cursor < pinned_count; cursor += 1) {
                int id = function->blocks[block].instructions.data[cursor];
                int count = ir_arg_count(function, id);
                int argument;
                intvec_clear(&pending);
                if (cursor == pinned_count - 1) {
                    /* Before the terminator, flush anything assigned here whose
                       only consumers live in other blocks. */
                    int leftover;
                    for (leftover = 0; leftover < rebuilder.created.count; leftover += 1) {
                        int candidate = rebuilder.created.data[leftover];
                        if (emitted[candidate] || placement.block_of[candidate] != block) continue;
                        intvec_push(&pending, candidate);
                    }
                }
                for (argument = count - 1; argument >= 0; argument -= 1) {
                    int operand = ir_arg(function, id, argument);
                    if (operand != IR_NONE) intvec_push(&pending, operand);
                }
                while (pending.count > 0) {
                    int operand = pending.data[pending.count - 1];
                    int ready = 1;
                    int inner;
                    int inner_count;
                    if (emitted[operand] || placement.block_of[operand] != block) {
                        pending.count -= 1;
                        continue;
                    }
                    inner_count = ir_arg_count(function, operand);
                    for (inner = 0; inner < inner_count; inner += 1) {
                        int nested = ir_arg(function, operand, inner);
                        if (nested == IR_NONE) continue;
                        if (emitted[nested] || placement.block_of[nested] != block) continue;
                        intvec_push(&pending, nested);
                        ready = 0;
                    }
                    if (!ready) continue;
                    pending.count -= 1;
                    emitted[operand] = 1;
                    function->insts[operand].block = block;
                    intvec_push(&rebuilt, operand);
                }
                intvec_push(&rebuilt, id);
            }
            intvec_clear(&function->blocks[block].instructions);
            for (cursor = 0; cursor < rebuilt.count; cursor += 1) {
                intvec_push(&function->blocks[block].instructions, rebuilt.data[cursor]);
            }
        }
        intvec_free(&rebuilt);
        intvec_free(&pending);
        free(emitted);
    }

    ir_analyze(function);
    if (!verify_ssa_dominance(function)) {
        /* Extraction produced a form that cannot be scheduled legally; keep the
           original function rather than emitting wrong code. */
        snapshot_restore(function, &snapshot);
        rolled_back = 1;
    } else {
        ir_remove_dead_code(function);
        ir_analyze(function);
    }

    if (stats != NULL) {
        stats->cost_after += opt_function_cost(function);
        for (index = 0; index < function->rpo.count; index += 1) {
            stats->instructions_after +=
                function->blocks[function->rpo.data[index]].instructions.count;
        }
    }

    for (index = 0; index < function->inst_count; index += 1) intvec_free(&use_blocks[index]);
    free(use_blocks);
    free(placement.block_of);
    free(placement.pinned);
    intvec_free(&rebuilder.created);
    free(rebuilder.materialised);
    free(extraction.class_cost);
    free(extraction.class_node);
    free(optimiser.class_of_value);
    egraph_free(&optimiser.graph);
    snapshot_free(&snapshot);
    (void)rolled_back;
}

void opt_module(IrModule *module, const OptOptions *options, OptStats *stats) {
    IrFunc *function;
    for (function = module->functions; function != NULL; function = function->next) {
        opt_function(function, options, stats);
    }
}
