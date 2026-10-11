/* ddc intermediate representation.

   The IR is a classic SSA control flow graph: a function owns a flat array of
   instructions addressed by integer id, and every basic block holds an ordered
   list of those ids. Integer ids (rather than pointers) matter because the
   optimiser hash-conses instructions into an e-graph, and dense indices keep the
   union-find and cost tables compact.

   Instructions are split into pure and effectful. Pure instructions have no
   ordering constraints at all: they are free to float anywhere their operands
   dominate, which is what lets equality saturation rewrite them globally and a
   later scheduling pass place them optimally. Effectful instructions (loads,
   stores, calls, terminators) stay pinned in their block in program order. */
#ifndef DDC_IR_H
#define DDC_IR_H

#include "util.h"

typedef enum
{
	IRT_VOID = 0,
	IRT_I8,
	IRT_I16,
	IRT_I32,
	IRT_I64,
	IRT_F32,
	IRT_F64,
	IRT_V4I32,
	IRT_V2I64,
	IRT_V4F32,
	IRT_V2F64,
	IRT_V4I64, /* 256 and 512 bits, which only the intrinsics produce */
	IRT_V8I64,
	IRT_TYPE_COUNT
} IrType;

typedef enum
{
	IR_NOP = 0,

	/* Leaves. */
	IR_CONST,       /* imm */
	IR_FCONST,      /* imm holds the raw bit pattern of the float */
	IR_ARG,         /* imm = parameter index */
	IR_GLOBAL_ADDR, /* symbol, imm = addend */
	IR_FRAME_ADDR,  /* imm = stack slot index */
	IR_ARGS_ADDR,   /* imm = parameter index; the address just past that incoming argument */

	/* Integer arithmetic. */
	IR_ADD,
	IR_SUB,
	IR_MUL,
	IR_SDIV,
	IR_UDIV,
	IR_SREM,
	IR_UREM,
	IR_AND,
	IR_OR,
	IR_XOR,
	IR_SHL,
	IR_SHR, /* logical right shift */
	IR_SAR, /* arithmetic right shift */
	IR_NEG,
	IR_NOT,

	/* Integer comparisons, producing 0 or 1 in their own type, which is C's
	   int on the target. */
	IR_EQ,
	IR_NE,
	IR_SLT,
	IR_SLE,
	IR_ULT,
	IR_ULE,

	/* Width conversions. */
	IR_SEXT,
	IR_ZEXT,
	IR_TRUNC,

	/* Floating point. */
	IR_FADD,
	IR_FSUB,
	IR_FMUL,
	IR_FDIV,
	IR_FNEG,
	IR_FEQ,
	IR_FNE,
	IR_FLT,
	IR_FLE,
	IR_FPEXT,
	IR_FPTRUNC,
	IR_FPTOSI,
	IR_FPTOUI,
	IR_SITOFP,
	IR_UITOFP,
	IR_BITCAST, /* preserves bits; source and result have the same byte width */

	IR_SELECT, /* integer arg0 != 0 ? arg1 : arg2; both values match the result type */

	/* 128-bit SSE2 vector operations (emitted only when -msse2 is enabled). */
	IR_VZERO,    /* all-zero 128-bit vector of `type` */
	IR_VSPLAT,   /* broadcast scalar arg0 to all lanes of vector `type` */
	IR_VSHL_IMM, /* shift each lane of vector arg0 left by imm */
	IR_VSHR_IMM, /* logical shift each lane of vector arg0 right by imm */
	IR_VSAR_IMM, /* arithmetic shift each i32 lane of v4i32 arg0 right by imm */
	IR_VSMAX,    /* signed 4xi32 lane-wise maximum */
	IR_VSMIN,    /* signed 4xi32 lane-wise minimum */
	IR_VHADD,    /* horizontal sum across lanes of vector arg0 -> scalar `type` */
	IR_VHAND,    /* horizontal bitwise AND across lanes of vector arg0 -> scalar `type` */
	IR_VHOR,     /* horizontal bitwise OR across lanes of vector arg0 -> scalar `type` */
	IR_VHXOR,    /* horizontal bitwise XOR across lanes of vector arg0 -> scalar `type` */
	IR_VHMAX,    /* horizontal signed i32 maximum across lanes of v4i32 arg0 -> i32 */
	IR_VHMIN,    /* horizontal signed i32 minimum across lanes of v4i32 arg0 -> i32 */
	IR_VEC,      /* a pure x64 intrinsic; imm = its row in intrin.h, plus an immediate << 16 */

	/* Memory and calls. */
	IR_LOAD,   /* arg0 = address, imm = byte offset */
	IR_STORE,  /* arg0 = address, arg1 = value, imm = byte offset */
	IR_CALL,   /* symbol, or arg0 when indirect; extra = arguments */
	IR_MEMCPY, /* arg0 = dst, arg1 = src, imm = size */
	IR_MEMSET, /* arg0 = dst, arg1 = byte value, imm = size */
	IR_INTRIN, /* an x64 intrinsic with an effect; imm = its row in intrin.h */

	IR_PHI, /* extra holds (predecessor block, value) pairs */

	/* Terminators. */
	IR_JUMP,   /* target0 */
	IR_BRANCH, /* arg0 = condition, target0 = taken, target1 = not taken */
	IR_RETURN, /* arg0 = value or -1 */
	IR_UNREACHABLE,

	IR_OP_COUNT
} IrOp;

#define IR_NONE (-1)

/* The largest block that x64 copies or clears without a call or a string
   instruction. */
#define IR_SMALL_BLOCK 128

/* Instruction flags. */
#define IR_FLAG_VOLATILE 0x0001u
#define IR_FLAG_DEAD 0x0002u
#define IR_FLAG_NORETURN 0x0004u
#define IR_FLAG_VARIADIC_CALL 0x0008u

typedef struct
{
	unsigned char op;
	unsigned char type;
	unsigned short flags;
	int block;
	int arg0;
	int arg1;
	int arg2;
	int extra_start; /* offset into IrFunc.extra */
	int extra_count;
	int target0;
	int target1;
	long long imm;
	const char* symbol;
	int source_offset;
} IrInst;

typedef struct
{
	IntVec instructions; /* ordered instruction ids, terminator last */
	IntVec preds;
	IntVec succs;
	int id;
	int sealed;     /* SSA construction bookkeeping */
	int loop_depth; /* filled by ir_analyze */
	int rpo_index;  /* reverse post-order position, -1 when unreachable */
	int idom;       /* immediate dominator block id */
	int dom_depth;
	const char* label;
} IrBlock;

typedef struct
{
	int size;
	int align;
	int offset; /* assigned by the register allocator */
	const char* name;
} IrSlot;

typedef struct IrFunc IrFunc;

struct IrFunc
{
	const char* name;
	IrFunc* next;

	IrInst* insts;
	int inst_count;
	int inst_capacity;

	IntVec extra; /* operand pool for calls and phis */

	IrBlock* blocks;
	int block_count;
	int block_capacity;

	IrSlot* slots;
	int slot_count;
	int slot_capacity;

	int entry;
	int param_count;
	IrType* param_types;
	IrType return_type;

	unsigned char is_variadic;
	unsigned char is_static;
	unsigned char calls_others;
	int max_call_args;
	int source_offset; /* the C definition, for diagnostics about the whole function; -1 if none */

	IntVec rpo; /* reverse post-order block ids, valid after ir_analyze */
	Arena* arena;
};

typedef struct
{
	IrFunc* functions;
	IrFunc* functions_tail;
	Arena* arena;
} IrModule;

/* ------------------------------------------------------------ construction */

void ir_module_init(IrModule* module, Arena* arena);
/* Frees what the module's functions allocated outside its arena. */
void ir_module_free(IrModule* module);
IrFunc* ir_func_new(IrModule* module, const char* name, IrType return_type, int param_count);
int ir_block_new(IrFunc* function, const char* label);
int ir_slot_new(IrFunc* function, int size, int align, const char* name);

/* Appends an instruction to a block and returns its id. */
int ir_emit(IrFunc* function, int block, IrOp op, IrType type, int arg0, int arg1, int arg2);
int ir_emit_const(IrFunc* function, int block, IrType type, long long value);
int ir_emit_load(IrFunc* function, int block, IrType type, int address, long long offset);
int ir_emit_store(IrFunc* function, int block, IrType type, int address, int value, long long offset);
int ir_emit_call(IrFunc* function, int block, IrType type, const char* symbol, int callee, const int* args,
                 int arg_count);
int ir_emit_phi(IrFunc* function, int block, IrType type, const int* pairs, int input_count);
int ir_emit_global_addr(IrFunc* function, int block, const char* symbol, long long addend);
int ir_emit_frame_addr(IrFunc* function, int block, int slot);
void ir_emit_jump(IrFunc* function, int block, int target);
void ir_emit_branch(IrFunc* function, int block, int condition, int taken, int not_taken);
void ir_emit_return(IrFunc* function, int block, int value);

/* Inserts a free-floating instruction that is not yet attached to a block. */
int ir_make(IrFunc* function, IrOp op, IrType type, int arg0, int arg1, int arg2);
void ir_attach(IrFunc* function, int block, int instruction);
void ir_attach_front(IrFunc* function, int block, int instruction);
/* Replaces the operand list of an existing phi or call. */
void ir_set_extra(IrFunc* function, int id, const int* values, int count);

/* ---------------------------------------------------------------- accessors */

IrInst* ir_inst(IrFunc* function, int id);
int* ir_extra(IrFunc* function, int id);
int ir_arg(IrFunc* function, int id, int index);
int ir_arg_count(IrFunc* function, int id);
void ir_set_arg(IrFunc* function, int id, int index, int value);
/* Predecessor block that supplies phi input `index`. */
int ir_phi_pred(IrFunc* function, int id, int index);
void ir_phi_set_pred(IrFunc* function, int id, int index, int block);
int ir_is_pure(IrOp op);
/* Pure and guaranteed not to trap at run time (for example, integer division
   only when its divisor is a provably non-trapping constant). */
int ir_inst_is_pure(IrFunc* function, int id);
int ir_is_terminator(IrOp op);
int ir_is_commutative(IrOp op);
int ir_type_size(IrType type);
int ir_type_is_float(IrType type);
int ir_type_is_vector(IrType type);
int ir_type_uses_xmm(IrType type);
/* The integer type a pointer occupies on the selected target. */
IrType ir_pointer_type(void);
/* The integer type of the integer of a given byte size. */
IrType ir_integer_type(int size);
const char* ir_op_name(IrOp op);
const char* ir_type_name(IrType type);

/* ----------------------------------------------------------------- analysis */

/* Recomputes predecessors, reverse post-order, dominators and loop depth. */
void ir_analyze(IrFunc* function);
int ir_dominates(IrFunc* function, int block_a, int block_b);
/* Lowest common ancestor in the dominator tree. */
int ir_dom_lca(IrFunc* function, int block_a, int block_b);
/* Blocks in the reverse postorder of a walk that follows a branch's second
   target before its first, so the first - where the condition holds: a loop's
   body, an if's then - comes straight after the branch, and each loop's blocks
   stay together ahead of its exit. Both backends lay code out in this order. */
void ir_layout(IrFunc* function, IntVec* layout);

/* Removes instructions whose results are unused and blocks that are
   unreachable. Returns the number of instructions removed. */
int ir_remove_dead_code(IrFunc* function);

/* Structural checks; prints problems and returns 0 when the function is bad. */
int ir_verify(IrFunc* function, const char** message);

void ir_print_func(IrFunc* function, StrBuf* out);
void ir_print_module(IrModule* module, StrBuf* out);

#endif
