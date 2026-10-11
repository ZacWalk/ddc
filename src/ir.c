#include "ir.h"

#include "intrin.h"
#include "target.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct
{
	const char* name;
	unsigned char pure;
	unsigned char terminator;
	unsigned char commutative;
} OpInfo;

static OpInfo op_table[IR_OP_COUNT];
static int op_table_ready = 0;

static void define_op(IrOp op, const char* name, int pure, int terminator, int commutative)
{
	op_table[op].name = name;
	op_table[op].pure = (unsigned char)pure;
	op_table[op].terminator = (unsigned char)terminator;
	op_table[op].commutative = (unsigned char)commutative;
}

static void init_op_table(void)
{
	int index;
	if (op_table_ready) return;
	for (index = 0; index < IR_OP_COUNT; index += 1) define_op((IrOp)index, "?", 0, 0, 0);

	define_op(IR_NOP, "nop", 0, 0, 0);
	define_op(IR_CONST, "const", 1, 0, 0);
	define_op(IR_FCONST, "fconst", 1, 0, 0);
	define_op(IR_ARG, "arg", 1, 0, 0);
	define_op(IR_GLOBAL_ADDR, "global", 1, 0, 0);
	define_op(IR_FRAME_ADDR, "frame", 1, 0, 0);
	define_op(IR_ARGS_ADDR, "args", 1, 0, 0);

	define_op(IR_ADD, "add", 1, 0, 1);
	define_op(IR_SUB, "sub", 1, 0, 0);
	define_op(IR_MUL, "mul", 1, 0, 1);
	define_op(IR_SDIV, "sdiv", 1, 0, 0);
	define_op(IR_UDIV, "udiv", 1, 0, 0);
	define_op(IR_SREM, "srem", 1, 0, 0);
	define_op(IR_UREM, "urem", 1, 0, 0);
	define_op(IR_AND, "and", 1, 0, 1);
	define_op(IR_OR, "or", 1, 0, 1);
	define_op(IR_XOR, "xor", 1, 0, 1);
	define_op(IR_SHL, "shl", 1, 0, 0);
	define_op(IR_SHR, "shr", 1, 0, 0);
	define_op(IR_SAR, "sar", 1, 0, 0);
	define_op(IR_NEG, "neg", 1, 0, 0);
	define_op(IR_NOT, "not", 1, 0, 0);

	define_op(IR_EQ, "eq", 1, 0, 1);
	define_op(IR_NE, "ne", 1, 0, 1);
	define_op(IR_SLT, "slt", 1, 0, 0);
	define_op(IR_SLE, "sle", 1, 0, 0);
	define_op(IR_ULT, "ult", 1, 0, 0);
	define_op(IR_ULE, "ule", 1, 0, 0);

	define_op(IR_SEXT, "sext", 1, 0, 0);
	define_op(IR_ZEXT, "zext", 1, 0, 0);
	define_op(IR_TRUNC, "trunc", 1, 0, 0);

	define_op(IR_FADD, "fadd", 1, 0, 1);
	define_op(IR_FSUB, "fsub", 1, 0, 0);
	define_op(IR_FMUL, "fmul", 1, 0, 1);
	define_op(IR_FDIV, "fdiv", 1, 0, 0);
	define_op(IR_FNEG, "fneg", 1, 0, 0);
	define_op(IR_FEQ, "feq", 1, 0, 1);
	define_op(IR_FNE, "fne", 1, 0, 1);
	define_op(IR_FLT, "flt", 1, 0, 0);
	define_op(IR_FLE, "fle", 1, 0, 0);
	define_op(IR_FPEXT, "fpext", 1, 0, 0);
	define_op(IR_FPTRUNC, "fptrunc", 1, 0, 0);
	define_op(IR_FPTOSI, "fptosi", 1, 0, 0);
	define_op(IR_FPTOUI, "fptoui", 1, 0, 0);
	define_op(IR_SITOFP, "sitofp", 1, 0, 0);
	define_op(IR_UITOFP, "uitofp", 1, 0, 0);
	define_op(IR_BITCAST, "bitcast", 1, 0, 0);
	define_op(IR_SELECT, "select", 1, 0, 0);

	define_op(IR_VZERO, "vzero", 1, 0, 0);
	define_op(IR_VSPLAT, "vsplat", 1, 0, 0);
	define_op(IR_VSHL_IMM, "vshl", 1, 0, 0);
	define_op(IR_VSHR_IMM, "vshr", 1, 0, 0);
	define_op(IR_VSAR_IMM, "vsar", 1, 0, 0);
	define_op(IR_VSMAX, "vsmax", 1, 0, 1);
	define_op(IR_VSMIN, "vsmin", 1, 0, 1);
	define_op(IR_VHADD, "vhadd", 1, 0, 0);
	define_op(IR_VHAND, "vhand", 1, 0, 0);
	define_op(IR_VHOR, "vhor", 1, 0, 0);
	define_op(IR_VHXOR, "vhxor", 1, 0, 0);
	define_op(IR_VHMAX, "vhmax", 1, 0, 0);
	define_op(IR_VHMIN, "vhmin", 1, 0, 0);
	define_op(IR_VEC, "vec", 1, 0, 0);

	define_op(IR_LOAD, "load", 0, 0, 0);
	define_op(IR_STORE, "store", 0, 0, 0);
	define_op(IR_CALL, "call", 0, 0, 0);
	define_op(IR_MEMCPY, "memcpy", 0, 0, 0);
	define_op(IR_MEMSET, "memset", 0, 0, 0);
	define_op(IR_INTRIN, "intrin", 0, 0, 0);
	define_op(IR_PHI, "phi", 1, 0, 0);

	define_op(IR_JUMP, "jump", 0, 1, 0);
	define_op(IR_BRANCH, "branch", 0, 1, 0);
	define_op(IR_RETURN, "return", 0, 1, 0);
	define_op(IR_UNREACHABLE, "unreachable", 0, 1, 0);

	op_table_ready = 1;
}

const char* ir_op_name(IrOp op)
{
	init_op_table();
	if (op < 0 || op >= IR_OP_COUNT) return "?";
	return op_table[op].name;
}

int ir_is_pure(IrOp op)
{
	init_op_table();
	if (op < 0 || op >= IR_OP_COUNT) return 0;
	return op_table[op].pure;
}

int ir_inst_is_pure(IrFunc* function, int id)
{
	IrInst* inst;
	if (id < 0 || id >= function->inst_count) return 0;
	inst = &function->insts[id];
	if (!ir_is_pure((IrOp)inst->op)) return 0;
	if (inst->op == IR_SDIV || inst->op == IR_SREM || inst->op == IR_UDIV || inst->op == IR_UREM)
	{
		IrInst* divisor;
		int bits = ir_type_size((IrType)inst->type) * 8;
		unsigned long long value;
		if (inst->arg1 < 0 || inst->arg1 >= function->inst_count) return 0;
		divisor = &function->insts[inst->arg1];
		if (divisor->op != IR_CONST) return 0;
		/* A constant keeps the bits it was written with; the division reads
		   them at its own width, as the e-graph does. */
		value = (unsigned long long)divisor->imm;
		if (bits > 0 && bits < 64)
		{
			unsigned long long mask = (1ull << bits) - 1ull;
			value &= mask;
			if ((value & (1ull << (bits - 1))) != 0) value |= ~mask;
		}
		if (value == 0) return 0;
		if ((inst->op == IR_SDIV || inst->op == IR_SREM) && value == ~0ull) return 0;
	}
	return 1;
}

int ir_is_terminator(IrOp op)
{
	init_op_table();
	if (op < 0 || op >= IR_OP_COUNT) return 0;
	return op_table[op].terminator;
}

int ir_is_commutative(IrOp op)
{
	init_op_table();
	if (op < 0 || op >= IR_OP_COUNT) return 0;
	return op_table[op].commutative;
}

int ir_type_size(IrType type)
{
	switch (type)
	{
	case IRT_I8: return 1;
	case IRT_I16: return 2;
	case IRT_I32: return 4;
	case IRT_I64: return 8;
	case IRT_F32: return 4;
	case IRT_F64: return 8;
	case IRT_V4I32:
	case IRT_V2I64:
	case IRT_V4F32:
	case IRT_V2F64: return 16;
	case IRT_V4I64: return 32;
	case IRT_V8I64: return 64;
	default: return 0;
	}
}

int ir_type_is_float(IrType type)
{
	return type == IRT_F32 || type == IRT_F64;
}

int ir_type_is_vector(IrType type)
{
	return type >= IRT_V4I32 && type <= IRT_V8I64;
}

int ir_type_uses_xmm(IrType type)
{
	return ir_type_is_float(type) || ir_type_is_vector(type);
}

IrType ir_integer_type(int size)
{
	switch (size)
	{
	case 1: return IRT_I8;
	case 2: return IRT_I16;
	case 4: return IRT_I32;
	default: return IRT_I64;
	}
}

IrType ir_pointer_type(void)
{
	return ir_integer_type(target_model()->pointer_size);
}

const char* ir_type_name(IrType type)
{
	switch (type)
	{
	case IRT_VOID: return "void";
	case IRT_I8: return "i8";
	case IRT_I16: return "i16";
	case IRT_I32: return "i32";
	case IRT_I64: return "i64";
	case IRT_F32: return "f32";
	case IRT_F64: return "f64";
	case IRT_V4I32: return "v4i32";
	case IRT_V2I64: return "v2i64";
	case IRT_V4F32: return "v4f32";
	case IRT_V2F64: return "v2f64";
	case IRT_V4I64: return "v4i64";
	case IRT_V8I64: return "v8i64";
	default: return "?";
	}
}

/* ------------------------------------------------------------ construction */

void ir_module_init(IrModule* module, Arena* arena)
{
	module->functions = NULL;
	module->functions_tail = NULL;
	module->arena = arena;
}

void ir_module_free(IrModule* module)
{
	IrFunc* function;
	for (function = module->functions; function != NULL; function = function->next)
	{
		int block;
		for (block = 0; block < function->block_count; block += 1)
		{
			intvec_free(&function->blocks[block].instructions);
			intvec_free(&function->blocks[block].preds);
			intvec_free(&function->blocks[block].succs);
		}
		xfree(function->blocks);
		xfree(function->insts);
		xfree(function->slots);
		intvec_free(&function->extra);
		intvec_free(&function->rpo);
		function->blocks = NULL;
		function->insts = NULL;
		function->slots = NULL;
		function->block_count = 0;
		function->inst_count = 0;
		function->slot_count = 0;
	}
	module->functions = NULL;
	module->functions_tail = NULL;
}

IrFunc* ir_func_new(IrModule* module, const char* name, IrType return_type, int param_count)
{
	IrFunc* function = (IrFunc*)arena_alloc(module->arena, sizeof(IrFunc));
	function->name = name;
	function->return_type = return_type;
	function->param_count = param_count;
	function->arena = module->arena;
	function->entry = IR_NONE;
	function->source_offset = -1;
	intvec_init(&function->extra);
	intvec_init(&function->rpo);
	if (param_count > 0)
	{
		function->param_types = (IrType*)arena_alloc(module->arena, sizeof(IrType) * (size_t)param_count);
	}
	if (module->functions_tail == NULL)
	{
		module->functions = function;
	}
	else
	{
		module->functions_tail->next = function;
	}
	module->functions_tail = function;
	return function;
}

int ir_block_new(IrFunc* function, const char* label)
{
	IrBlock* block;
	if (function->block_count + 1 > function->block_capacity)
	{
		function->block_capacity = function->block_capacity != 0 ? function->block_capacity * 2 : 8;
		function->blocks = (IrBlock*)xrealloc(function->blocks, (size_t)function->block_capacity * sizeof(IrBlock));
	}
	block = &function->blocks[function->block_count];
	memset(block, 0, sizeof(IrBlock));
	block->id = function->block_count;
	block->label = label;
	block->idom = IR_NONE;
	block->rpo_index = -1;
	intvec_init(&block->instructions);
	intvec_init(&block->preds);
	intvec_init(&block->succs);
	function->block_count += 1;
	if (function->entry == IR_NONE) function->entry = block->id;
	return block->id;
}

int ir_slot_new(IrFunc* function, int size, int align, const char* name)
{
	IrSlot* slot;
	if (function->slot_count + 1 > function->slot_capacity)
	{
		function->slot_capacity = function->slot_capacity != 0 ? function->slot_capacity * 2 : 8;
		function->slots = (IrSlot*)xrealloc(function->slots, (size_t)function->slot_capacity * sizeof(IrSlot));
	}
	slot = &function->slots[function->slot_count];
	slot->size = size > 0 ? size : 1;
	slot->align = align > 0 ? align : 1;
	slot->offset = 0;
	slot->name = name;
	function->slot_count += 1;
	return function->slot_count - 1;
}

int ir_make(IrFunc* function, IrOp op, IrType type, int arg0, int arg1, int arg2)
{
	IrInst* inst;
	if (function->inst_count + 1 > function->inst_capacity)
	{
		function->inst_capacity = function->inst_capacity != 0 ? function->inst_capacity * 2 : 64;
		function->insts = (IrInst*)xrealloc(function->insts, (size_t)function->inst_capacity * sizeof(IrInst));
	}
	inst = &function->insts[function->inst_count];
	memset(inst, 0, sizeof(IrInst));
	inst->op = (unsigned char)op;
	inst->type = (unsigned char)type;
	inst->block = IR_NONE;
	inst->arg0 = arg0;
	inst->arg1 = arg1;
	inst->arg2 = arg2;
	inst->extra_start = 0;
	inst->extra_count = 0;
	inst->target0 = IR_NONE;
	inst->target1 = IR_NONE;
	inst->source_offset = -1;
	function->inst_count += 1;
	return function->inst_count - 1;
}

void ir_attach(IrFunc* function, int block, int instruction)
{
	function->insts[instruction].block = block;
	intvec_push(&function->blocks[block].instructions, instruction);
}

void ir_attach_front(IrFunc* function, int block, int instruction)
{
	IntVec* list = &function->blocks[block].instructions;
	int index;
	function->insts[instruction].block = block;
	intvec_push(list, instruction);
	for (index = list->count - 1; index > 0; index -= 1)
	{
		list->data[index] = list->data[index - 1];
	}
	list->data[0] = instruction;
}

int ir_emit(IrFunc* function, int block, IrOp op, IrType type, int arg0, int arg1, int arg2)
{
	int id = ir_make(function, op, type, arg0, arg1, arg2);
	ir_attach(function, block, id);
	return id;
}

int ir_emit_const(IrFunc* function, int block, IrType type, long long value)
{
	int id = ir_emit(function, block, IR_CONST, type, IR_NONE, IR_NONE, IR_NONE);
	function->insts[id].imm = value;
	return id;
}

int ir_emit_load(IrFunc* function, int block, IrType type, int address, long long offset)
{
	int id = ir_emit(function, block, IR_LOAD, type, address, IR_NONE, IR_NONE);
	function->insts[id].imm = offset;
	return id;
}

int ir_emit_store(IrFunc* function, int block, IrType type, int address, int value, long long offset)
{
	int id = ir_emit(function, block, IR_STORE, type, address, value, IR_NONE);
	function->insts[id].imm = offset;
	return id;
}

void ir_set_extra(IrFunc* function, int id, const int* values, int count)
{
	IrInst* inst = &function->insts[id];
	int index;
	inst->extra_start = function->extra.count;
	inst->extra_count = count;
	for (index = 0; index < count; index += 1) intvec_push(&function->extra, values[index]);
}

int ir_emit_call(IrFunc* function, int block, IrType type, const char* symbol, int callee, const int* args,
                 int arg_count)
{
	int id = ir_emit(function, block, IR_CALL, type, callee, IR_NONE, IR_NONE);
	ir_set_extra(function, id, args, arg_count);
	function->insts[id].symbol = symbol;
	function->calls_others = 1;
	if (arg_count > function->max_call_args) function->max_call_args = arg_count;
	return id;
}

int ir_emit_phi(IrFunc* function, int block, IrType type, const int* pairs, int input_count)
{
	int id = ir_make(function, IR_PHI, type, IR_NONE, IR_NONE, IR_NONE);
	ir_set_extra(function, id, pairs, input_count * 2);
	ir_attach_front(function, block, id);
	return id;
}

int ir_emit_global_addr(IrFunc* function, int block, const char* symbol, long long addend)
{
	int id = ir_emit(function, block, IR_GLOBAL_ADDR, ir_pointer_type(), IR_NONE, IR_NONE, IR_NONE);
	function->insts[id].symbol = symbol;
	function->insts[id].imm = addend;
	return id;
}

int ir_emit_frame_addr(IrFunc* function, int block, int slot)
{
	int id = ir_emit(function, block, IR_FRAME_ADDR, ir_pointer_type(), IR_NONE, IR_NONE, IR_NONE);
	function->insts[id].imm = slot;
	return id;
}

void ir_emit_jump(IrFunc* function, int block, int target)
{
	int id = ir_emit(function, block, IR_JUMP, IRT_VOID, IR_NONE, IR_NONE, IR_NONE);
	function->insts[id].target0 = target;
}

void ir_emit_branch(IrFunc* function, int block, int condition, int taken, int not_taken)
{
	int id = ir_emit(function, block, IR_BRANCH, IRT_VOID, condition, IR_NONE, IR_NONE);
	function->insts[id].target0 = taken;
	function->insts[id].target1 = not_taken;
}

void ir_emit_return(IrFunc* function, int block, int value)
{
	ir_emit(function, block, IR_RETURN, IRT_VOID, value, IR_NONE, IR_NONE);
}

/* ---------------------------------------------------------------- accessors */

IrInst* ir_inst(IrFunc* function, int id)
{
	return &function->insts[id];
}

int* ir_extra(IrFunc* function, int id)
{
	return function->extra.data + function->insts[id].extra_start;
}

int ir_arg_count(IrFunc* function, int id)
{
	IrInst* inst = &function->insts[id];
	if (inst->op == IR_PHI) return inst->extra_count / 2;
	if (inst->op == IR_CALL) return inst->extra_count + (inst->arg0 != IR_NONE ? 1 : 0);
	if (inst->arg2 != IR_NONE) return 3;
	if (inst->arg1 != IR_NONE) return 2;
	if (inst->arg0 != IR_NONE) return 1;
	return 0;
}

int ir_phi_pred(IrFunc* function, int id, int index)
{
	IrInst* inst = &function->insts[id];
	if (index < 0 || index * 2 >= inst->extra_count) return IR_NONE;
	return function->extra.data[inst->extra_start + index * 2];
}

void ir_phi_set_pred(IrFunc* function, int id, int index, int block)
{
	IrInst* inst = &function->insts[id];
	if (index < 0 || index * 2 >= inst->extra_count) return;
	function->extra.data[inst->extra_start + index * 2] = block;
}

int ir_arg(IrFunc* function, int id, int index)
{
	IrInst* inst = &function->insts[id];
	if (inst->op == IR_PHI)
	{
		if (index < 0 || index * 2 + 1 >= inst->extra_count) return IR_NONE;
		return function->extra.data[inst->extra_start + index * 2 + 1];
	}
	if (inst->op == IR_CALL)
	{
		int base = inst->arg0 != IR_NONE ? 1 : 0;
		if (base == 1 && index == 0) return inst->arg0;
		index -= base;
		if (index < 0 || index >= inst->extra_count) return IR_NONE;
		return function->extra.data[inst->extra_start + index];
	}
	switch (index)
	{
	case 0: return inst->arg0;
	case 1: return inst->arg1;
	case 2: return inst->arg2;
	default: return IR_NONE;
	}
}

void ir_set_arg(IrFunc* function, int id, int index, int value)
{
	IrInst* inst = &function->insts[id];
	if (inst->op == IR_PHI)
	{
		if (index >= 0 && index * 2 + 1 < inst->extra_count)
		{
			function->extra.data[inst->extra_start + index * 2 + 1] = value;
		}
		return;
	}
	if (inst->op == IR_CALL)
	{
		int base = inst->arg0 != IR_NONE ? 1 : 0;
		if (base == 1 && index == 0)
		{
			inst->arg0 = value;
			return;
		}
		index -= base;
		if (index >= 0 && index < inst->extra_count)
		{
			function->extra.data[inst->extra_start + index] = value;
		}
		return;
	}
	switch (index)
	{
	case 0: inst->arg0 = value; break;
	case 1: inst->arg1 = value; break;
	case 2: inst->arg2 = value; break;
	default: break;
	}
}

/* ----------------------------------------------------------------- analysis */

static void collect_successors(IrFunc* function)
{
	int index;
	for (index = 0; index < function->block_count; index += 1)
	{
		IrBlock* block = &function->blocks[index];
		int terminator;
		intvec_clear(&block->succs);
		intvec_clear(&block->preds);
		if (block->instructions.count == 0) continue;
		terminator = block->instructions.data[block->instructions.count - 1];
		if (function->insts[terminator].op == IR_JUMP)
		{
			intvec_push(&block->succs, function->insts[terminator].target0);
		}
		else if (function->insts[terminator].op == IR_BRANCH)
		{
			intvec_push(&block->succs, function->insts[terminator].target0);
			if (function->insts[terminator].target1 != function->insts[terminator].target0)
			{
				intvec_push(&block->succs, function->insts[terminator].target1);
			}
		}
	}
	for (index = 0; index < function->block_count; index += 1)
	{
		IrBlock* block = &function->blocks[index];
		int edge;
		for (edge = 0; edge < block->succs.count; edge += 1)
		{
			intvec_push(&function->blocks[block->succs.data[edge]].preds, index);
		}
	}
}

/* The order a recursive depth-first walk gives, kept on a heap stack of
   (block, next successor) pairs: a chain of sequential if statements is as
   deep as the function is long, too deep for the C stack. */
static void depth_first_post_order(IrFunc* function, int entry, char* visited, IntVec* post)
{
	IntVec stack;
	intvec_init(&stack);
	visited[entry] = 1;
	intvec_push(&stack, entry);
	intvec_push(&stack, 0);
	while (stack.count > 0)
	{
		int block = stack.data[stack.count - 2];
		int next = stack.data[stack.count - 1];
		if (next < function->blocks[block].succs.count)
		{
			int successor = function->blocks[block].succs.data[next];
			stack.data[stack.count - 1] = next + 1;
			if (!visited[successor])
			{
				visited[successor] = 1;
				intvec_push(&stack, successor);
				intvec_push(&stack, 0);
			}
			continue;
		}
		stack.count -= 2;
		intvec_push(post, block);
	}
	intvec_free(&stack);
}

static int intersect_dominators(IrFunc* function, int a, int b)
{
	while (a != b)
	{
		while (function->blocks[a].rpo_index > function->blocks[b].rpo_index)
		{
			a = function->blocks[a].idom;
			if (a == IR_NONE) return b;
		}
		while (function->blocks[b].rpo_index > function->blocks[a].rpo_index)
		{
			b = function->blocks[b].idom;
			if (b == IR_NONE) return a;
		}
	}
	return a;
}

static void compute_dominators(IrFunc* function)
{
	int changed = 1;
	int index;
	for (index = 0; index < function->block_count; index += 1) function->blocks[index].idom = IR_NONE;
	if (function->entry == IR_NONE) return;
	function->blocks[function->entry].idom = function->entry;

	while (changed)
	{
		int order;
		changed = 0;
		for (order = 0; order < function->rpo.count; order += 1)
		{
			int block = function->rpo.data[order];
			int new_idom = IR_NONE;
			int edge;
			if (block == function->entry) continue;
			for (edge = 0; edge < function->blocks[block].preds.count; edge += 1)
			{
				int pred = function->blocks[block].preds.data[edge];
				if (function->blocks[pred].idom == IR_NONE) continue;
				new_idom = new_idom == IR_NONE ? pred : intersect_dominators(function, pred, new_idom);
			}
			if (new_idom != IR_NONE && function->blocks[block].idom != new_idom)
			{
				function->blocks[block].idom = new_idom;
				changed = 1;
			}
		}
	}

	for (index = 0; index < function->rpo.count; index += 1)
	{
		int block = function->rpo.data[index];
		if (block == function->entry)
		{
			function->blocks[block].dom_depth = 0;
		}
		else if (function->blocks[block].idom != IR_NONE)
		{
			function->blocks[block].dom_depth = function->blocks[function->blocks[block].idom].dom_depth + 1;
		}
	}
}

/* Marks every reachable member of each natural loop. Use the worklist as
   the list of touched blocks too, so a small loop never scans the function. */
static void compute_loop_depth(IrFunc* function)
{
	int index;
	IntVec worklist;
	char* in_loop = (char*)xcalloc((size_t)function->block_count, 1);
	intvec_init(&worklist);
	for (index = 0; index < function->block_count; index += 1) function->blocks[index].loop_depth = 0;

	for (index = 0; index < function->block_count; index += 1)
	{
		int edge;
		int order = function->blocks[index].rpo_index;
		if (order < 0) continue;
		for (edge = 0; edge < function->blocks[index].succs.count; edge += 1)
		{
			int header = function->blocks[index].succs.data[edge];
			int cursor;
			if (function->blocks[header].rpo_index > order || !ir_dominates(function, header, index)) continue;
			intvec_clear(&worklist);
			in_loop[header] = 1;
			intvec_push(&worklist, header);
			if (index != header)
			{
				in_loop[index] = 1;
				intvec_push(&worklist, index);
			}
			for (cursor = 1; cursor < worklist.count; cursor += 1)
			{
				int node = worklist.data[cursor];
				int pred;
				for (pred = 0; pred < function->blocks[node].preds.count; pred += 1)
				{
					int previous = function->blocks[node].preds.data[pred];
					if (in_loop[previous] || function->blocks[previous].rpo_index < 0) continue;
					in_loop[previous] = 1;
					intvec_push(&worklist, previous);
				}
			}
			for (cursor = 0; cursor < worklist.count; cursor += 1)
			{
				int member = worklist.data[cursor];
				function->blocks[member].loop_depth += 1;
				in_loop[member] = 0;
			}
		}
	}
	intvec_free(&worklist);
	xfree(in_loop);
}

void ir_analyze(IrFunc* function)
{
	char* visited;
	IntVec post;
	int index;

	collect_successors(function);
	visited = (char*)xcalloc((size_t)(function->block_count > 0 ? function->block_count : 1), 1);
	intvec_init(&post);
	if (function->entry != IR_NONE)
	{
		depth_first_post_order(function, function->entry, visited, &post);
	}
	intvec_clear(&function->rpo);
	for (index = post.count - 1; index >= 0; index -= 1) intvec_push(&function->rpo, post.data[index]);
	for (index = 0; index < function->block_count; index += 1) function->blocks[index].rpo_index = -1;
	for (index = 0; index < function->rpo.count; index += 1)
	{
		function->blocks[function->rpo.data[index]].rpo_index = index;
	}
	intvec_free(&post);
	xfree(visited);

	compute_dominators(function);
	compute_loop_depth(function);
}

int ir_dominates(IrFunc* function, int block_a, int block_b)
{
	int cursor = block_b;
	if (block_a == block_b) return 1;
	if (function->blocks[block_b].rpo_index < 0) return 0;
	while (cursor != IR_NONE && cursor != function->entry)
	{
		cursor = function->blocks[cursor].idom;
		if (cursor == block_a) return 1;
	}
	return block_a == function->entry && function->blocks[block_b].rpo_index >= 0;
}

int ir_dom_lca(IrFunc* function, int block_a, int block_b)
{
	if (block_a == IR_NONE) return block_b;
	if (block_b == IR_NONE) return block_a;
	while (function->blocks[block_a].dom_depth > function->blocks[block_b].dom_depth)
	{
		block_a = function->blocks[block_a].idom;
	}
	while (function->blocks[block_b].dom_depth > function->blocks[block_a].dom_depth)
	{
		block_b = function->blocks[block_b].idom;
	}
	while (block_a != block_b)
	{
		block_a = function->blocks[block_a].idom;
		block_b = function->blocks[block_b].idom;
		if (block_a == IR_NONE || block_b == IR_NONE) return function->entry;
	}
	return block_a;
}

/* The block a layout walk takes at `step` from this one: a branch's second
   target first, then its first; -2 when there is no more. */
static int layout_successor(IrFunc* function, int block, int step)
{
	IrBlock* info = &function->blocks[block];
	IrInst* last;
	if (info->instructions.count == 0) return -2;
	last = &function->insts[info->instructions.data[info->instructions.count - 1]];
	if (last->op == IR_BRANCH) return step == 0 ? last->target1 : step == 1 ? last->target0 : -2;
	if (last->op == IR_JUMP) return step == 0 ? last->target0 : -2;
	return -2;
}

void ir_layout(IrFunc* function, IntVec* layout)
{
	int blocks = function->block_count > 0 ? function->block_count : 1;
	unsigned char* seen = (unsigned char*)xcalloc((size_t)blocks, 1);
	int* stack = (int*)xmalloc(sizeof(int) * 2 * (size_t)blocks);
	int depth = 1;
	int index;
	IntVec post;
	intvec_init(&post);
	intvec_clear(layout);
	if (function->entry == IR_NONE) depth = 0;
	else
	{
		stack[0] = function->entry;
		stack[1] = 0;
		seen[function->entry] = 1;
	}
	while (depth > 0)
	{
		int* frame = &stack[2 * (depth - 1)];
		int next = layout_successor(function, frame[0], frame[1]);
		if (next == -2)
		{
			intvec_push(&post, frame[0]);
			depth -= 1;
			continue;
		}
		frame[1] += 1;
		if (next < 0 || seen[next]) continue;
		seen[next] = 1;
		stack[2 * depth] = next;
		stack[2 * depth + 1] = 0;
		depth += 1;
	}
	for (index = post.count - 1; index >= 0; index -= 1) intvec_push(layout, post.data[index]);
	intvec_free(&post);
	xfree(stack);
	xfree(seen);
}

/* Effectful instructions are always live; pure ones survive only when used. */
int ir_remove_dead_code(IrFunc* function)
{
	char* live = (char*)xcalloc((size_t)(function->inst_count > 0 ? function->inst_count : 1), 1);
	IntVec worklist;
	int removed = 0;
	int index;

	intvec_init(&worklist);
	for (index = 0; index < function->block_count; index += 1)
	{
		IrBlock* block = &function->blocks[index];
		int cursor;
		if (block->rpo_index < 0) continue;
		for (cursor = 0; cursor < block->instructions.count; cursor += 1)
		{
			int id = block->instructions.data[cursor];
			if (!ir_inst_is_pure(function, id))
			{
				live[id] = 1;
				intvec_push(&worklist, id);
			}
		}
	}

	while (worklist.count > 0)
	{
		int id = worklist.data[worklist.count - 1];
		int count;
		int index2;
		worklist.count -= 1;
		count = ir_arg_count(function, id);
		for (index2 = 0; index2 < count; index2 += 1)
		{
			int operand = ir_arg(function, id, index2);
			if (operand == IR_NONE || live[operand]) continue;
			live[operand] = 1;
			intvec_push(&worklist, operand);
		}
	}

	for (index = 0; index < function->block_count; index += 1)
	{
		IrBlock* block = &function->blocks[index];
		int cursor;
		int write = 0;
		for (cursor = 0; cursor < block->instructions.count; cursor += 1)
		{
			int id = block->instructions.data[cursor];
			if (!live[id])
			{
				function->insts[id].flags |= IR_FLAG_DEAD;
				removed += 1;
				continue;
			}
			block->instructions.data[write] = id;
			write += 1;
		}
		block->instructions.count = write;
	}

	intvec_free(&worklist);
	xfree(live);
	return removed;
}

int ir_verify(IrFunc* function, const char** message)
{
	int index;
	for (index = 0; index < function->block_count; index += 1)
	{
		IrBlock* block = &function->blocks[index];
		int cursor;
		int seen_terminator = 0;
		if (block->rpo_index < 0) continue;
		if (block->instructions.count == 0)
		{
			*message = "block has no instructions";
			return 0;
		}
		for (cursor = 0; cursor < block->instructions.count; cursor += 1)
		{
			int id = block->instructions.data[cursor];
			IrInst* inst = &function->insts[id];
			if (seen_terminator)
			{
				*message = "instruction follows a terminator";
				return 0;
			}
			if (ir_is_terminator((IrOp)inst->op))
			{
				seen_terminator = 1;
				if (cursor != block->instructions.count - 1)
				{
					*message = "terminator is not the last instruction";
					return 0;
				}
			}
			if (inst->op == IR_PHI && inst->extra_count / 2 != block->preds.count)
			{
				*message = "phi input count does not match predecessor count";
				return 0;
			}
		}
		if (!seen_terminator)
		{
			*message = "block does not end with a terminator";
			return 0;
		}
	}
	return 1;
}

/* -------------------------------------------------------------------- print */

static void print_operand(IrFunc* function, StrBuf* out, int id)
{
	if (id == IR_NONE)
	{
		sb_add(out, "_");
		return;
	}
	if (function->insts[id].op == IR_CONST)
	{
		sb_addf(out, "%lld", function->insts[id].imm);
		return;
	}
	sb_addf(out, "v%d", id);
}

void ir_print_func(IrFunc* function, StrBuf* out)
{
	int order;
	int index;
	sb_addf(out, "func %s(", function->name);
	for (index = 0; index < function->param_count; index += 1)
	{
		sb_addf(out, "%s%s", index != 0 ? ", " : "", ir_type_name(function->param_types[index]));
	}
	sb_addf(out, ") -> %s\n", ir_type_name(function->return_type));
	for (index = 0; index < function->slot_count; index += 1)
	{
		sb_addf(out, "  slot %d: size %d align %d%s%s\n", index, function->slots[index].size,
		        function->slots[index].align, function->slots[index].name != NULL ? " ; " : "",
		        function->slots[index].name != NULL ? function->slots[index].name : "");
	}

	for (order = 0; order < function->rpo.count; order += 1)
	{
		int block_id = function->rpo.data[order];
		IrBlock* block = &function->blocks[block_id];
		int cursor;
		sb_addf(out, "b%d:", block_id);
		if (block->label != NULL) sb_addf(out, " ; %s", block->label);
		if (block->loop_depth > 0) sb_addf(out, " [loop %d]", block->loop_depth);
		if (block->preds.count > 0)
		{
			sb_add(out, " ; preds");
			for (cursor = 0; cursor < block->preds.count; cursor += 1)
			{
				sb_addf(out, " b%d", block->preds.data[cursor]);
			}
		}
		sb_add(out, "\n");
		for (cursor = 0; cursor < block->instructions.count; cursor += 1)
		{
			int id = block->instructions.data[cursor];
			IrInst* inst = &function->insts[id];
			int count;
			int argument;
			sb_add(out, "    ");
			if (inst->type != IRT_VOID)
			{
				sb_addf(out, "v%d:%s = ", id, ir_type_name((IrType)inst->type));
			}
			sb_addf(out, "%s", ir_op_name((IrOp)inst->op));
			switch (inst->op)
			{
			case IR_CONST: sb_addf(out, " %lld", inst->imm); break;
			case IR_FCONST:
			{
				double value;
				unsigned long long bits = (unsigned long long)inst->imm;
				if (inst->type == IRT_F32)
				{
					float narrow;
					unsigned int narrow_bits = (unsigned int)bits;
					memcpy(&narrow, &narrow_bits, sizeof(narrow));
					value = narrow;
				}
				else
				{
					memcpy(&value, &bits, sizeof(value));
				}
				sb_addf(out, " %g", value);
				break;
			}
			case IR_ARG: sb_addf(out, " %lld", inst->imm); break;
			case IR_ARGS_ADDR: sb_addf(out, " after %lld", inst->imm); break;
			case IR_FRAME_ADDR: sb_addf(out, " slot%lld", inst->imm); break;
			case IR_GLOBAL_ADDR:
				sb_addf(out, " %s", inst->symbol != NULL ? inst->symbol : "?");
				if (inst->imm != 0) sb_addf(out, "+%lld", inst->imm);
				break;
			case IR_VEC:
			case IR_INTRIN:
				sb_addf(out, " %s", intrinsic_table[inst->imm & 0xffff].name);
				if (inst->imm >> 16 != 0) sb_addf(out, " #%lld", inst->imm >> 16);
				break;
			case IR_JUMP: sb_addf(out, " b%d", inst->target0); break;
			case IR_BRANCH:
				sb_add(out, " ");
				print_operand(function, out, inst->arg0);
				sb_addf(out, " ? b%d : b%d", inst->target0, inst->target1);
				break;
			case IR_CALL:
				if (inst->symbol != NULL) sb_addf(out, " %s", inst->symbol);
				break;
			default: break;
			}
			if (inst->op == IR_PHI)
			{
				count = ir_arg_count(function, id);
				for (argument = 0; argument < count; argument += 1)
				{
					sb_addf(out, "%sb%d: ", argument == 0 ? " " : ", ", ir_phi_pred(function, id, argument));
					print_operand(function, out, ir_arg(function, id, argument));
				}
			}
			else if (inst->op != IR_BRANCH && inst->op != IR_CONST && inst->op != IR_FCONST &&
			         inst->op != IR_GLOBAL_ADDR && inst->op != IR_FRAME_ADDR && inst->op != IR_ARG &&
			         inst->op != IR_ARGS_ADDR && inst->op != IR_JUMP)
			{
				count = ir_arg_count(function, id);
				for (argument = 0; argument < count; argument += 1)
				{
					sb_add(out, argument == 0 ? " " : ", ");
					print_operand(function, out, ir_arg(function, id, argument));
				}
			}
			if ((inst->op == IR_LOAD || inst->op == IR_STORE) && inst->imm != 0)
			{
				sb_addf(out, " +%lld", inst->imm);
			}
			if (inst->op == IR_VSHL_IMM || inst->op == IR_VSHR_IMM || inst->op == IR_VSAR_IMM)
			{
				sb_addf(out, ", %lld", inst->imm);
			}
			if (inst->op == IR_MEMCPY || inst->op == IR_MEMSET) sb_addf(out, " size %lld", inst->imm);
			sb_add(out, "\n");
		}
	}
	sb_add(out, "\n");
}

void ir_print_module(IrModule* module, StrBuf* out)
{
	IrFunc* function;
	for (function = module->functions; function != NULL; function = function->next)
	{
		ir_print_func(function, out);
	}
}
