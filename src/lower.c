/* AST to SSA lowering.

   SSA is built directly during the walk using the algorithm of Braun et al.,
   "Simple and Efficient Construction of Static Single Assignment Form". Locals
   whose address is never taken live purely in SSA values; everything else gets a
   stack slot and is accessed through explicit loads and stores. Building SSA
   here avoids a separate mem2reg pass and gives the optimiser a clean graph to
   work with from the very first instruction. */
#include "lower.h"
#include "constant.h"
#include "intrin.h"
#include "parse.h"
#include "target.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct
{
	int* values; /* one entry per block, IR_NONE when undefined */
	int capacity;
} VarDefs;

typedef struct LabelBlock LabelBlock;
struct LabelBlock
{
	LabelBlock* next;
	const char* name;
	int block;
	int replay;
};

typedef struct CaseBlock CaseBlock;
struct CaseBlock
{
	CaseBlock* next;
	Node* node;
	int block;
};

typedef struct
{
	IrModule* module;
	IrFunc* func;
	Arena* arena;
	Diagnostics* diagnostics;
	Obj* function_obj;

	int current_block;
	/* Above zero while the code lowered is one that a constant condition
	   excludes: it is lowered, but its faults are not reported. */
	int excluded;

	int var_count;
	VarDefs* defs;
	char* sealed;
	/* Whether an edge that may be taken enters the block, from one that is itself
	   entered: an edge a constant condition rules out does not count. */
	char* entered;
	int sealed_capacity;
	/* Pending phis for blocks that were not sealed when a variable was read. */
	int** incomplete;
	int incomplete_capacity;

	IntVec break_stack;
	IntVec continue_stack;
	IntVec break_defer_depth;    /* defer depth when each break target was pushed */
	IntVec continue_defer_depth; /* likewise for continue */
	ControlFlow flow;
	FlowScope* scope;
	int replay;
	int next_replay;
	LabelBlock* labels;
	CaseBlock* case_blocks;

	int* slot_of_local; /* local slot index -> stack slot, or -1 */
	IrType* type_of_local;
	unsigned char* in_memory;
	int* reference_of_local; /* local slot index -> pointer to an object the caller owns, or IR_NONE */
	int return_pointer;      /* where a structure returned in memory goes, or IR_NONE */
} Lower;

static int lower_expression(Lower* lower, Node* node);
static void lower_statement(Lower* lower, Node* node);
static int lower_address(Lower* lower, Node* node);
static int frame_address(Lower* lower, int slot);
static void lower_initializer(Lower* lower, Obj* object, InitElem* elements);

/* ------------------------------------------------------------- type mapping */

static IrType ir_type_of(Type* type)
{
	if (type == NULL) return IRT_VOID;
	switch (type->kind)
	{
	case TY_VOID: return IRT_VOID;
	case TY_BOOL:
	case TY_CHAR:
	case TY_SCHAR:
	case TY_UCHAR:
	case TY_SHORT:
	case TY_USHORT:
	case TY_ENUM:
	case TY_INT:
	case TY_UINT:
	case TY_LONG:
	case TY_ULONG:
	case TY_LLONG:
	case TY_ULLONG:
		/* By size, since the data model decides how wide int and long are and
		   a C23 fixed underlying type can make an enumeration any width. */
		return ir_integer_type(type->size);
	case TY_FLOAT: return IRT_F32;
	case TY_DOUBLE: return IRT_F64;
	case TY_VECTOR: return type->size == 16 ? IRT_V2I64 : type->size == 32 ? IRT_V4I64 : IRT_V8I64;
	case TY_PTR:
	case TY_ARRAY:
	case TY_FUNC: return ir_pointer_type();
	default: return IRT_VOID;
	}
}

/* The type of C's int, which comparisons and truth values produce. */
static IrType int_ir(void)
{
	return ir_type_of(type_int());
}

static int type_needs_memory(Type* type)
{
	return type != NULL && (type->kind == TY_ARRAY || type->kind == TY_STRUCT || type->kind == TY_UNION);
}

static int is_aggregate(Type* type)
{
	return type != NULL && (type->kind == TY_STRUCT || type->kind == TY_UNION);
}

/* The x64 convention passes a structure of 1, 2, 4 or 8 bytes as an integer of
   that size, whatever its members, and any other by address. */
static int passes_as_integer(Type* type)
{
	return is_aggregate(type) && (type->size == 1 || type->size == 2 || type->size == 4 || type->size == 8);
}

static int passes_by_reference(Type* type)
{
	return is_aggregate(type) && !passes_as_integer(type);
}

/* The type a value of a C type has as an argument or a result. */
static IrType passed_type(Type* type)
{
	if (passes_as_integer(type)) return ir_integer_type(type->size);
	return is_aggregate(type) ? ir_pointer_type() : ir_type_of(type);
}

static int is_vector(Type* type)
{
	return type != NULL && type->kind == TY_VECTOR;
}

/* As passed_type, for an argument: a vector is passed by address, although it
   is returned in a register. */
static IrType argument_type(Type* type)
{
	return is_vector(type) ? ir_pointer_type() : passed_type(type);
}

/* The instruction that makes a zero of a type, with imm 0. */
static IrOp zero_op(IrType type)
{
	return ir_type_is_float(type) ? IR_FCONST : ir_type_is_vector(type) ? IR_VZERO : IR_CONST;
}

/* The DOS target has no convention for structures by value. */
static int refuse_by_value(Lower* lower, Type* type, int offset, int is_return)
{
	if (!is_aggregate(type) || target_kind() != TARGET_DOS) return 0;
	diag_error(lower->diagnostics, is_return ? "ddc.limit.aggregate-return" : "ddc.limit.aggregate-argument", offset,
	           is_return ? "returning aggregates by value is not supported on this target"
	                     : "passing aggregates by value is not supported on this target");
	return 1;
}

/* ------------------------------------------------------- block bookkeeping */

static void ensure_block_capacity(Lower* lower)
{
	int blocks = lower->func->block_count;
	int index;
	if (blocks > lower->sealed_capacity)
	{
		int capacity = lower->sealed_capacity != 0 ? lower->sealed_capacity : 8;
		while (capacity < blocks) capacity *= 2;
		lower->sealed = (char*)xrealloc(lower->sealed, (size_t)capacity);
		lower->entered = (char*)xrealloc(lower->entered, (size_t)capacity);
		lower->incomplete = (int**)xrealloc(lower->incomplete, (size_t)capacity * sizeof(int*));
		for (index = lower->sealed_capacity; index < capacity; index += 1)
		{
			lower->sealed[index] = 0;
			lower->entered[index] = 0;
			lower->incomplete[index] = NULL;
		}
		lower->sealed_capacity = capacity;
	}
	for (index = 0; index < lower->var_count; index += 1)
	{
		VarDefs* defs = &lower->defs[index];
		if (blocks > defs->capacity)
		{
			int capacity = defs->capacity != 0 ? defs->capacity : 8;
			int cursor;
			while (capacity < blocks) capacity *= 2;
			defs->values = (int*)xrealloc(defs->values, (size_t)capacity * sizeof(int));
			for (cursor = defs->capacity; cursor < capacity; cursor += 1) defs->values[cursor] = IR_NONE;
			defs->capacity = capacity;
		}
	}
}

static int new_block(Lower* lower, const char* label)
{
	int block = ir_block_new(lower->func, label);
	ensure_block_capacity(lower);
	return block;
}

static void add_edge(Lower* lower, int from, int to, int may_be_taken)
{
	if (may_be_taken && lower->entered[from]) lower->entered[to] = 1;
	intvec_push(&lower->func->blocks[to].preds, from);
}

/* Returns the block instructions should go into, creating one when the current
   block already ended with a terminator. */
static int open_block(Lower* lower)
{
	if (lower->current_block == IR_NONE)
	{
		lower->current_block = new_block(lower, "unreachable");
		lower->sealed[lower->current_block] = 1;
	}
	return lower->current_block;
}

static void emit_jump(Lower* lower, int target)
{
	int block;
	if (lower->current_block == IR_NONE) return;
	block = lower->current_block;
	ir_emit_jump(lower->func, block, target);
	add_edge(lower, block, target, 1);
	lower->current_block = IR_NONE;
}

/* The truth of a constant condition, when it has one that is not faulted. */
static int constant_truth(Node* node, int* truth)
{
	int faulted = 0;
	return parse_constant_truth(node, truth, &faulted) && !faulted;
}

/* Branches on condition, which was lowered from node, or from no one expression
   when node is NULL. Both edges are kept when node is constant, for the
   optimiser to fold, but only the one it takes counts as entering a block. */
static void emit_branch(Lower* lower, Node* node, int condition, int taken, int not_taken)
{
	int truth = 0;
	int constant = node != NULL && constant_truth(node, &truth);
	int block;
	if (lower->current_block == IR_NONE) return;
	block = lower->current_block;
	ir_emit_branch(lower->func, block, condition, taken, not_taken);
	add_edge(lower, block, taken, !constant || truth);
	if (not_taken != taken) add_edge(lower, block, not_taken, !constant || !truth);
	lower->current_block = IR_NONE;
}

/* Whether control can reach the code being lowered, so that a fault in it is
   reported. A block that no edge which may be taken enters is dead, and so is
   code that a constant condition excludes. A block that a later goto may yet enter has no edge yet,
   so faults in it go unreported rather than being reported on a guess. */
static int fault_reachable(const Lower* lower)
{
	int block = lower->current_block;
	if (block == IR_NONE || lower->excluded > 0) return 0;
	return lower->entered[block];
}

/* Reports a shift or division whose operands are both constant and which C
   leaves undefined, at the operator. Only where control reaches it: see
   docs/c23-conformance.md#constant-operations. */
static void check_constant_operation(Lower* lower, Node* node)
{
	long long left = 0;
	long long right = 0;
	long long result = 0;
	int left_faulted = 0;
	int right_faulted = 0;
	int bits;
	int is_unsigned;
	ConstFault fault;
	if (node->type == NULL || !fault_reachable(lower)) return;
	if (!parse_constant_integer(node->lhs, &left, &left_faulted) || left_faulted) return;
	if (!parse_constant_integer(node->rhs, &right, &right_faulted) || right_faulted) return;
	bits = node->type->size * 8;
	is_unsigned = node->type->is_unsigned;
	switch (node->kind)
	{
	case ND_SHL: fault = const_shift(left, right, bits, is_unsigned, 1, &result); break;
	case ND_SHR: fault = const_shift(left, right, bits, is_unsigned, 0, &result); break;
	case ND_DIV: fault = const_divide(left, right, bits, is_unsigned, 0, &result); break;
	default: fault = const_divide(left, right, bits, is_unsigned, 1, &result); break;
	}
	const_report(lower->diagnostics, fault, node->kind == ND_MOD, bits, node->offset);
}

/* ------------------------------------------------------- SSA  construction */

static void write_variable(Lower* lower, int variable, int block, int value)
{
	ensure_block_capacity(lower);
	lower->defs[variable].values[block] = value;
}

static int read_variable(Lower* lower, int variable, int block);

static void add_phi_operands(Lower* lower, int variable, int phi)
{
	IrFunc* function = lower->func;
	int block = function->insts[phi].block;
	IntVec pairs;
	int index;
	intvec_init(&pairs);
	for (index = 0; index < function->blocks[block].preds.count; index += 1)
	{
		int pred = function->blocks[block].preds.data[index];
		intvec_push(&pairs, pred);
		intvec_push(&pairs, read_variable(lower, variable, pred));
	}
	ir_set_extra(function, phi, pairs.data, pairs.count);
	intvec_free(&pairs);
}

static int read_variable_recursive(Lower* lower, int variable, int block)
{
	IrFunc* function = lower->func;
	int value;

	if (!lower->sealed[block])
	{
		value = ir_make(function, IR_PHI, lower->type_of_local[variable], IR_NONE, IR_NONE, IR_NONE);
		ir_attach_front(function, block, value);
		if (lower->incomplete[block] == NULL)
		{
			int index;
			lower->incomplete[block] = (int*)xmalloc(sizeof(int) *
			                                         (size_t)(lower->var_count > 0 ? lower->var_count : 1));
			for (index = 0; index < lower->var_count; index += 1) lower->incomplete[block][index] = IR_NONE;
		}
		lower->incomplete[block][variable] = value;
		write_variable(lower, variable, block, value);
		return value;
	}
	if (function->blocks[block].preds.count == 1)
	{
		value = read_variable(lower, variable, function->blocks[block].preds.data[0]);
		write_variable(lower, variable, block, value);
		return value;
	}
	if (function->blocks[block].preds.count == 0)
	{
		/* Unreachable or entry read of an uninitialised variable. */
		IrType local_type = lower->type_of_local[variable];
		value = ir_make(function, zero_op(local_type), local_type, IR_NONE, IR_NONE, IR_NONE);
		function->insts[value].imm = 0;
		ir_attach_front(function, block, value);
		write_variable(lower, variable, block, value);
		return value;
	}

	value = ir_make(function, IR_PHI, lower->type_of_local[variable], IR_NONE, IR_NONE, IR_NONE);
	ir_attach_front(function, block, value);
	write_variable(lower, variable, block, value);
	add_phi_operands(lower, variable, value);
	return value;
}

static int read_variable(Lower* lower, int variable, int block)
{
	int value;
	ensure_block_capacity(lower);
	value = lower->defs[variable].values[block];
	if (value != IR_NONE) return value;
	return read_variable_recursive(lower, variable, block);
}

static void seal_block(Lower* lower, int block)
{
	if (lower->sealed[block]) return;
	if (lower->incomplete[block] != NULL)
	{
		int index;
		for (index = 0; index < lower->var_count; index += 1)
		{
			int phi = lower->incomplete[block][index];
			if (phi != IR_NONE) add_phi_operands(lower, index, phi);
		}
		xfree(lower->incomplete[block]);
		lower->incomplete[block] = NULL;
	}
	lower->sealed[block] = 1;
}

/* Replaces every use of `from` with `to` across the function. */
static void replace_all_uses(IrFunc* function, int from, int to)
{
	int index;
	for (index = 0; index < function->inst_count; index += 1)
	{
		int count = ir_arg_count(function, index);
		int argument;
		for (argument = 0; argument < count; argument += 1)
		{
			if (ir_arg(function, index, argument) == from)
			{
				ir_set_arg(function, index, argument, to);
			}
		}
	}
}

/* A phi whose inputs are all one value (ignoring self references) is redundant. */
static void remove_trivial_phis(IrFunc* function)
{
	int changed = 1;
	while (changed)
	{
		int block;
		changed = 0;
		for (block = 0; block < function->block_count; block += 1)
		{
			IrBlock* info = &function->blocks[block];
			int cursor;
			int write = 0;
			for (cursor = 0; cursor < info->instructions.count; cursor += 1)
			{
				int id = info->instructions.data[cursor];
				IrInst* inst = &function->insts[id];
				int same = IR_NONE;
				int trivial = 1;
				int index;
				if (inst->op != IR_PHI)
				{
					info->instructions.data[write] = id;
					write += 1;
					continue;
				}
				for (index = 0; index < inst->extra_count / 2; index += 1)
				{
					int value = ir_arg(function, id, index);
					if (value == id || value == IR_NONE) continue;
					if (same == IR_NONE)
					{
						same = value;
					}
					else if (same != value)
					{
						trivial = 0;
						break;
					}
				}
				if (!trivial)
				{
					info->instructions.data[write] = id;
					write += 1;
					continue;
				}
				if (same == IR_NONE)
				{
					IrBlock* entry_block = &function->blocks[function->entry];
					int terminator = entry_block->instructions.count > 0
					                     ? entry_block->instructions.data[entry_block->instructions.count - 1]
					                     : IR_NONE;
					same = ir_make(function, zero_op((IrType)inst->type), (IrType)inst->type, IR_NONE, IR_NONE,
					               IR_NONE);
					function->insts[same].imm = 0;
					function->insts[same].block = function->entry;
					if (terminator != IR_NONE && ir_is_terminator((IrOp)function->insts[terminator].op))
					{
						entry_block->instructions.data[entry_block->instructions.count - 1] = same;
						intvec_push(&entry_block->instructions, terminator);
					}
					else
					{
						intvec_push(&entry_block->instructions, same);
					}
					info = &function->blocks[block];
				}
				replace_all_uses(function, id, same);
				function->insts[id].op = IR_NOP;
				changed = 1;
			}
			info->instructions.count = write;
		}
	}
}

/* Phi nodes must dominate their uses; a phi placed in the entry block by the
   trivial-phi fallback can end up after its users, so re-sort constants first. */
static void hoist_entry_constants(IrFunc* function)
{
	IrBlock* entry = &function->blocks[function->entry];
	IntVec ordered;
	int index;
	intvec_init(&ordered);
	for (index = 0; index < entry->instructions.count; index += 1)
	{
		int id = entry->instructions.data[index];
		if (function->insts[id].op == IR_PHI) intvec_push(&ordered, id);
	}
	for (index = 0; index < entry->instructions.count; index += 1)
	{
		int id = entry->instructions.data[index];
		if (function->insts[id].op != IR_PHI) intvec_push(&ordered, id);
	}
	intvec_clear(&entry->instructions);
	for (index = 0; index < ordered.count; index += 1)
	{
		intvec_push(&entry->instructions, ordered.data[index]);
	}
	intvec_free(&ordered);
}

/* ------------------------------------------------- address taken  analysis */

/* Walks `next` in a loop rather than by recursion, since a block's statements
   are a list as long as the function. */
static void mark_address_taken(Lower* lower, Node* node)
{
	for (; node != NULL; node = node->next)
	{
		if (node->kind == ND_ADDR && node->lhs != NULL && node->lhs->kind == ND_VAR && node->lhs->var != NULL &&
		    node->lhs->var->kind == OBJ_LOCAL && node->lhs->var->slot >= 0)
		{
			lower->in_memory[node->lhs->var->slot] = 1;
		}
		mark_address_taken(lower, node->lhs);
		mark_address_taken(lower, node->rhs);
		mark_address_taken(lower, node->cond);
		mark_address_taken(lower, node->then_arm);
		mark_address_taken(lower, node->else_arm);
		mark_address_taken(lower, node->init);
		mark_address_taken(lower, node->step);
		mark_address_taken(lower, node->body);
		mark_address_taken(lower, node->args);
		if (node->init_list != NULL)
		{
			InitElem* element;
			for (element = node->init_list; element != NULL; element = element->next)
			{
				mark_address_taken(lower, element->expr);
			}
		}
	}
}

/* ------------------------------------------------------------- expressions */

static int emit(Lower* lower, IrOp op, IrType type, int a, int b, int c)
{
	return ir_emit(lower->func, open_block(lower), op, type, a, b, c);
}

static int emit_const(Lower* lower, IrType type, long long value)
{
	return ir_emit_const(lower->func, open_block(lower), type, value);
}

static int emit_fconst(Lower* lower, IrType type, double value)
{
	int id = emit(lower, IR_FCONST, type, IR_NONE, IR_NONE, IR_NONE);
	if (type == IRT_F32)
	{
		float narrow = (float)value;
		unsigned int bits;
		memcpy(&bits, &narrow, sizeof(bits));
		lower->func->insts[id].imm = (long long)(unsigned long long)bits;
	}
	else
	{
		unsigned long long bits;
		memcpy(&bits, &value, sizeof(bits));
		lower->func->insts[id].imm = (long long)bits;
	}
	return id;
}

/* Converts an SSA value between the machine types implied by two C types. */
static int convert_value(Lower* lower, int value, Type* from, Type* to)
{
	IrType source = ir_type_of(from);
	IrType target = ir_type_of(to);
	if (value == IR_NONE) return value;
	if (to != NULL && to->kind == TY_VOID) return IR_NONE;
	if (source == target)
	{
		if (to != NULL && to->kind == TY_BOOL && from != NULL && from->kind != TY_BOOL)
		{
			int zero = emit_const(lower, source, 0);
			return emit(lower, IR_NE, IRT_I8, value, zero, IR_NONE);
		}
		return value;
	}

	if (ir_type_is_float(source) && ir_type_is_float(target))
	{
		return emit(lower, source == IRT_F32 ? IR_FPEXT : IR_FPTRUNC, target, value, IR_NONE, IR_NONE);
	}
	if (ir_type_is_float(source) && !ir_type_is_float(target))
	{
		if (to != NULL && to->kind == TY_BOOL)
		{
			int zero = emit_fconst(lower, source, 0.0);
			return emit(lower, IR_FNE, IRT_I8, value, zero, IR_NONE);
		}
		int converted = emit(lower, type_is_signed(to) ? IR_FPTOSI : IR_FPTOUI,
		                     ir_type_size(target) < 4 ? IRT_I32 : target, value, IR_NONE, IR_NONE);
		if (ir_type_size(target) < 4)
		{
			converted = emit(lower, IR_TRUNC, target, converted, IR_NONE, IR_NONE);
		}
		return converted;
	}
	if (!ir_type_is_float(source) && ir_type_is_float(target))
	{
		int widened = value;
		if (ir_type_size(source) < 4)
		{
			widened = emit(lower, type_is_signed(from) ? IR_SEXT : IR_ZEXT, IRT_I32, value, IR_NONE, IR_NONE);
		}
		return emit(lower, type_is_signed(from) ? IR_SITOFP : IR_UITOFP, target, widened, IR_NONE, IR_NONE);
	}

	if (to != NULL && to->kind == TY_BOOL)
	{
		int zero = emit_const(lower, source, 0);
		return emit(lower, IR_NE, IRT_I8, value, zero, IR_NONE);
	}
	if (ir_type_size(target) < ir_type_size(source))
	{
		return emit(lower, IR_TRUNC, target, value, IR_NONE, IR_NONE);
	}
	return emit(lower, type_is_signed(from) ? IR_SEXT : IR_ZEXT, target, value, IR_NONE, IR_NONE);
}

static int lower_address(Lower* lower, Node* node)
{
	if (node == NULL || lower->current_block == IR_NONE) return IR_NONE;
	switch (node->kind)
	{
	case ND_COMPOUND_LITERAL:
	{
		/* The object is materialised where it is evaluated, so a literal in a
		   loop is re-initialised on each iteration. */
		Obj* object = node->var;
		if (object == NULL) return IR_NONE;
		lower_initializer(lower, object, node->init_list);
		if (lower->current_block == IR_NONE) return IR_NONE;
		return frame_address(lower, lower->slot_of_local[object->slot]);
	}
	case ND_VAR:
	{
		Obj* object = node->var;
		if (object == NULL) return IR_NONE;
		if (object->kind == OBJ_LOCAL)
		{
			int slot = lower->slot_of_local[object->slot];
			if (lower->reference_of_local[object->slot] != IR_NONE) return lower->reference_of_local[object->slot];
			if (slot < 0)
			{
				diag_error(lower->diagnostics, "ddc.internal.address-of-register-local", node->offset,
				           "internal: address of register-allocated local '%s'",
				           object->name != NULL ? object->name : "?");
				return emit_const(lower, ir_pointer_type(), 0);
			}
			return frame_address(lower, slot);
		}
		return ir_emit_global_addr(lower->func, open_block(lower), object->name, 0);
	}
	case ND_DEREF: return lower_expression(lower, node->lhs);
	case ND_MEMBER:
	{
		int base = lower_address(lower, node->lhs);
		int offset;
		if (lower->current_block == IR_NONE) return IR_NONE;
		if (node->member == NULL || node->member->offset == 0) return base;
		offset = emit_const(lower, ir_pointer_type(), node->member->offset);
		return emit(lower, IR_ADD, ir_pointer_type(), base, offset, IR_NONE);
	}
	default:
		/* The value of a structure expression is the address of an object that
		   holds it, which is how `f().member` reads its member. */
		if (is_aggregate(node->type)) return lower_expression(lower, node);
		diag_error(lower->diagnostics, "ddc.type.not-addressable", node->offset, "expression is not addressable");
		return emit_const(lower, ir_pointer_type(), 0);
	}
}

static int frame_address(Lower* lower, int slot)
{
	int address = ir_emit_frame_addr(lower->func, open_block(lower), slot);
	int align = lower->func->slots[slot].align;
	if (align > 16)
	{
		int bias = emit_const(lower, ir_pointer_type(), align - 16);
		int mask = emit_const(lower, ir_pointer_type(), -(long long)align);
		address = emit(lower, IR_ADD, ir_pointer_type(), address, bias, IR_NONE);
		address = emit(lower, IR_AND, ir_pointer_type(), address, mask, IR_NONE);
	}
	return address;
}

static int emit_typed_load(Lower* lower, Type* type, int address)
{
	int id = ir_emit_load(lower->func, open_block(lower), ir_type_of(type), address, 0);
	if (type != NULL && type->is_volatile) lower->func->insts[id].flags |= IR_FLAG_VOLATILE;
	return id;
}

static int emit_typed_store(Lower* lower, Type* type, int address, int value)
{
	int id = ir_emit_store(lower->func, open_block(lower), ir_type_of(type), address, value, 0);
	if (type != NULL && type->is_volatile) lower->func->insts[id].flags |= IR_FLAG_VOLATILE;
	return id;
}

/* A stack slot. The frame is 16-byte aligned, so a stricter one has room for
   frame_address to align within it. */
static int new_slot(Lower* lower, int size, int align, const char* name)
{
	return ir_slot_new(lower->func, align > 16 ? size + align - 16 : size, align, name);
}

/* Loads the value of an lvalue expression. */
static int lower_load(Lower* lower, Node* node)
{
	int address;
	if (node->kind == ND_VAR && node->var != NULL && node->var->kind == OBJ_LOCAL && !lower->in_memory[node->var->slot])
	{
		return read_variable(lower, node->var->slot, open_block(lower));
	}
	if (type_needs_memory(node->type)) return lower_address(lower, node);
	address = lower_address(lower, node);
	if (lower->current_block == IR_NONE) return IR_NONE;
	return emit_typed_load(lower, node->type, address);
}

static void lower_store(Lower* lower, Node* target, int value)
{
	if (lower->current_block == IR_NONE) return;
	if (target->kind == ND_VAR && target->var != NULL && target->var->kind == OBJ_LOCAL &&
	    !lower->in_memory[target->var->slot])
	{
		write_variable(lower, target->var->slot, open_block(lower), value);
		return;
	}
	{
		int address = lower_address(lower, target);
		if (lower->current_block == IR_NONE) return;
		emit_typed_store(lower, target->type, address, value);
	}
}

static IrOp integer_op(NodeKind kind, Type* type)
{
	int is_unsigned = type != NULL && type->is_unsigned;
	switch (kind)
	{
	case ND_ADD: return IR_ADD;
	case ND_SUB: return IR_SUB;
	case ND_MUL: return IR_MUL;
	case ND_DIV: return is_unsigned ? IR_UDIV : IR_SDIV;
	case ND_MOD: return is_unsigned ? IR_UREM : IR_SREM;
	case ND_BITAND: return IR_AND;
	case ND_BITOR: return IR_OR;
	case ND_BITXOR: return IR_XOR;
	case ND_SHL: return IR_SHL;
	case ND_SHR: return is_unsigned ? IR_SHR : IR_SAR;
	default: return IR_NOP;
	}
}

static IrOp float_op(NodeKind kind)
{
	switch (kind)
	{
	case ND_ADD: return IR_FADD;
	case ND_SUB: return IR_FSUB;
	case ND_MUL: return IR_FMUL;
	case ND_DIV: return IR_FDIV;
	default: return IR_NOP;
	}
}

static int lower_comparison(Lower* lower, Node* node)
{
	int left = lower_expression(lower, node->lhs);
	int right = lower_expression(lower, node->rhs);
	Type* operand_type = node->arith_type != NULL ? node->arith_type : node->lhs->type;
	int is_unsigned = operand_type != NULL && operand_type->is_unsigned;
	IrOp op;
	if (lower->current_block == IR_NONE) return IR_NONE;
	if (operand_type != NULL && type_is_float(operand_type))
	{
		switch (node->kind)
		{
		case ND_EQ: op = IR_FEQ; break;
		case ND_NE: op = IR_FNE; break;
		case ND_LT: op = IR_FLT; break;
		default: op = IR_FLE; break;
		}
	}
	else
	{
		switch (node->kind)
		{
		case ND_EQ: op = IR_EQ; break;
		case ND_NE: op = IR_NE; break;
		case ND_LT: op = is_unsigned ? IR_ULT : IR_SLT; break;
		default: op = is_unsigned ? IR_ULE : IR_SLE; break;
		}
	}
	return emit(lower, op, int_ir(), left, right, IR_NONE);
}

/* Lowers a value that participates in control flow into a 0/1 integer. */
static int lower_truth(Lower* lower, Node* node)
{
	int value = lower_expression(lower, node);
	IrType type = ir_type_of(node->type);
	int zero;
	if (lower->current_block == IR_NONE) return IR_NONE;
	if (node->kind == ND_EQ || node->kind == ND_NE || node->kind == ND_LT || node->kind == ND_LE ||
	    node->kind == ND_LOGAND || node->kind == ND_LOGOR || node->kind == ND_NOT)
	{
		return value;
	}
	if (ir_type_is_float(type))
	{
		zero = emit_fconst(lower, type, 0.0);
		return emit(lower, IR_FNE, int_ir(), value, zero, IR_NONE);
	}
	zero = emit_const(lower, type, 0);
	return emit(lower, IR_NE, int_ir(), value, zero, IR_NONE);
}

static int lower_logical(Lower* lower, Node* node)
{
	int is_and = node->kind == ND_LOGAND;
	int right_block = new_block(lower, is_and ? "and.rhs" : "or.rhs");
	int join = new_block(lower, is_and ? "and.join" : "or.join");
	int left_value = lower_truth(lower, node->lhs);
	int short_circuit;
	int left_block;
	int right_value;
	int right_exit;
	int pairs[4];

	if (lower->current_block == IR_NONE) return IR_NONE;
	short_circuit = emit_const(lower, int_ir(), is_and ? 0 : 1);
	left_block = lower->current_block;
	if (is_and)
	{
		emit_branch(lower, node->lhs, left_value, right_block, join);
	}
	else
	{
		emit_branch(lower, node->lhs, left_value, join, right_block);
	}
	seal_block(lower, right_block);
	lower->current_block = right_block;
	{
		/* A constant left operand that decides the result leaves the right one
		   unevaluated, so its faults are not reported. */
		int truth = 0;
		int decided = constant_truth(node->lhs, &truth) && (is_and ? !truth : truth);
		if (decided) lower->excluded += 1;
		right_value = lower_truth(lower, node->rhs);
		if (decided) lower->excluded -= 1;
	}
	right_exit = lower->current_block;
	emit_jump(lower, join);
	seal_block(lower, join);
	lower->current_block = join;
	if (right_exit == IR_NONE) return short_circuit;

	pairs[0] = left_block;
	pairs[1] = short_circuit;
	pairs[2] = right_exit;
	pairs[3] = right_value;
	return ir_emit_phi(lower->func, join, int_ir(), pairs, 2);
}

static int lower_conditional(Lower* lower, Node* node)
{
	int then_block = new_block(lower, "cond.then");
	int else_block = new_block(lower, "cond.else");
	int join = new_block(lower, "cond.join");
	int condition = lower_truth(lower, node->cond);
	int truth = 0;
	int constant = constant_truth(node->cond, &truth);
	int then_value;
	int else_value;
	int then_exit;
	int else_exit;
	int pairs[4];

	if (lower->current_block == IR_NONE) return IR_NONE;
	emit_branch(lower, node->cond, condition, then_block, else_block);
	seal_block(lower, then_block);
	seal_block(lower, else_block);

	lower->current_block = then_block;
	if (constant && !truth) lower->excluded += 1;
	then_value = lower_expression(lower, node->then_arm);
	if (constant && !truth) lower->excluded -= 1;
	if (lower->current_block != IR_NONE && node->type != NULL && node->type->kind != TY_VOID)
	{
		then_value = convert_value(lower, then_value, node->then_arm->type, node->type);
	}
	then_exit = lower->current_block;
	emit_jump(lower, join);

	lower->current_block = else_block;
	if (constant && truth) lower->excluded += 1;
	else_value = lower_expression(lower, node->else_arm);
	if (constant && truth) lower->excluded -= 1;
	if (lower->current_block != IR_NONE && node->type != NULL && node->type->kind != TY_VOID)
	{
		else_value = convert_value(lower, else_value, node->else_arm->type, node->type);
	}
	else_exit = lower->current_block;
	emit_jump(lower, join);

	seal_block(lower, join);
	lower->current_block = then_exit == IR_NONE && else_exit == IR_NONE ? IR_NONE : join;
	if (node->type == NULL || node->type->kind == TY_VOID) return IR_NONE;
	if (then_exit == IR_NONE) return else_value;
	if (else_exit == IR_NONE) return then_value;
	pairs[0] = then_exit;
	pairs[1] = then_value;
	pairs[2] = else_exit;
	pairs[3] = else_value;
	return ir_emit_phi(lower->func, join, is_aggregate(node->type) ? ir_pointer_type() : ir_type_of(node->type), pairs,
	                   2);
}

static Obj* direct_function(Node* node)
{
	while (node != NULL)
	{
		if (node->kind == ND_CAST ||
		    (node->kind == ND_ADDR && node->lhs != NULL && node->lhs->type != NULL &&
		     node->lhs->type->kind == TY_FUNC) ||
		    (node->kind == ND_DEREF && node->type != NULL && node->type->kind == TY_FUNC))
		{
			node = node->lhs;
		}
		else
		{
			break;
		}
	}
	if (node != NULL && node->kind == ND_VAR && node->var != NULL && node->var->kind == OBJ_FUNCTION) return node->var;
	return NULL;
}

static void lower_aggregate_copy(Lower* lower, int destination, int source, int size)
{
	if (lower->current_block == IR_NONE) return;
	int id = emit(lower, IR_MEMCPY, IRT_VOID, destination, source, IR_NONE);
	lower->func->insts[id].imm = size;
}

/* A stack slot for a structure passed or returned by value, aligned as the
   convention requires of one passed by address. */
static int aggregate_temporary(Lower* lower, Type* type)
{
	return new_slot(lower, type->size, type->align > 16 ? type->align : 16, NULL);
}

static int lower_argument(Lower* lower, Node* argument)
{
	int value;
	if (refuse_by_value(lower, argument->type, argument->offset, 0))
	{
		return emit_const(lower, ir_pointer_type(), 0);
	}
	value = lower_expression(lower, argument);
	if (lower->current_block != IR_NONE && is_vector(argument->type))
	{
		int copy = frame_address(lower, aggregate_temporary(lower, argument->type));
		ir_emit_store(lower->func, open_block(lower), passed_type(argument->type), copy, value, 0);
		return copy;
	}
	if (lower->current_block == IR_NONE || !is_aggregate(argument->type)) return value;
	if (passes_as_integer(argument->type))
	{
		return ir_emit_load(lower->func, open_block(lower), passed_type(argument->type), value, 0);
	}
	/* The callee owns what it is given and may write to it, so it gets a copy.
	   A call's result is one already. */
	if (argument->kind != ND_CALL)
	{
		int copy = frame_address(lower, aggregate_temporary(lower, argument->type));
		lower_aggregate_copy(lower, copy, value, argument->type->size);
		value = copy;
	}
	return value;
}

static char signature_letter(IrType type)
{
	switch (type)
	{
	case IRT_VOID: return 'v';
	case IRT_I8: return 'b';
	case IRT_I32: return 'i';
	case IRT_I64: return 'l';
	case IRT_V2I64: return 'x';
	case IRT_V4I64: return 'y';
	case IRT_V8I64: return 'z';
	default: return '?';
	}
}

static int signature_accepts(char letter, Type* type)
{
	char given = signature_letter(ir_type_of(type));
	if (letter == '#') return given == 'i';
	if (letter == 'p') return type->kind == TY_PTR;
	return given == letter;
}

/* The intrinsic a call names: one the program declares as it is, and does not
   define. Anything else is an ordinary call. */
static int called_intrinsic(Obj* function)
{
	const char* signature;
	Param* parameter;
	int row;
	if (target_kind() != TARGET_WIN64 || function == NULL || function->is_definition || function->type == NULL ||
	    !function->type->has_prototype || function->type->is_variadic)
		return -1;
	row = intrinsic_find(function->name);
	if (row < 0) return -1;
	signature = intrinsic_table[row].signature;
	if (!signature_accepts(signature[0], function->type->base)) return -1;
	signature += 1;
	for (parameter = function->type->params; parameter != NULL; parameter = parameter->next)
	{
		if (*signature == '\0' || !signature_accepts(*signature, parameter->type)) return -1;
		signature += 1;
	}
	return *signature == '\0' ? row : -1;
}

static int lower_intrinsic(Lower* lower, Node* node, int row)
{
	const Intrinsic* intrinsic = &intrinsic_table[row];
	IrType type = ir_type_of(node->type);
	Node* argument = node->args;
	int values[3];
	long long constant = 0;
	int count = 0;
	int index;
	int id;
	values[0] = IR_NONE;
	values[1] = IR_NONE;
	values[2] = IR_NONE;
	for (index = 1; intrinsic->signature[index] != '\0' && argument != NULL; index += 1, argument = argument->next)
	{
		if (intrinsic->signature[index] == '#')
		{
			int faulted = 0;
			if (!parse_constant_integer(argument, &constant, &faulted) || faulted || constant < 0 || constant > 255)
			{
				diag_error(lower->diagnostics, "ddc.sema.intrinsic-immediate", argument->offset,
				           "argument %d of '%s' must be a constant from 0 to 255", index, intrinsic->name);
				constant = 0;
			}
			continue;
		}
		values[count] = lower_expression(lower, argument);
		if (lower->current_block == IR_NONE) return IR_NONE;
		count += 1;
	}
	switch (intrinsic->form)
	{
	case INTRINSIC_ZERO: return emit(lower, IR_VZERO, type, IR_NONE, IR_NONE, IR_NONE);
	case INTRINSIC_LOAD: return ir_emit_load(lower->func, open_block(lower), type, values[0], 0);
	case INTRINSIC_STORE:
		return ir_emit_store(lower->func, open_block(lower), (IrType)lower->func->insts[values[1]].type, values[0],
		                     values[1], 0);
	default: break;
	}
	id = emit(lower, intrinsic->form >= INTRINSIC_FIRST_EFFECT ? IR_INTRIN : IR_VEC, type, values[0], values[1],
	          values[2]);
	lower->func->insts[id].imm = row | (constant << 16);
	return id;
}

static int lower_call(Lower* lower, Node* node)
{
	IntVec arguments;
	Node* argument;
	const char* symbol = NULL;
	int callee = IR_NONE;
	int result;
	int is_variadic = 0;
	int returned = IR_NONE;
	Node* target = node->lhs;
	Obj* function = direct_function(target);

	int intrinsic = called_intrinsic(function);
	if (intrinsic >= 0) return lower_intrinsic(lower, node, intrinsic);

	intvec_init(&arguments);
	while (target != NULL && target->kind == ND_CAST) target = target->lhs;
	if (target != NULL && target->type != NULL && target->type->kind == TY_PTR && target->type->base != NULL &&
	    target->type->base->kind == TY_FUNC)
	{
		is_variadic = target->type->base->is_variadic || !target->type->base->has_prototype;
	}
	if (function != NULL)
	{
		symbol = function->name;
		if (function->type != NULL)
		{
			is_variadic = function->type->is_variadic || !function->type->has_prototype;
		}
	}
	else
	{
		callee = lower_expression(lower, node->lhs);
	}

	if (is_aggregate(node->type) && lower->current_block != IR_NONE)
	{
		refuse_by_value(lower, node->type, node->offset, 1);
		returned = frame_address(lower, aggregate_temporary(lower, node->type));
		if (passes_by_reference(node->type)) intvec_push(&arguments, returned);
	}
	for (argument = node->args; argument != NULL; argument = argument->next)
	{
		if (lower->current_block == IR_NONE) break;
		intvec_push(&arguments, lower_argument(lower, argument));
	}
	if (lower->current_block == IR_NONE)
	{
		intvec_free(&arguments);
		return IR_NONE;
	}

	result = ir_emit_call(lower->func, open_block(lower), passed_type(node->type), symbol, callee, arguments.data,
	                      arguments.count);
	if (is_variadic) lower->func->insts[result].flags |= IR_FLAG_VARIADIC_CALL;
	if (function != NULL && function->is_noreturn)
	{
		lower->func->insts[result].flags |= IR_FLAG_NORETURN;
		ir_emit(lower->func, lower->current_block, IR_UNREACHABLE, IRT_VOID, IR_NONE, IR_NONE, IR_NONE);
		lower->current_block = IR_NONE;
	}
	intvec_free(&arguments);
	if (lower->current_block == IR_NONE) return IR_NONE;
	if (returned == IR_NONE) return result;
	if (passes_as_integer(node->type))
	{
		ir_emit_store(lower->func, open_block(lower), passed_type(node->type), returned, result, 0);
	}
	return returned;
}

static int lower_compound_assign(Lower* lower, Node* node)
{
	Type* value_type = node->arith_type != NULL ? node->arith_type : node->type;
	int address = IR_NONE;
	int in_register = node->lhs->kind == ND_VAR && node->lhs->var != NULL && node->lhs->var->kind == OBJ_LOCAL &&
	                  !lower->in_memory[node->lhs->var->slot];
	int old_value;
	int right;
	int result;

	if (!in_register) address = lower_address(lower, node->lhs);
	if (lower->current_block == IR_NONE) return IR_NONE;
	old_value = in_register ? read_variable(lower, node->lhs->var->slot, open_block(lower))
	                        : emit_typed_load(lower, node->lhs->type, address);
	old_value = convert_value(lower, old_value, node->lhs->type, value_type);
	right = lower_expression(lower, node->rhs);
	if (lower->current_block == IR_NONE) return IR_NONE;

	if (node->lhs->type != NULL && node->lhs->type->kind == TY_PTR)
	{
		int scale = node->lhs->type->base != NULL ? node->lhs->type->base->size : 1;
		right = convert_value(lower, right, node->rhs->type, type_ptrdiff_t());
		if (scale != 1)
		{
			int factor = emit_const(lower, ir_pointer_type(), scale);
			right = emit(lower, IR_MUL, ir_pointer_type(), right, factor, IR_NONE);
		}
		result = emit(lower, node->op == ND_ADD ? IR_ADD : IR_SUB, ir_pointer_type(), old_value, right, IR_NONE);
	}
	else if (value_type != NULL && type_is_float(value_type))
	{
		right = convert_value(lower, right, node->rhs->type, value_type);
		result = emit(lower, float_op(node->op), ir_type_of(value_type), old_value, right, IR_NONE);
	}
	else if (node->op == ND_SHL || node->op == ND_SHR)
	{
		right = convert_value(lower, right, node->rhs->type, type_int());
		result = emit(lower, integer_op(node->op, value_type), ir_type_of(value_type), old_value, right, IR_NONE);
	}
	else
	{
		right = convert_value(lower, right, node->rhs->type, value_type);
		result = emit(lower, integer_op(node->op, value_type), ir_type_of(value_type), old_value, right, IR_NONE);
	}

	result = convert_value(lower, result, value_type, node->lhs->type);
	if (in_register)
	{
		write_variable(lower, node->lhs->var->slot, open_block(lower), result);
	}
	else
	{
		emit_typed_store(lower, node->lhs->type, address, result);
	}
	return result;
}

static int lower_post_increment(Lower* lower, Node* node)
{
	int in_register = node->lhs->kind == ND_VAR && node->lhs->var != NULL && node->lhs->var->kind == OBJ_LOCAL &&
	                  !lower->in_memory[node->lhs->var->slot];
	int address = IR_NONE;
	IrType type = ir_type_of(node->lhs->type);
	int old_value;
	int delta;
	int updated;

	if (!in_register) address = lower_address(lower, node->lhs);
	if (lower->current_block == IR_NONE) return IR_NONE;
	old_value = in_register ? read_variable(lower, node->lhs->var->slot, open_block(lower))
	                        : emit_typed_load(lower, node->lhs->type, address);

	if (ir_type_is_float(type))
	{
		delta = emit_fconst(lower, type, 1.0);
		updated = emit(lower, node->kind == ND_POSTINC ? IR_FADD : IR_FSUB, type, old_value, delta, IR_NONE);
	}
	else if (node->lhs->type != NULL && node->lhs->type->kind == TY_BOOL)
	{
		/* The arithmetic happens in int and the result converts back, so a
		   _Bool holds 1 after `b++` and toggles on `b--`. */
		int widened = convert_value(lower, old_value, node->lhs->type, type_int());
		delta = emit_const(lower, int_ir(), 1);
		updated = emit(lower, node->kind == ND_POSTINC ? IR_ADD : IR_SUB, int_ir(), widened, delta, IR_NONE);
		updated = convert_value(lower, updated, type_int(), node->lhs->type);
	}
	else
	{
		delta = emit_const(lower, type, node->int_value != 0 ? node->int_value : 1);
		updated = emit(lower, node->kind == ND_POSTINC ? IR_ADD : IR_SUB, type, old_value, delta, IR_NONE);
	}
	if (in_register)
	{
		write_variable(lower, node->lhs->var->slot, open_block(lower), updated);
	}
	else
	{
		emit_typed_store(lower, node->lhs->type, address, updated);
	}
	return old_value;
}

/* The position of a parameter among the function's parameters. */
static int parameter_index(Lower* lower, Obj* parameter)
{
	Obj* local;
	int index = lower->return_pointer != IR_NONE;
	for (local = lower->function_obj->locals; local != NULL && index < lower->func->param_count; local = local->next)
	{
		if (local->slot < 0) continue;
		if (local == parameter) return index;
		index += 1;
	}
	return -1;
}

/* A target without floating point at run time refuses a floating value where
   one would be computed. The parser has already folded the floating constant
   expressions that convert to an integer type. */
static int refuse_floating(Lower* lower, Node* node)
{
	if (target_model()->has_floating || node->type == NULL || !type_is_float(node->type)) return 0;
	diag_error(lower->diagnostics, "ddc.limit.floating-point", node->offset,
	           "floating-point arithmetic at run time is not supported on this target");
	return 1;
}

static int lower_expression(Lower* lower, Node* node)
{
	if (node == NULL || lower->current_block == IR_NONE) return IR_NONE;
	if (refuse_floating(lower, node)) return emit_const(lower, int_ir(), 0);

	switch (node->kind)
	{
	case ND_NUM: return emit_const(lower, ir_type_of(node->type), node->int_value);
	case ND_FNUM: return emit_fconst(lower, ir_type_of(node->type), node->float_value);
	case ND_VAR: return lower_load(lower, node);
	case ND_ARGS_ADDR:
	{
		int id = emit(lower, IR_ARGS_ADDR, ir_pointer_type(), IR_NONE, IR_NONE, IR_NONE);
		lower->func->insts[id].imm = parameter_index(lower, node->var);
		return id;
	}
	case ND_UNREACHABLE:
		/* Control must not arrive here. Terminating the block lets the
		   optimiser treat everything after it as dead. */
		ir_emit(lower->func, open_block(lower), IR_UNREACHABLE, IRT_VOID, IR_NONE, IR_NONE, IR_NONE);
		lower->current_block = IR_NONE;
		return IR_NONE;
	case ND_COMPOUND_LITERAL:
	{
		int address = lower_address(lower, node);
		if (lower->current_block == IR_NONE) return IR_NONE;
		if (type_needs_memory(node->type)) return address;
		return emit_typed_load(lower, node->type, address);
	}
	case ND_MEMBER: return lower_load(lower, node);
	case ND_DEREF:
		if (type_needs_memory(node->type)) return lower_expression(lower, node->lhs);
		return lower_load(lower, node);
	case ND_ADDR: return lower_address(lower, node->lhs);
	case ND_CAST:
	{
		int value = lower_expression(lower, node->lhs);
		return convert_value(lower, value, node->lhs->type, node->type);
	}
	case ND_NEG:
	{
		int value = lower_expression(lower, node->lhs);
		if (lower->current_block == IR_NONE) return IR_NONE;
		return emit(lower, type_is_float(node->type) ? IR_FNEG : IR_NEG, ir_type_of(node->type), value, IR_NONE,
		            IR_NONE);
	}
	case ND_BITNOT:
	{
		int value = lower_expression(lower, node->lhs);
		if (lower->current_block == IR_NONE) return IR_NONE;
		return emit(lower, IR_NOT, ir_type_of(node->type), value, IR_NONE, IR_NONE);
	}
	case ND_NOT:
	{
		int value = lower_truth(lower, node->lhs);
		if (lower->current_block == IR_NONE) return IR_NONE;
		int zero = emit_const(lower, int_ir(), 0);
		return emit(lower, IR_EQ, int_ir(), value, zero, IR_NONE);
	}
	case ND_ADD:
	case ND_SUB:
	case ND_MUL:
	case ND_DIV:
	case ND_MOD:
	case ND_BITAND:
	case ND_BITOR:
	case ND_BITXOR:
	case ND_SHL:
	case ND_SHR:
	{
		int left = lower_expression(lower, node->lhs);
		int right = lower_expression(lower, node->rhs);
		IrType type = ir_type_of(node->type);
		if (lower->current_block == IR_NONE) return IR_NONE;
		if (type_is_float(node->type))
		{
			return emit(lower, float_op(node->kind), type, left, right, IR_NONE);
		}
		if (node->kind == ND_DIV || node->kind == ND_MOD || node->kind == ND_SHL || node->kind == ND_SHR)
		{
			check_constant_operation(lower, node);
		}
		if (node->kind == ND_SHL || node->kind == ND_SHR)
		{
			right = convert_value(lower, right, node->rhs->type, type_int());
		}
		return emit(lower, integer_op(node->kind, node->type), type, left, right, IR_NONE);
	}
	case ND_EQ:
	case ND_NE:
	case ND_LT:
	case ND_LE: return lower_comparison(lower, node);
	case ND_LOGAND:
	case ND_LOGOR: return lower_logical(lower, node);
	case ND_COND: return lower_conditional(lower, node);
	case ND_COMMA: lower_expression(lower, node->lhs); return lower_expression(lower, node->rhs);
	case ND_ASSIGN:
	{
		if (node->type != NULL && type_needs_memory(node->type))
		{
			int destination = lower_address(lower, node->lhs);
			int source = lower_expression(lower, node->rhs);
			lower_aggregate_copy(lower, destination, source, node->type->size);
			return destination;
		}
		{
			int value = lower_expression(lower, node->rhs);
			lower_store(lower, node->lhs, value);
			return value;
		}
	}
	case ND_OP_ASSIGN: return lower_compound_assign(lower, node);
	case ND_POSTINC:
	case ND_POSTDEC: return lower_post_increment(lower, node);
	case ND_CALL: return lower_call(lower, node);
	default:
		diag_error(lower->diagnostics, "ddc.internal.cannot-lower", node->offset, "internal: cannot lower '%s'",
		           node_kind_name(node->kind));
		return emit_const(lower, int_ir(), 0);
	}
}

/* -------------------------------------------------------------- statements */

static void lower_initializer(Lower* lower, Obj* object, InitElem* elements)
{
	InitElem* element;
	int slot = lower->slot_of_local[object->slot];
	if (lower->current_block == IR_NONE) return;

	if (slot < 0)
	{
		/* Register local: a single scalar initialiser at offset zero. */
		if (elements != NULL && elements->expr != NULL)
		{
			int value = lower_expression(lower, elements->expr);
			if (lower->current_block == IR_NONE) return;
			write_variable(lower, object->slot, open_block(lower), value);
		}
		return;
	}

	if (type_needs_memory(object->type))
	{
		int base = frame_address(lower, slot);
		int zero = emit_const(lower, IRT_I8, 0);
		int id = emit(lower, IR_MEMSET, IRT_VOID, base, zero, IR_NONE);
		lower->func->insts[id].imm = object->type->size;
	}
	for (element = elements; element != NULL; element = element->next)
	{
		int base = frame_address(lower, slot);
		int address = base;
		if (element->offset != 0)
		{
			int offset = emit_const(lower, ir_pointer_type(), element->offset);
			address = emit(lower, IR_ADD, ir_pointer_type(), base, offset, IR_NONE);
		}
		if (element->raw != NULL)
		{
			int index;
			for (index = 0; index < element->raw_length; index += 1)
			{
				int byte_address = address;
				int value = emit_const(lower, IRT_I8, (long long)(signed char)element->raw[index]);
				if (index != 0)
				{
					int offset = emit_const(lower, ir_pointer_type(), index);
					byte_address = emit(lower, IR_ADD, ir_pointer_type(), address, offset, IR_NONE);
				}
				ir_emit_store(lower->func, open_block(lower), IRT_I8, byte_address, value, 0);
			}
			continue;
		}
		if (element->expr == NULL) continue;
		{
			int value = lower_expression(lower, element->expr);
			if (lower->current_block == IR_NONE) return;
			if (type_needs_memory(element->type))
			{
				lower_aggregate_copy(lower, address, value, element->type->size);
			}
			else
			{
				int store_id = emit_typed_store(lower, element->type, address, value);
				if (object->type != NULL && object->type->is_volatile)
				{
					lower->func->insts[store_id].flags |= IR_FLAG_VOLATILE;
				}
			}
		}
	}
}

static int find_label_block(Lower* lower, const char* name, int create)
{
	LabelBlock* entry;
	for (entry = lower->labels; entry != NULL; entry = entry->next)
	{
		if (entry->replay == lower->replay && strcmp(entry->name, name) == 0) return entry->block;
	}
	if (!create) return IR_NONE;
	entry = (LabelBlock*)arena_alloc(lower->arena, sizeof(LabelBlock));
	entry->name = name;
	entry->block = new_block(lower, name);
	entry->replay = lower->replay;
	entry->next = lower->labels;
	lower->labels = entry;
	return entry->block;
}

/* ------------------------------------------------------------------- defer */

static int scope_depth(FlowScope* scope)
{
	int depth = 0;
	for (; scope != NULL; scope = scope->parent) depth += 1;
	return depth;
}

static int defer_depth(Lower* lower)
{
	return scope_depth(lower->scope);
}

static void defer_initialize_scope(Lower* lower, FlowScope* scope)
{
	FlowDefer* entry;
	if (lower->current_block == IR_NONE) return;
	for (entry = scope->defers; entry != NULL; entry = entry->next)
	{
		int zero = emit_const(lower, int_ir(), 0);
		write_variable(lower, lower->function_obj->local_count + entry->index, open_block(lower), zero);
	}
}

static void defer_register(Lower* lower, Node* node)
{
	FlowDefer* entry;
	if (lower->current_block == IR_NONE) return;
	for (entry = lower->scope->defers; entry != NULL; entry = entry->next)
	{
		if (entry->node == node)
		{
			int one = emit_const(lower, int_ir(), 1);
			write_variable(lower, lower->function_obj->local_count + entry->index, open_block(lower), one);
			return;
		}
	}
}

/* Registration is idempotent. The flags also preserve a reached defer when a
   backward goto reaches an exit lexically before its declaration. */
static void defer_run_down_to(Lower* lower, int target)
{
	FlowScope* saved_scope = lower->scope;
	FlowScope* scope = saved_scope;
	int depth = scope_depth(scope);
	int saved_replay = lower->replay;
	for (; scope != NULL && depth > target; scope = scope->parent, depth -= 1)
	{
		FlowDefer* entry;
		for (entry = scope->defers; entry != NULL; entry = entry->next)
		{
			int variable = lower->function_obj->local_count + entry->index;
			int active;
			int body;
			int next;
			int zero;
			if (lower->current_block == IR_NONE) break;
			active = read_variable(lower, variable, open_block(lower));
			body = new_block(lower, "defer.body");
			next = new_block(lower, "defer.end");
			emit_branch(lower, NULL, active, body, next);
			seal_block(lower, body);
			lower->current_block = body;
			zero = emit_const(lower, int_ir(), 0);
			write_variable(lower, variable, body, zero);
			lower->scope = scope;
			lower->replay = ++lower->next_replay;
			lower_statement(lower, entry->node->body);
			if (lower->current_block != IR_NONE) emit_jump(lower, next);
			seal_block(lower, next);
			lower->current_block = next;
		}
	}
	lower->scope = saved_scope;
	lower->replay = saved_replay;
}

static FlowScope* common_scope(FlowScope* left, FlowScope* right)
{
	int left_depth = scope_depth(left);
	int right_depth = scope_depth(right);
	while (left_depth > right_depth)
	{
		left = left->parent;
		left_depth -= 1;
	}
	while (right_depth > left_depth)
	{
		right = right->parent;
		right_depth -= 1;
	}
	while (left != right)
	{
		left = left->parent;
		right = right->parent;
	}
	return left;
}

static void lower_goto(Lower* lower, Node* node)
{
	FlowPoint* destination = parse_flow_label(&lower->flow, node->label);
	FlowScope* shared;
	FlowScope* entered;
	int target = find_label_block(lower, node->label, 1);
	if (destination == NULL) return; /* The parser diagnoses undefined labels. */
	shared = common_scope(lower->scope, destination->scope);
	defer_run_down_to(lower, scope_depth(shared));
	/* A legal jump into a block lands before its first defer. Its ordinary
	   entry initialization is bypassed, so initialize these scopes on the edge. */
	for (entered = destination->scope; entered != shared; entered = entered->parent)
	{
		defer_initialize_scope(lower, entered);
	}
	emit_jump(lower, target);
}

/* Collects the switch cases in source order so the dispatch chain is stable. */
static void collect_cases(Node* node, PtrVec* cases)
{
	for (; node != NULL; node = node->next)
	{
		if (node->kind == ND_SWITCH || node->kind == ND_DEFER) continue;
		if (node->kind == ND_CASE) ptrvec_push(cases, node);
		if (node->kind == ND_CASE || node->kind == ND_LABEL) collect_cases(node->lhs, cases);
		collect_cases(node->then_arm, cases);
		collect_cases(node->else_arm, cases);
		collect_cases(node->body, cases);
	}
}

static int case_block_for(Lower* lower, Node* node)
{
	CaseBlock* entry;
	for (entry = lower->case_blocks; entry != NULL; entry = entry->next)
	{
		if (entry->node == node) return entry->block;
	}
	entry = (CaseBlock*)arena_alloc(lower->arena, sizeof(CaseBlock));
	entry->node = node;
	entry->block = new_block(lower, node->is_default ? "default" : "case");
	entry->next = lower->case_blocks;
	lower->case_blocks = entry;
	return entry->block;
}

static int case_dispatch_block(Lower* lower, Node* node)
{
	FlowScope* destination = parse_flow_point(&lower->flow, node)->scope;
	FlowScope* shared = common_scope(lower->scope, destination);
	FlowScope* entered;
	int saved = lower->current_block;
	int dispatch;
	for (entered = destination; entered != shared; entered = entered->parent)
	{
		if (entered->defers != NULL) break;
	}
	if (entered == shared) return case_block_for(lower, node);
	dispatch = new_block(lower, "switch.enter");
	lower->entered[dispatch] = lower->entered[saved];
	lower->current_block = dispatch;
	for (entered = destination; entered != shared; entered = entered->parent)
	{
		defer_initialize_scope(lower, entered);
	}
	emit_jump(lower, case_block_for(lower, node));
	lower->current_block = saved;
	return dispatch;
}

static void lower_switch(Lower* lower, Node* node)
{
	PtrVec cases;
	int value = lower_expression(lower, node->cond);
	int break_target = new_block(lower, "switch.end");
	CaseBlock* saved_cases = lower->case_blocks;
	int index;

	lower->case_blocks = NULL;
	ptrvec_init(&cases);
	collect_cases(node->body, &cases);

	/* Create every destination first so the dispatch chain and the fallthrough
	   edges inside the body can both target them. */
	for (index = 0; index < cases.count; index += 1) case_block_for(lower, (Node*)cases.data[index]);

	for (index = 0; index < cases.count; index += 1)
	{
		Node* entry = (Node*)cases.data[index];
		IrType cond_ir = ir_type_of(node->cond->type);
		int bits = ir_type_size(cond_ir) * 8;
		unsigned long long mask = bits >= 64 ? ~0ull : ((1ull << bits) - 1ull);
		int is_unsigned = node->cond->type != NULL && node->cond->type->is_unsigned;
		unsigned long long low_raw = (unsigned long long)entry->int_value & mask;
		unsigned long long high_raw = (unsigned long long)entry->case_end & mask;
		long long low = (long long)((!is_unsigned && bits < 64 && (low_raw >> (bits - 1)) != 0) ? (low_raw | ~mask)
		                                                                                        : low_raw);
		long long high = (long long)((!is_unsigned && bits < 64 && (high_raw >> (bits - 1)) != 0) ? (high_raw | ~mask)
		                                                                                          : high_raw);
		int target;
		int next_test;
		int condition;
		if (lower->current_block == IR_NONE) break;
		if (entry->is_default) continue;
		if (low != high && (is_unsigned ? high_raw < low_raw : high < low)) continue;
		target = case_dispatch_block(lower, entry);
		next_test = new_block(lower, "switch.test");
		if (low == high)
		{
			int constant = emit_const(lower, cond_ir, low);
			condition = emit(lower, IR_EQ, int_ir(), value, constant, IR_NONE);
		}
		else
		{
			int base = emit_const(lower, cond_ir, low);
			int span = emit_const(lower, cond_ir, (long long)((high_raw - low_raw) & mask));
			int diff = emit(lower, IR_SUB, cond_ir, value, base, IR_NONE);
			condition = emit(lower, IR_ULE, int_ir(), diff, span, IR_NONE);
		}
		emit_branch(lower, NULL, condition, target, next_test);
		seal_block(lower, next_test);
		lower->current_block = next_test;
	}
	if (lower->current_block != IR_NONE)
	{
		if (node->default_case != NULL)
		{
			emit_jump(lower, case_dispatch_block(lower, node->default_case));
		}
		else
		{
			emit_jump(lower, break_target);
		}
	}

	/* Statements before the first case label are unreachable, so the body
	   starts in a fresh block with no predecessors. */
	lower->current_block = IR_NONE;
	intvec_push(&lower->break_stack, break_target);
	intvec_push(&lower->break_defer_depth, defer_depth(lower));
	lower_statement(lower, node->body);
	if (lower->current_block != IR_NONE) emit_jump(lower, break_target);
	lower->break_stack.count -= 1;
	lower->break_defer_depth.count -= 1;

	for (index = 0; index < cases.count; index += 1)
	{
		seal_block(lower, case_block_for(lower, (Node*)cases.data[index]));
	}
	seal_block(lower, break_target);
	lower->current_block = break_target;

	ptrvec_free(&cases);
	lower->case_blocks = saved_cases;
}

static void lower_statement(Lower* lower, Node* node)
{
	if (node == NULL) return;

	switch (node->kind)
	{
	case ND_BLOCK:
	{
		Node* statement;
		int depth = defer_depth(lower);
		FlowScope* saved_scope = lower->scope;
		lower->scope = parse_flow_point(&lower->flow, node)->scope;
		defer_initialize_scope(lower, lower->scope);
		for (statement = node->body; statement != NULL; statement = statement->next)
		{
			lower_statement(lower, statement);
		}
		/* Falling off the end of the block is an exit like any other. */
		if (lower->current_block != IR_NONE) defer_run_down_to(lower, depth);
		lower->scope = saved_scope;
		return;
	}
	case ND_DEFER: defer_register(lower, node); return;
	case ND_EXPR_STMT: lower_expression(lower, node->lhs); return;
	case ND_VAR_DECL:
		/* `= {}` yields no elements but must still zero the object. */
		if (node->init_list != NULL || node->has_initializer)
		{
			lower_initializer(lower, node->var, node->init_list);
		}
		return;
	case ND_RETURN:
	{
		int value = IR_NONE;
		/* N3199: the result is evaluated before the deferred statements run,
		   so a defer that mutates the returned variable cannot change it.
		   Building SSA during this walk gives that for free. */
		if (node->lhs != NULL) value = lower_expression(lower, node->lhs);
		if (lower->current_block == IR_NONE) return;
		if (node->lhs != NULL && is_aggregate(node->lhs->type))
		{
			Type* type = node->lhs->type;
			if (lower->return_pointer != IR_NONE)
			{
				lower_aggregate_copy(lower, lower->return_pointer, value, type->size);
				value = lower->return_pointer;
			}
			else
			{
				value = ir_emit_load(lower->func, open_block(lower), passed_type(type), value, 0);
			}
		}
		defer_run_down_to(lower, 0);
		if (lower->current_block == IR_NONE) return;
		ir_emit_return(lower->func, open_block(lower), value);
		lower->current_block = IR_NONE;
		return;
	}
	case ND_IF:
	{
		int then_block = new_block(lower, "if.then");
		int else_block = node->else_arm != NULL ? new_block(lower, "if.else") : IR_NONE;
		int join = new_block(lower, "if.join");
		int condition = lower_truth(lower, node->cond);
		int truth = 0;
		int constant = constant_truth(node->cond, &truth);
		emit_branch(lower, node->cond, condition, then_block, else_block != IR_NONE ? else_block : join);
		seal_block(lower, then_block);
		if (else_block != IR_NONE) seal_block(lower, else_block);

		lower->current_block = then_block;
		if (constant && !truth) lower->excluded += 1;
		lower_statement(lower, node->then_arm);
		if (constant && !truth) lower->excluded -= 1;
		if (lower->current_block != IR_NONE) emit_jump(lower, join);

		if (else_block != IR_NONE)
		{
			lower->current_block = else_block;
			if (constant && truth) lower->excluded += 1;
			lower_statement(lower, node->else_arm);
			if (constant && truth) lower->excluded -= 1;
			if (lower->current_block != IR_NONE) emit_jump(lower, join);
		}
		seal_block(lower, join);
		lower->current_block = join;
		return;
	}
	case ND_WHILE:
	{
		int header = new_block(lower, "while.header");
		int body = new_block(lower, "while.body");
		int exit_block = new_block(lower, "while.end");
		int condition;
		int truth = 0;
		int constant = constant_truth(node->cond, &truth);
		emit_jump(lower, header);
		lower->current_block = header;
		condition = lower_truth(lower, node->cond);
		emit_branch(lower, node->cond, condition, body, exit_block);
		seal_block(lower, body);

		intvec_push(&lower->break_stack, exit_block);
		intvec_push(&lower->continue_stack, header);
		intvec_push(&lower->break_defer_depth, defer_depth(lower));
		intvec_push(&lower->continue_defer_depth, defer_depth(lower));
		lower->current_block = body;
		if (constant && !truth) lower->excluded += 1;
		lower_statement(lower, node->body);
		if (constant && !truth) lower->excluded -= 1;
		if (lower->current_block != IR_NONE) emit_jump(lower, header);
		lower->break_stack.count -= 1;
		lower->continue_stack.count -= 1;
		lower->break_defer_depth.count -= 1;
		lower->continue_defer_depth.count -= 1;

		seal_block(lower, header);
		seal_block(lower, exit_block);
		lower->current_block = exit_block;
		return;
	}
	case ND_DO:
	{
		int body = new_block(lower, "do.body");
		int latch = new_block(lower, "do.latch");
		int exit_block = new_block(lower, "do.end");
		int condition;
		emit_jump(lower, body);

		intvec_push(&lower->break_stack, exit_block);
		intvec_push(&lower->continue_stack, latch);
		intvec_push(&lower->break_defer_depth, defer_depth(lower));
		intvec_push(&lower->continue_defer_depth, defer_depth(lower));
		lower->current_block = body;
		lower_statement(lower, node->body);
		if (lower->current_block != IR_NONE) emit_jump(lower, latch);
		lower->break_stack.count -= 1;
		lower->continue_stack.count -= 1;
		lower->break_defer_depth.count -= 1;
		lower->continue_defer_depth.count -= 1;

		seal_block(lower, latch);
		lower->current_block = latch;
		condition = lower_truth(lower, node->cond);
		emit_branch(lower, node->cond, condition, body, exit_block);

		seal_block(lower, body);
		seal_block(lower, exit_block);
		lower->current_block = exit_block;
		return;
	}
	case ND_FOR:
	{
		int header = new_block(lower, "for.header");
		int body = new_block(lower, "for.body");
		int step_block = new_block(lower, "for.step");
		int exit_block = new_block(lower, "for.end");
		Node* statement;
		int truth = 0;
		int never_runs = node->cond != NULL && constant_truth(node->cond, &truth) && !truth;

		for (statement = node->init; statement != NULL; statement = statement->next)
		{
			lower_statement(lower, statement);
		}
		emit_jump(lower, header);
		lower->current_block = header;
		if (node->cond != NULL)
		{
			int condition = lower_truth(lower, node->cond);
			emit_branch(lower, node->cond, condition, body, exit_block);
		}
		else
		{
			emit_jump(lower, body);
		}
		seal_block(lower, body);

		intvec_push(&lower->break_stack, exit_block);
		intvec_push(&lower->continue_stack, step_block);
		intvec_push(&lower->break_defer_depth, defer_depth(lower));
		intvec_push(&lower->continue_defer_depth, defer_depth(lower));
		lower->current_block = body;
		if (never_runs) lower->excluded += 1;
		lower_statement(lower, node->body);
		if (lower->current_block != IR_NONE) emit_jump(lower, step_block);
		lower->break_stack.count -= 1;
		lower->continue_stack.count -= 1;
		lower->break_defer_depth.count -= 1;
		lower->continue_defer_depth.count -= 1;

		seal_block(lower, step_block);
		lower->current_block = step_block;
		if (node->step != NULL) lower_expression(lower, node->step);
		if (never_runs) lower->excluded -= 1;
		emit_jump(lower, header);

		seal_block(lower, header);
		seal_block(lower, exit_block);
		lower->current_block = exit_block;
		return;
	}
	case ND_BREAK:
		if (lower->break_stack.count == 0)
		{
			diag_error(lower->diagnostics, "ddc.sema.break-outside-loop", node->offset,
			           "'break' outside of a loop or switch");
			return;
		}
		defer_run_down_to(lower, lower->break_defer_depth.data[lower->break_defer_depth.count - 1]);
		emit_jump(lower, lower->break_stack.data[lower->break_stack.count - 1]);
		return;
	case ND_CONTINUE:
		if (lower->continue_stack.count == 0)
		{
			diag_error(lower->diagnostics, "ddc.sema.continue-outside-loop", node->offset,
			           "'continue' outside of a loop");
			return;
		}
		defer_run_down_to(lower, lower->continue_defer_depth.data[lower->continue_defer_depth.count - 1]);
		emit_jump(lower, lower->continue_stack.data[lower->continue_stack.count - 1]);
		return;
	case ND_LABEL:
	{
		int target = find_label_block(lower, node->label, 1);
		if (lower->current_block != IR_NONE) emit_jump(lower, target);
		lower->current_block = target;
		lower_statement(lower, node->lhs);
		return;
	}
	case ND_GOTO: lower_goto(lower, node); return;
	case ND_CASE:
	{
		int target = case_block_for(lower, node);
		if (lower->current_block != IR_NONE) emit_jump(lower, target);
		lower->current_block = target;
		lower_statement(lower, node->lhs);
		return;
	}
	case ND_SWITCH:
	{
		/* The lowering does not identify the case a constant control reaches, so
		   a switch on a constant has its faults left unreported. */
		long long control = 0;
		int faulted = 0;
		int constant = parse_constant_integer(node->cond, &control, &faulted) && !faulted;
		if (constant) lower->excluded += 1;
		lower_switch(lower, node);
		if (constant) lower->excluded -= 1;
		return;
	}
	default: lower_expression(lower, node); return;
	}
}

/* ---------------------------------------------------------------- function */

static void lower_function(Lower* lower, IrModule* module, Obj* object)
{
	Type* type = object->type;
	Param* param;
	Obj* local;
	int index;
	int entry;
	int slot_count;
	int hidden = passes_by_reference(type->base) && target_kind() != TARGET_DOS;

	lower->function_obj = object;
	lower->return_pointer = IR_NONE;
	lower->func = ir_func_new(module, object->name, passed_type(type->base), type->param_count + hidden);
	lower->func->is_variadic = type->is_variadic;
	lower->func->is_static = object->is_static;
	lower->func->source_offset = object->offset;
	refuse_by_value(lower, type->base, object->offset, 1);
	for (param = type->params; param != NULL; param = param->next)
	{
		refuse_by_value(lower, param->type, param->offset, 0);
	}
	if (!target_model()->has_floating)
	{
		int floating = type_is_float(type->base);
		for (param = type->params; param != NULL; param = param->next) floating |= type_is_float(param->type);
		if (floating)
		{
			diag_error(lower->diagnostics, "ddc.limit.floating-point", object->offset,
			           "floating-point arithmetic at run time is not supported on this target");
		}
	}

	parse_control_flow(object->body, lower->arena, &lower->flow);
	lower->scope = NULL;
	lower->replay = 0;
	lower->next_replay = 0;
	lower->var_count = object->local_count + lower->flow.defer_count;
	slot_count = lower->var_count > 0 ? lower->var_count : 1;
	lower->defs = (VarDefs*)xcalloc((size_t)slot_count, sizeof(VarDefs));
	for (index = 0; index < slot_count; index += 1)
	{
		lower->defs[index].values = NULL;
		lower->defs[index].capacity = 0;
	}
	lower->slot_of_local = (int*)xmalloc(sizeof(int) * (size_t)slot_count);
	lower->type_of_local = (IrType*)xmalloc(sizeof(IrType) * (size_t)slot_count);
	lower->in_memory = (unsigned char*)xcalloc((size_t)slot_count, 1);
	lower->reference_of_local = (int*)xmalloc(sizeof(int) * (size_t)slot_count);
	for (index = 0; index < slot_count; index += 1)
	{
		lower->slot_of_local[index] = -1;
		lower->reference_of_local[index] = IR_NONE;
	}
	for (index = object->local_count; index < lower->var_count; index += 1)
	{
		lower->type_of_local[index] = int_ir();
	}

	for (local = object->locals; local != NULL; local = local->next)
	{
		if (local->slot < 0) continue;
		lower->type_of_local[local->slot] = ir_type_of(local->type);
		if (type_needs_memory(local->type)) lower->in_memory[local->slot] = 1;
		if (local->type != NULL && local->type->is_volatile) lower->in_memory[local->slot] = 1;
		/* A compound literal is addressable by construction, so it always
		   needs a stack slot even when its type would fit in a register. */
		if (local->is_compound_literal) lower->in_memory[local->slot] = 1;
	}
	mark_address_taken(lower, object->body);

	entry = new_block(lower, "entry");
	lower->sealed[entry] = 1;
	lower->entered[entry] = 1;
	lower->current_block = entry;

	if (hidden)
	{
		lower->func->param_types[0] = ir_pointer_type();
		lower->return_pointer = ir_emit(lower->func, entry, IR_ARG, ir_pointer_type(), IR_NONE, IR_NONE, IR_NONE);
		lower->func->insts[lower->return_pointer].imm = 0;
	}

	/* A structure passed by address is the caller's copy, made for this call,
	   and is the parameter itself. */
	index = hidden;
	for (local = object->locals; local != NULL && index < lower->func->param_count; local = local->next)
	{
		if (local->slot < 0) continue;
		if (passes_by_reference(local->type))
		{
			int value = ir_emit(lower->func, entry, IR_ARG, ir_pointer_type(), IR_NONE, IR_NONE, IR_NONE);
			lower->func->insts[value].imm = index;
			lower->reference_of_local[local->slot] = value;
		}
		index += 1;
	}

	for (local = object->locals; local != NULL; local = local->next)
	{
		if (local->slot < 0 || !lower->in_memory[local->slot]) continue;
		if (lower->reference_of_local[local->slot] != IR_NONE) continue;
		lower->slot_of_local[local->slot] = new_slot(lower, local->type->size,
		                                             local->align > 0 ? local->align : local->type->align, local->name);
	}

	/* Bind the other incoming parameters. */
	index = hidden;
	for (local = object->locals; local != NULL && index < lower->func->param_count; local = local->next)
	{
		int value;
		IrType passed = argument_type(local->type);
		if (local->slot < 0) continue;
		lower->func->param_types[index] = passed;
		if (lower->reference_of_local[local->slot] != IR_NONE)
		{
			index += 1;
			continue;
		}
		value = ir_emit(lower->func, entry, IR_ARG, passed, IR_NONE, IR_NONE, IR_NONE);
		lower->func->insts[value].imm = index;
		if (is_vector(local->type))
		{
			passed = passed_type(local->type);
			value = ir_emit_load(lower->func, entry, passed, value, 0);
		}
		if (lower->in_memory[local->slot])
		{
			int address = frame_address(lower, lower->slot_of_local[local->slot]);
			ir_emit_store(lower->func, entry, passed, address, value, 0);
		}
		else
		{
			write_variable(lower, local->slot, entry, value);
		}
		index += 1;
	}

	lower_statement(lower, object->body);

	/* Fall off the end of the function: return zero for main, void otherwise. */
	if (lower->current_block != IR_NONE)
	{
		if (type->base != NULL && type->base->kind != TY_VOID)
		{
			IrType passed = passed_type(type->base);
			int zero = lower->return_pointer;
			if (zero == IR_NONE)
			{
				zero = emit(lower, zero_op(passed), passed, IR_NONE, IR_NONE, IR_NONE);
			}
			ir_emit_return(lower->func, open_block(lower), zero);
		}
		else
		{
			ir_emit_return(lower->func, open_block(lower), IR_NONE);
		}
		lower->current_block = IR_NONE;
	}

	for (index = 0; index < lower->func->block_count; index += 1) seal_block(lower, index);

	/* Blocks that were created but never given a terminator are unreachable. */
	for (index = 0; index < lower->func->block_count; index += 1)
	{
		IrBlock* block = &lower->func->blocks[index];
		int last;
		if (block->instructions.count == 0)
		{
			ir_emit(lower->func, index, IR_UNREACHABLE, IRT_VOID, IR_NONE, IR_NONE, IR_NONE);
			continue;
		}
		last = block->instructions.data[block->instructions.count - 1];
		if (!ir_is_terminator((IrOp)lower->func->insts[last].op))
		{
			ir_emit(lower->func, index, IR_UNREACHABLE, IRT_VOID, IR_NONE, IR_NONE, IR_NONE);
		}
	}

	remove_trivial_phis(lower->func);
	hoist_entry_constants(lower->func);
	ir_analyze(lower->func);

	for (index = 0; index < slot_count; index += 1) xfree(lower->defs[index].values);
	xfree(lower->defs);
	xfree(lower->slot_of_local);
	xfree(lower->reference_of_local);
	xfree(lower->type_of_local);
	xfree(lower->in_memory);
	xfree(lower->sealed);
	xfree(lower->entered);
	for (index = 0; index < lower->sealed_capacity; index += 1) xfree(lower->incomplete[index]);
	xfree(lower->incomplete);
	lower->defs = NULL;
	lower->sealed = NULL;
	lower->entered = NULL;
	lower->incomplete = NULL;
	lower->sealed_capacity = 0;
	lower->labels = NULL;
	intvec_clear(&lower->break_stack);
	intvec_clear(&lower->continue_stack);
	intvec_clear(&lower->break_defer_depth);
	intvec_clear(&lower->continue_defer_depth);
}

int lower_translation_unit(TranslationUnit* unit, Diagnostics* diagnostics, Arena* arena, IrModule* module)
{
	Lower lower;
	Obj* object;
	memset(&lower, 0, sizeof(lower));
	lower.module = module;
	lower.arena = arena;
	lower.diagnostics = diagnostics;
	lower.current_block = IR_NONE;
	intvec_init(&lower.break_stack);
	intvec_init(&lower.continue_stack);
	intvec_init(&lower.break_defer_depth);
	intvec_init(&lower.continue_defer_depth);
	ir_module_init(module, arena);

	for (object = unit->globals; object != NULL; object = object->next)
	{
		if (object->kind != OBJ_FUNCTION || !object->is_definition) continue;
		lower_function(&lower, module, object);
	}

	intvec_free(&lower.break_stack);
	intvec_free(&lower.continue_stack);
	intvec_free(&lower.break_defer_depth);
	intvec_free(&lower.continue_defer_depth);
	return diagnostics->error_count == 0;
}
