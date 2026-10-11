/* The 16-bit DOS backend. See i86.h and docs/design.md#the-dos-backend.

   AX and BX are scratch: any instruction's code may use them, so a value is
   in them only on its way from the instruction that computes it to the next
   one, its only use. CX, DX, SI and DI hold values, a 32-bit value in any two
   of them, and a 64-bit value always lives in the frame; BP is the frame
   pointer. A value cannot live in a register across a point that destroys it:
   DX at a multiply or divide, CX at a shift by CL, both at a call, SI and DI
   at a block copy. */
#include "i86.h"

#include "target.h"

#include <stdlib.h>
#include <string.h>

#define PARTS 4
#define ALLOCATABLE 4
#define BIT(reg) (1 << (reg))

static const int allocatable[ALLOCATABLE] = {I86_CX, I86_DX, I86_SI, I86_DI};

typedef enum
{
	VALUE_NONE = 0, /* nothing the generated code keeps: void, or folded into its users */
	VALUE_LIVE,     /* in registers, or in its home in the frame */
	VALUE_CONST,    /* an immediate wherever it is used */
	VALUE_GLOBAL,   /* an address the linker writes as an immediate */
	VALUE_FRAME,    /* BP plus an offset: a local object, or the incoming arguments */
	VALUE_FUSED     /* a comparison emitted with the branch that tests it */
} ValueKind;

typedef enum
{
	LOC_NONE = 0,
	LOC_REG,
	LOC_MEM,  /* the word at [BP + offset] */
	LOC_IMM,  /* a word, plus the address of symbol when there is one */
	LOC_FRAME /* the value BP + offset */
} LocKind;

typedef struct
{
	int kind;
	int reg;
	int offset;
	int value;
	const char* symbol;
} Loc;

/* A memory reference: an optional frame base, up to two values held in
   registers, a symbol and a displacement. */
typedef struct
{
	int frame;       /* 0 none, 1 an IR stack slot, 2 the incoming arguments */
	int frame_index; /* the slot, or the parameter the address is just past */
	const char* symbol;
	long long displacement;
	int terms[2];
	int term_count;
} Address;

typedef struct
{
	Loc destination;
	Loc source;
	int done;
} Move;

typedef struct
{
	IrFunc* func;
	Diagnostics* diagnostics;
	I86Asm as;
	I86Cpu cpu;
	int failed;

	IntVec order;  /* instruction ids in layout order: a position is an index here */
	IntVec layout; /* block ids in layout order */
	int* block_start;
	int* block_end;
	int* block_label;

	unsigned char* kind;
	unsigned char* needed;
	Address* address;
	int* use_count;
	int* regs; /* PARTS per value: the register of each part, or -1 */
	int* home; /* BP offset of a value's home in the frame, when has_home */
	unsigned char* has_home;
	int* start;
	int* end;
	int* weight;
	int* phi_hint;
	unsigned char* address_term;
	unsigned char* chained;  /* 1: in AX (and BX for a second word), 2: in BX, from definition to use */
	unsigned char* low_only; /* every use truncates it to a word or less */
	unsigned char* kill;     /* per position: the registers its instruction destroys */
	unsigned char* kill_use; /* the part of that its operands may not be in */
	int* kill_prefix;        /* per register and position + 1: kills up to that position */

	int* slot_offset;
	int* param_offset;
	int* param_size;
	int frame_size;
	int saves_si;
	int saves_di;
	int needs_frame;
	int scratch_offset;
	int needs_scratch;
	int epilogue;
	int epilogue_bytes;
} Gen;

/* ------------------------------------------------------------------ values */

static int value_size(Gen* gen, int value)
{
	int size = ir_type_size((IrType)gen->func->insts[value].type);
	return size > 0 ? size : 2;
}

/* The words a value fills; no type is wider than PARTS. */
static int value_parts(Gen* gen, int value)
{
	int parts = value_size(gen, value) / 2;
	if (parts < 1) return 1;
	return parts > PARTS ? PARTS : parts;
}

static int is_comparison(IrOp op)
{
	return op == IR_EQ || op == IR_NE || op == IR_SLT || op == IR_SLE || op == IR_ULT || op == IR_ULE;
}

static void internal_error(Gen* gen, int id, const char* what)
{
	if (gen->failed) return;
	gen->failed = 1;
	diag_error(gen->diagnostics, "ddc.internal.cannot-emit", id >= 0 ? gen->func->insts[id].source_offset : -1,
	           "internal: cannot emit %s for the DOS target", what);
}

static int live_value(Gen* gen, int value)
{
	return value != IR_NONE && gen->kind[value] == VALUE_LIVE && gen->needed[value];
}

/* ------------------------------------------------------- IR conditioning */

/* Splits each critical edge, and each edge from a conditional branch into a
   block with phis, so phi copies always have a block of their own to go in. */
static void split_edges(IrFunc* function)
{
	int block;
	int limit = function->block_count;
	for (block = 0; block < limit; block += 1)
	{
		IrBlock* info = &function->blocks[block];
		int terminator;
		int edge;
		if (info->instructions.count == 0) continue;
		terminator = info->instructions.data[info->instructions.count - 1];
		if (function->insts[terminator].op != IR_BRANCH) continue;
		if (function->insts[terminator].target0 == function->insts[terminator].target1)
		{
			/* Both ways lead to one block, so the branch decides nothing. */
			function->insts[terminator].op = IR_JUMP;
			function->insts[terminator].arg0 = IR_NONE;
			function->insts[terminator].target1 = IR_NONE;
			continue;
		}
		for (edge = 0; edge < 2; edge += 1)
		{
			int successor = edge == 0 ? function->insts[terminator].target0 : function->insts[terminator].target1;
			int fresh;
			int cursor;
			int has_phi;
			if (successor == IR_NONE) continue;
			has_phi = function->blocks[successor].instructions.count > 0 &&
			          function->insts[function->blocks[successor].instructions.data[0]].op == IR_PHI;
			if (function->blocks[successor].preds.count <= 1 && !has_phi) continue;
			fresh = ir_block_new(function, "edge");
			ir_emit_jump(function, fresh, successor);
			if (edge == 0) function->insts[terminator].target0 = fresh;
			else function->insts[terminator].target1 = fresh;
			for (cursor = 0; cursor < function->blocks[successor].instructions.count; cursor += 1)
			{
				int id = function->blocks[successor].instructions.data[cursor];
				int input;
				if (function->insts[id].op != IR_PHI) break;
				for (input = 0; input < ir_arg_count(function, id); input += 1)
				{
					if (ir_phi_pred(function, id, input) == block) ir_phi_set_pred(function, id, input, fresh);
				}
			}
		}
	}
	ir_analyze(function);
}

/* Blocks in the layout order of ir_layout: a loop's body or an if's then-arm
   comes straight after its branch. */
static void build_layout(Gen* gen)
{
	IrFunc* function = gen->func;
	int index;
	int blocks = function->block_count > 0 ? function->block_count : 1;
	intvec_init(&gen->order);
	intvec_init(&gen->layout);
	gen->block_start = (int*)xcalloc((size_t)blocks, sizeof(int));
	gen->block_end = (int*)xcalloc((size_t)blocks, sizeof(int));
	gen->block_label = (int*)xcalloc((size_t)blocks, sizeof(int));
	ir_layout(function, &gen->layout);
	for (index = 0; index < gen->layout.count; index += 1)
	{
		int block = gen->layout.data[index];
		int cursor;
		gen->block_start[block] = gen->order.count;
		for (cursor = 0; cursor < function->blocks[block].instructions.count; cursor += 1)
		{
			intvec_push(&gen->order, function->blocks[block].instructions.data[cursor]);
		}
		gen->block_end[block] = gen->order.count - 1;
		if (gen->block_end[block] < gen->block_start[block]) gen->block_end[block] = gen->block_start[block];
	}
}

/* ----------------------------------------------------------- addressing */

/* Folds an address into what an 8086 memory operand can hold: BP or a symbol,
   a displacement, and the values of at most two terms. Only pointer-width
   arithmetic is absorbed, since that is what wraps as an address does. */
static int match_address(Gen* gen, int value, Address* address, int depth)
{
	IrInst* inst = &gen->func->insts[value];
	Address saved = *address;
	if (depth > 0 && inst->type == ir_pointer_type())
	{
		switch (inst->op)
		{
		case IR_CONST: address->displacement += inst->imm; return 1;
		case IR_GLOBAL_ADDR:
			if (address->symbol != NULL || address->frame != 0) break;
			address->symbol = inst->symbol;
			address->displacement += inst->imm;
			return 1;
		case IR_FRAME_ADDR:
		case IR_ARGS_ADDR:
			if (address->symbol != NULL || address->frame != 0 || address->term_count > 1) break;
			address->frame = inst->op == IR_FRAME_ADDR ? 1 : 2;
			address->frame_index = (int)inst->imm;
			return 1;
		case IR_ADD:
			if (match_address(gen, inst->arg0, address, depth - 1) &&
			    match_address(gen, inst->arg1, address, depth - 1))
				return 1;
			*address = saved;
			break;
		case IR_SUB:
			if (gen->func->insts[inst->arg1].op == IR_CONST && match_address(gen, inst->arg0, address, depth - 1))
			{
				address->displacement -= gen->func->insts[inst->arg1].imm;
				return 1;
			}
			*address = saved;
			break;
		default: break;
		}
	}
	if (address->term_count >= 2 || (address->frame != 0 && address->term_count >= 1)) return 0;
	address->terms[address->term_count] = value;
	address->term_count += 1;
	return 1;
}

static void select_address(Gen* gen, int id)
{
	IrInst* inst = &gen->func->insts[id];
	Address* address = &gen->address[id];
	memset(address, 0, sizeof(*address));
	address->displacement = inst->imm;
	if (!match_address(gen, inst->arg0, address, 6))
	{
		memset(address, 0, sizeof(*address));
		address->displacement = inst->imm;
		address->terms[0] = inst->arg0;
		address->term_count = 1;
	}
}

/* The values an instruction's code reads, which for a memory access are the
   terms of its address and for a fused branch the comparison's operands. */
static void collect_uses(Gen* gen, int id, IntVec* out)
{
	IrFunc* function = gen->func;
	IrInst* inst = &function->insts[id];
	int count;
	int index;
	intvec_clear(out);
	if (inst->op == IR_PHI) return;
	if (inst->op == IR_LOAD || inst->op == IR_STORE)
	{
		Address* address = &gen->address[id];
		for (index = 0; index < address->term_count; index += 1) intvec_push(out, address->terms[index]);
		if (inst->op == IR_STORE) intvec_push(out, inst->arg1);
		return;
	}
	if (inst->op == IR_BRANCH && gen->kind[inst->arg0] == VALUE_FUSED)
	{
		intvec_push(out, function->insts[inst->arg0].arg0);
		intvec_push(out, function->insts[inst->arg0].arg1);
		return;
	}
	count = ir_arg_count(function, id);
	for (index = 0; index < count; index += 1)
	{
		int value = ir_arg(function, id, index);
		if (value != IR_NONE) intvec_push(out, value);
	}
}

static void classify_values(Gen* gen)
{
	IrFunc* function = gen->func;
	IntVec work;
	IntVec uses;
	int position;
	intvec_init(&work);
	intvec_init(&uses);

	for (position = 0; position < gen->order.count; position += 1)
	{
		int id = gen->order.data[position];
		IrInst* inst = &function->insts[id];
		int count = ir_arg_count(function, id);
		int index;
		if (inst->type == IRT_VOID) gen->kind[id] = VALUE_NONE;
		else if (inst->op == IR_CONST) gen->kind[id] = VALUE_CONST;
		else if (inst->op == IR_GLOBAL_ADDR) gen->kind[id] = VALUE_GLOBAL;
		else if (inst->op == IR_FRAME_ADDR || inst->op == IR_ARGS_ADDR) gen->kind[id] = VALUE_FRAME;
		else gen->kind[id] = VALUE_LIVE;
		for (index = 0; index < count; index += 1)
		{
			int value = ir_arg(function, id, index);
			if (value != IR_NONE) gen->use_count[value] += 1;
		}
	}

	/* A comparison that only decides the branch after it is emitted there. */
	for (position = 0; position < gen->order.count; position += 1)
	{
		int id = gen->order.data[position];
		IrInst* inst = &function->insts[id];
		int condition;
		if (inst->op != IR_BRANCH) continue;
		condition = inst->arg0;
		if (gen->kind[condition] != VALUE_LIVE || !is_comparison((IrOp)function->insts[condition].op)) continue;
		if (gen->use_count[condition] != 1 || function->insts[condition].block != inst->block) continue;
		gen->kind[condition] = VALUE_FUSED;
	}

	for (position = 0; position < gen->order.count; position += 1)
	{
		int id = gen->order.data[position];
		IrOp op = (IrOp)function->insts[id].op;
		if (op == IR_LOAD || op == IR_STORE) select_address(gen, id);
	}

	/* What an effect reads is kept; a pure value nothing kept reads, such as
	   an address folded into a memory operand, is not computed at all. */
	for (position = 0; position < gen->order.count; position += 1)
	{
		int id = gen->order.data[position];
		IrOp op = (IrOp)function->insts[id].op;
		if (ir_inst_is_pure(function, id) && op != IR_PHI) continue;
		gen->needed[id] = 1;
		intvec_push(&work, id);
	}
	while (work.count > 0)
	{
		int id = work.data[work.count - 1];
		int index;
		work.count -= 1;
		if (function->insts[id].op == IR_PHI)
		{
			for (index = 0; index < ir_arg_count(function, id); index += 1)
			{
				int value = ir_arg(function, id, index);
				if (value == IR_NONE || gen->needed[value]) continue;
				gen->needed[value] = 1;
				intvec_push(&work, value);
			}
			continue;
		}
		collect_uses(gen, id, &uses);
		for (index = 0; index < uses.count; index += 1)
		{
			int value = uses.data[index];
			if (gen->needed[value]) continue;
			gen->needed[value] = 1;
			intvec_push(&work, value);
		}
	}

	for (position = 0; position < gen->order.count; position += 1)
	{
		int id = gen->order.data[position];
		IrOp op = (IrOp)function->insts[id].op;
		int index;
		if (op != IR_LOAD && op != IR_STORE) continue;
		for (index = 0; index < gen->address[id].term_count; index += 1)
		{
			gen->address_term[gen->address[id].terms[index]] = 1;
		}
	}
	intvec_free(&work);
	intvec_free(&uses);
}

/* -------------------------------------------------------------- shifts */

static int constant_of(Gen* gen, int value, long long* out)
{
	if (value == IR_NONE || gen->func->insts[value].op != IR_CONST) return 0;
	*out = gen->func->insts[value].imm;
	return 1;
}

/* Whether an 8086 shifts a word by this count without CL: one bit at a time up
   to four, a byte move for eight and up to four more, or no shift at all. */
static int word_shift_without_cl(Gen* gen, int count)
{
	if (gen->cpu >= I86_CPU_386) return 1;
	return count <= 4 || (count >= 8 && count <= 12) || count >= 16;
}

/* What a shift destroys: CL holds a variable count, or a constant one the
   8086 cannot do without it; a 64-bit shift is a call. */
static int shift_kills(Gen* gen, int id)
{
	IrInst* inst = &gen->func->insts[id];
	int size = value_size(gen, id);
	long long count;
	if (size == 8) return BIT(I86_CX) | BIT(I86_DX);
	if (!constant_of(gen, inst->arg1, &count)) return BIT(I86_CX);
	count &= 31;
	if (size == 4)
	{
		if (gen->cpu >= I86_CPU_386 || count == 0) return 0;
		if (count >= 16) return word_shift_without_cl(gen, (int)count - 16) ? 0 : BIT(I86_CX);
		return count <= 4 || (count >= 8 && count <= 11) ? 0 : BIT(I86_CX);
	}
	return word_shift_without_cl(gen, (int)count) ? 0 : BIT(I86_CX);
}

/* What an instruction destroys, and which of that its own operands may not be
   in: most read their operands before anything is destroyed. */
static int kills_of(Gen* gen, int id, int* operands)
{
	IrInst* inst = &gen->func->insts[id];
	int size = inst->type != IRT_VOID ? value_size(gen, id) : 0;
	*operands = 0;
	switch (inst->op)
	{
	case IR_MUL:
		if (size == 8) return BIT(I86_CX) | BIT(I86_DX);
		if (size == 4)
		{
			*operands = BIT(I86_DX); /* DX carries the cross products */
			return BIT(I86_DX);
		}
		return gen->cpu >= I86_CPU_386 ? 0 : BIT(I86_DX);
	case IR_SDIV:
	case IR_UDIV:
	case IR_SREM:
	case IR_UREM:
		if (size >= 4) return BIT(I86_CX) | BIT(I86_DX);
		*operands = BIT(I86_DX); /* the dividend is widened into DX before the divisor is read */
		return BIT(I86_DX);
	case IR_SHL:
	case IR_SHR:
	case IR_SAR: return shift_kills(gen, id);
	case IR_CALL: return BIT(I86_CX) | BIT(I86_DX);
	case IR_MEMCPY: return BIT(I86_CX) | BIT(I86_SI) | BIT(I86_DI);
	case IR_MEMSET: return BIT(I86_CX) | BIT(I86_DI);
	default: return 0;
	}
}

/* ------------------------------------------------------------- liveness */

typedef struct
{
	unsigned int* live_in;
	unsigned int* live_out;
	int words;
} Liveness;

static int bit_test(const unsigned int* set, int index)
{
	return (set[index >> 5] >> (index & 31)) & 1u;
}

static void bit_set(unsigned int* set, int index)
{
	set[index >> 5] |= 1u << (index & 31);
}

static void bit_clear(unsigned int* set, int index)
{
	set[index >> 5] &= ~(1u << (index & 31));
}

static void compute_liveness(Gen* gen, Liveness* liveness)
{
	IrFunc* function = gen->func;
	int words = (function->inst_count + 31) / 32;
	int changed = 1;
	IntVec uses;
	unsigned int* scratch;
	if (words == 0) words = 1;
	intvec_init(&uses);
	liveness->words = words;
	liveness->live_in = (unsigned int*)xcalloc((size_t)function->block_count * (size_t)words, sizeof(unsigned int));
	liveness->live_out = (unsigned int*)xcalloc((size_t)function->block_count * (size_t)words, sizeof(unsigned int));
	scratch = (unsigned int*)xcalloc((size_t)words, sizeof(unsigned int));

	while (changed)
	{
		int order;
		changed = 0;
		for (order = function->rpo.count - 1; order >= 0; order -= 1)
		{
			int block = function->rpo.data[order];
			IrBlock* info = &function->blocks[block];
			unsigned int* out = liveness->live_out + (size_t)block * (size_t)words;
			unsigned int* in = liveness->live_in + (size_t)block * (size_t)words;
			int edge;
			int cursor;
			int word;
			memset(scratch, 0, (size_t)words * sizeof(unsigned int));
			for (edge = 0; edge < info->succs.count; edge += 1)
			{
				int successor = info->succs.data[edge];
				unsigned int* successor_in = liveness->live_in + (size_t)successor * (size_t)words;
				for (word = 0; word < words; word += 1) scratch[word] |= successor_in[word];
				for (cursor = 0; cursor < function->blocks[successor].instructions.count; cursor += 1)
				{
					int id = function->blocks[successor].instructions.data[cursor];
					int input;
					if (function->insts[id].op != IR_PHI) break;
					bit_clear(scratch, id);
					for (input = 0; input < ir_arg_count(function, id); input += 1)
					{
						int value = ir_arg(function, id, input);
						if (ir_phi_pred(function, id, input) != block || !live_value(gen, value)) continue;
						bit_set(scratch, value);
					}
				}
			}
			for (word = 0; word < words; word += 1)
			{
				if (scratch[word] != out[word])
				{
					out[word] = scratch[word];
					changed = 1;
				}
			}
			for (cursor = info->instructions.count - 1; cursor >= 0; cursor -= 1)
			{
				int id = info->instructions.data[cursor];
				int index;
				bit_clear(scratch, id);
				if (function->insts[id].op == IR_PHI) continue;
				if (!gen->needed[id] && gen->kind[id] != VALUE_FUSED) continue;
				collect_uses(gen, id, &uses);
				for (index = 0; index < uses.count; index += 1)
				{
					if (live_value(gen, uses.data[index])) bit_set(scratch, uses.data[index]);
				}
			}
			for (word = 0; word < words; word += 1)
			{
				if (scratch[word] != in[word])
				{
					in[word] = scratch[word];
					changed = 1;
				}
			}
		}
	}
	xfree(scratch);
	intvec_free(&uses);
}

static void touch(Gen* gen, int value, int position)
{
	if (gen->start[value] < 0 || gen->start[value] > position) gen->start[value] = position;
	if (gen->end[value] < position) gen->end[value] = position;
}

static int loop_weight(Gen* gen, int block)
{
	int depth = gen->func->blocks[block].loop_depth;
	int weight = 1;
	while (depth > 0 && weight < 4096)
	{
		weight *= 8;
		depth -= 1;
	}
	return weight;
}

static void build_intervals(Gen* gen)
{
	IrFunc* function = gen->func;
	Liveness liveness;
	IntVec uses;
	int position;
	int block;

	compute_liveness(gen, &liveness);
	intvec_init(&uses);
	for (position = 0; position < gen->order.count; position += 1)
	{
		int id = gen->order.data[position];
		IrInst* inst = &function->insts[id];
		int weight = loop_weight(gen, inst->block);
		int index;
		if (live_value(gen, id))
		{
			touch(gen, id, position);
			gen->weight[id] += weight;
		}
		if (inst->op == IR_PHI)
		{
			for (index = 0; index < ir_arg_count(function, id); index += 1)
			{
				int value = ir_arg(function, id, index);
				int pred = ir_phi_pred(function, id, index);
				if (!live_value(gen, value) || pred < 0 || pred >= function->block_count) continue;
				if (function->blocks[pred].rpo_index < 0) continue;
				touch(gen, value, gen->block_end[pred]);
				gen->weight[value] += loop_weight(gen, pred);
				if (gen->phi_hint[value] < 0) gen->phi_hint[value] = id;
				if (gen->phi_hint[id] < 0) gen->phi_hint[id] = value;
			}
			continue;
		}
		if (!gen->needed[id] && gen->kind[id] != VALUE_FUSED) continue;
		collect_uses(gen, id, &uses);
		for (index = 0; index < uses.count; index += 1)
		{
			if (!live_value(gen, uses.data[index])) continue;
			touch(gen, uses.data[index], position);
			gen->weight[uses.data[index]] += weight;
		}
	}
	for (block = 0; block < function->block_count; block += 1)
	{
		unsigned int* in = liveness.live_in + (size_t)block * (size_t)liveness.words;
		unsigned int* out = liveness.live_out + (size_t)block * (size_t)liveness.words;
		int value;
		if (function->blocks[block].rpo_index < 0) continue;
		for (value = 0; value < function->inst_count; value += 1)
		{
			if (!live_value(gen, value)) continue;
			if (bit_test(in, value)) touch(gen, value, gen->block_start[block]);
			if (bit_test(out, value)) touch(gen, value, gen->block_end[block]);
		}
	}
	xfree(liveness.live_in);
	xfree(liveness.live_out);
	intvec_free(&uses);
}

/* ----------------------------------------------------------- chaining */

/* Whether an instruction's code is emitted where it stands: constants,
   addresses, fused comparisons and phis cost nothing there. */
static int emits_code(Gen* gen, int id)
{
	IrOp op = (IrOp)gen->func->insts[id].op;
	if (!gen->needed[id] || op == IR_PHI || op == IR_NOP || op == IR_UNREACHABLE) return 0;
	switch (gen->kind[id])
	{
	case VALUE_CONST:
	case VALUE_GLOBAL:
	case VALUE_FRAME:
	case VALUE_FUSED: return 0;
	default: return 1;
	}
}

/* The scratch register `user` can take `value` in, when the instruction just
   before it computes the value: BX for the one register term of an address,
   AX for an operand its code reads before using AX for anything else, or -1.
   A pair, AX and BX, goes only to a truncation, which reads AX alone. */
static int chain_operand(Gen* gen, int user, int value)
{
	IrFunc* function = gen->func;
	IrInst* inst = &function->insts[user];
	int size = inst->type != IRT_VOID ? value_size(gen, user) : 0;
	if (value_parts(gen, value) == 2)
	{
		/* A pair passes in AX and BX to code that reads its words in order
		   and touches neither before it has: a truncation, which reads AX
		   alone, and the word-at-a-time logic and arithmetic. */
		switch (inst->op)
		{
		case IR_TRUNC: return size <= 2 ? I86_AX : -1;
		case IR_ADD:
		case IR_AND:
		case IR_OR:
		case IR_XOR: return size == 4 ? I86_AX : -1;
		case IR_SUB: return size == 4 && inst->arg0 == value ? I86_AX : -1;
		default: return -1;
		}
	}
	switch (inst->op)
	{
	case IR_LOAD:
	case IR_STORE:
	{
		const Address* address = &gen->address[user];
		int term;
		for (term = 0; term < address->term_count; term += 1)
		{
			if (address->terms[term] == value) return I86_BX;
		}
		return inst->op == IR_STORE && inst->arg1 == value ? I86_AX : -1;
	}
	case IR_BRANCH:
	case IR_ADD:
	case IR_AND:
	case IR_OR:
	case IR_XOR:
	case IR_NEG:
	case IR_NOT:
	case IR_SEXT:
	case IR_ZEXT:
	case IR_TRUNC:
	case IR_BITCAST:
	case IR_EQ:
	case IR_NE:
	case IR_SLT:
	case IR_SLE:
	case IR_ULT:
	case IR_ULE:
	case IR_RETURN: return I86_AX;
	case IR_MUL: return size <= 2 ? I86_AX : -1;
	case IR_SUB:
	case IR_SELECT:
	case IR_MEMCPY:
	case IR_MEMSET: return inst->arg0 == value ? I86_AX : -1;
	case IR_SHL:
	case IR_SHR:
	case IR_SAR: return size <= 2 && inst->arg0 == value ? I86_AX : -1;
	case IR_SDIV:
	case IR_UDIV:
	case IR_SREM:
	case IR_UREM: return size == 2 && inst->arg0 == value ? I86_AX : -1;
	case IR_CALL:
		/* Only the argument pushed first: pushing another may need AX. */
		return inst->extra_count > 0 && function->extra.data[inst->extra_start + inst->extra_count - 1] == value
		           ? I86_AX
		           : -1;
	default: return -1;
	}
}

/* Whether an instruction's code can leave its result in `reg` and touch that
   register no more. */
static int chain_result(Gen* gen, int id, int reg)
{
	IrInst* inst = &gen->func->insts[id];
	if (value_parts(gen, id) == 2)
	{
		if (reg != I86_AX) return 0;
		switch (inst->op)
		{
		case IR_LOAD:
		case IR_CALL:
		case IR_SHL:
		case IR_SHR:
		case IR_SAR:
		case IR_ADD:
		case IR_SUB:
		case IR_AND:
		case IR_OR:
		case IR_XOR:
		case IR_NEG:
		case IR_NOT:
		case IR_MUL:
		case IR_SDIV:
		case IR_UDIV:
		case IR_SREM:
		case IR_UREM: return 1;
		default: return 0;
		}
	}
	switch (inst->op)
	{
	case IR_LOAD:
	case IR_ADD:
	case IR_SUB:
	case IR_AND:
	case IR_OR:
	case IR_XOR:
	case IR_NEG:
	case IR_NOT:
	case IR_MUL:
	case IR_SDIV:
	case IR_UDIV:
	case IR_SREM:
	case IR_UREM:
	case IR_SHL:
	case IR_SHR:
	case IR_SAR:
	case IR_SEXT:
	case IR_ZEXT:
	case IR_TRUNC:
	case IR_BITCAST:
	case IR_CALL:
	case IR_SELECT: return 1;
	case IR_EQ:
	case IR_NE:
	case IR_SLT:
	case IR_SLE:
	case IR_ULT:
	case IR_ULE:
		/* The 8086's comparison writes its result before it compares. */
		return gen->cpu >= I86_CPU_386 && value_parts(gen, inst->arg0) == 1;
	default: return 0;
	}
}

/* A value used once, by the instruction emitted next after the one that
   computes it, can pass between them in AX or BX, which hold nothing from
   one instruction to the next. That keeps the four registers for values that
   live longer, and an expression such as a[b[i]] out of the frame. */
static void find_chains(Gen* gen)
{
	IrFunc* function = gen->func;
	int count = function->inst_count > 0 ? function->inst_count : 1;
	int* uses = (int*)xcalloc((size_t)count, sizeof(int));
	int* user = (int*)xcalloc((size_t)count, sizeof(int));
	unsigned char* truncated = (unsigned char*)xmalloc((size_t)count);
	IntVec operands;
	int position;
	memset(truncated, 1, (size_t)count);
	intvec_init(&operands);
	for (position = 0; position < gen->order.count; position += 1)
	{
		int id = gen->order.data[position];
		int index;
		if (function->insts[id].op == IR_PHI)
		{
			for (index = 0; index < ir_arg_count(function, id); index += 1)
			{
				int value = ir_arg(function, id, index);
				if (value != IR_NONE)
				{
					uses[value] += 2;
					truncated[value] = 0;
				}
			}
			continue;
		}
		if (!gen->needed[id]) continue;
		collect_uses(gen, id, &operands);
		for (index = 0; index < operands.count; index += 1)
		{
			int value = operands.data[index];
			uses[value] += 1;
			user[value] = position;
			if (function->insts[id].op != IR_TRUNC || value_size(gen, id) > 2) truncated[value] = 0;
		}
	}
	for (position = 0; position < gen->order.count; position += 1)
	{
		int value = gen->order.data[position];
		IrOp op = (IrOp)function->insts[value].op;
		int next = user[value];
		int between;
		int reg;
		gen->low_only[value] = (unsigned char)(truncated[value] && uses[value] > 0);
		if (!live_value(gen, value) || uses[value] != 1 || op == IR_PHI || op == IR_ARG) continue;
		if (value_parts(gen, value) > 2 || next <= position) continue;
		if (function->insts[gen->order.data[next]].block != function->insts[value].block) continue;
		for (between = position + 1; between < next; between += 1)
		{
			if (emits_code(gen, gen->order.data[between])) break;
		}
		if (between < next) continue;
		reg = chain_operand(gen, gen->order.data[next], value);
		if (reg < 0 || !chain_result(gen, value, reg)) continue;
		gen->chained[value] = (unsigned char)(reg == I86_AX ? 1 : 2);
	}
	intvec_free(&operands);
	xfree(uses);
	xfree(user);
	xfree(truncated);
}

/* ----------------------------------------------------------- allocation */

static void collect_kills(Gen* gen)
{
	int positions = gen->order.count;
	int position;
	int reg;
	gen->kill = (unsigned char*)xcalloc((size_t)(positions > 0 ? positions : 1), 1);
	gen->kill_use = (unsigned char*)xcalloc((size_t)(positions > 0 ? positions : 1), 1);
	gen->kill_prefix = (int*)xcalloc((size_t)8 * (size_t)(positions + 1), sizeof(int));
	for (position = 0; position < positions; position += 1)
	{
		int id = gen->order.data[position];
		int operands = 0;
		if (gen->needed[id]) gen->kill[position] = (unsigned char)kills_of(gen, id, &operands);
		gen->kill_use[position] = (unsigned char)operands;
		if (gen->func->insts[id].op == IR_MEMCPY) gen->saves_si = gen->saves_di = 1;
		if (gen->func->insts[id].op == IR_MEMSET) gen->saves_di = 1;
	}
	for (reg = 0; reg < 8; reg += 1)
	{
		int* prefix = gen->kill_prefix + (size_t)reg * (size_t)(positions + 1);
		for (position = 0; position < positions; position += 1)
		{
			prefix[position + 1] = prefix[position] + ((gen->kill[position] >> reg) & 1);
		}
	}
}

/* A register is unavailable to a value live across a point that destroys it,
   and to an operand of an instruction that destroys it before reading it. The
   value's own definition may land in it, since results are written last. */
static int blocked(Gen* gen, int reg, int start, int end)
{
	int* prefix = gen->kill_prefix + (size_t)reg * (size_t)(gen->order.count + 1);
	if (end > start + 1 && prefix[end] - prefix[start + 1] > 0) return 1;
	return end > start && ((gen->kill_use[end] >> reg) & 1) != 0;
}

/* The operand whose registers the result of an instruction may reuse in
   place: what x86's two-address forms want. */
static int coalescing_partner(Gen* gen, int id, int which)
{
	IrInst* inst = &gen->func->insts[id];
	switch (inst->op)
	{
	case IR_ADD:
	case IR_AND:
	case IR_OR:
	case IR_XOR: return which == 0 ? inst->arg0 : inst->arg1;
	case IR_SUB:
	case IR_NEG:
	case IR_NOT:
	case IR_TRUNC:
	case IR_ZEXT:
	case IR_SEXT:
	case IR_BITCAST: return which == 0 ? inst->arg0 : IR_NONE;
	case IR_MUL: return which == 0 && gen->cpu >= I86_CPU_386 && value_size(gen, id) <= 2 ? inst->arg0 : IR_NONE;
	case IR_SHL:
	case IR_SHR:
	case IR_SAR: return which == 0 && value_size(gen, id) <= 2 ? inst->arg0 : IR_NONE;
	default: return IR_NONE;
	}
}

typedef struct
{
	int* owner; /* register -> the value holding it, or -1 */
	IntVec active;
} Allocator;

static void release(Gen* gen, Allocator* allocator, int value)
{
	int part;
	int index;
	for (part = 0; part < PARTS; part += 1)
	{
		int reg = gen->regs[value * PARTS + part];
		if (reg >= 0 && allocator->owner[reg] == value) allocator->owner[reg] = -1;
	}
	for (index = 0; index < allocator->active.count; index += 1)
	{
		if (allocator->active.data[index] == value)
		{
			intvec_remove_at(&allocator->active, index);
			break;
		}
	}
}

static int reg_taken(Gen* gen, int value, int count, int reg)
{
	int part;
	for (part = 0; part < count; part += 1)
	{
		if (gen->regs[value * PARTS + part] == reg) return 1;
	}
	return 0;
}

/* Gives a value a register for each part, in preference order, or returns 0
   and leaves it with none. */
static int try_assign(Gen* gen, Allocator* allocator, int value)
{
	int parts = value_parts(gen, value);
	int start = gen->start[value];
	int end = gen->end[value];
	int part;
	int partners[2];
	int which;
	int released = IR_NONE;
	int released_owned[PARTS];
	partners[0] = coalescing_partner(gen, value, 0);
	partners[1] = coalescing_partner(gen, value, 1);

	for (part = 0; part < PARTS; part += 1) gen->regs[value * PARTS + part] = -1;

	/* Reuse an operand's registers in place when this is its last use. */
	for (which = 0; which < 2; which += 1)
	{
		int partner = partners[which];
		int shared = 0;
		if (!live_value(gen, partner) || gen->end[partner] != start || gen->start[partner] >= start) continue;
		if (partner == partners[1 - which] && which == 1) continue;
		for (part = 0; part < parts && part < value_parts(gen, partner); part += 1)
		{
			int reg = gen->regs[partner * PARTS + part];
			if (reg < 0 || allocator->owner[reg] != partner || blocked(gen, reg, start, end)) continue;
			gen->regs[value * PARTS + part] = reg;
			shared += 1;
		}
		if (shared > 0)
		{
			for (part = 0; part < PARTS; part += 1)
			{
				int reg = gen->regs[partner * PARTS + part];
				released_owned[part] = reg >= 0 && allocator->owner[reg] == partner;
			}
			released = partner;
			release(gen, allocator, partner);
			break;
		}
	}

	for (part = 0; part < parts; part += 1)
	{
		int choice = -1;
		int index;
		int hint = gen->phi_hint[value];
		if (gen->regs[value * PARTS + part] >= 0) continue;
		if (hint >= 0 && hint != value)
		{
			int reg = gen->regs[hint * PARTS + part];
			if (reg >= 0 && allocator->owner[reg] < 0 && !blocked(gen, reg, start, end) &&
			    !reg_taken(gen, value, parts, reg))
				choice = reg;
		}
		for (index = 0; choice < 0 && index < ALLOCATABLE; index += 1)
		{
			/* Address registers first for a pointer that addresses memory,
			   byte registers first for a byte, and otherwise the registers a
			   function need not save. */
			int order = gen->address_term[value] ? (index + 2) % ALLOCATABLE : index;
			int reg = allocatable[order];
			if (allocator->owner[reg] >= 0 || blocked(gen, reg, start, end) || reg_taken(gen, value, parts, reg))
				continue;
			choice = reg;
		}
		if (choice < 0)
		{
			for (part = 0; part < PARTS; part += 1) gen->regs[value * PARTS + part] = -1;
			/* The operand is still live up to this instruction, which reads
			   it, so it takes back what it gave up: otherwise the caller
			   could evict nothing and hand its registers to another value. */
			if (released != IR_NONE)
			{
				for (part = 0; part < PARTS; part += 1)
				{
					if (released_owned[part]) allocator->owner[gen->regs[released * PARTS + part]] = released;
				}
				intvec_push(&allocator->active, released);
			}
			return 0;
		}
		gen->regs[value * PARTS + part] = choice;
	}
	for (part = 0; part < parts; part += 1) allocator->owner[gen->regs[value * PARTS + part]] = value;
	intvec_push(&allocator->active, value);
	return 1;
}

static void spill(Gen* gen, int value)
{
	int part;
	for (part = 0; part < PARTS; part += 1) gen->regs[value * PARTS + part] = -1;
}

static int compare_starts(const void* left, const void* right, Gen* gen)
{
	int a = *(const int*)left;
	int b = *(const int*)right;
	if (gen->start[a] != gen->start[b]) return gen->start[a] < gen->start[b] ? -1 : 1;
	return a < b ? -1 : a > b ? 1 : 0;
}

static void sort_by_start(Gen* gen, int* values, int count)
{
	int index;
	/* Insertion sort keeps the order deterministic without a context pointer
	   for qsort; intervals arrive almost sorted already. */
	for (index = 1; index < count; index += 1)
	{
		int value = values[index];
		int cursor = index - 1;
		while (cursor >= 0 && compare_starts(&values[cursor], &value, gen) > 0)
		{
			values[cursor + 1] = values[cursor];
			cursor -= 1;
		}
		values[cursor + 1] = value;
	}
}

static void allocate_registers(Gen* gen)
{
	IrFunc* function = gen->func;
	Allocator allocator;
	int owner[8];
	int* values = (int*)xmalloc(sizeof(int) * (size_t)(function->inst_count > 0 ? function->inst_count : 1));
	int count = 0;
	int index;

	for (index = 0; index < 8; index += 1) owner[index] = -1;
	allocator.owner = owner;
	intvec_init(&allocator.active);

	for (index = 0; index < function->inst_count; index += 1)
	{
		int part;
		for (part = 0; part < PARTS; part += 1) gen->regs[index * PARTS + part] = -1;
		if (gen->chained[index] != 0)
		{
			gen->regs[index * PARTS] = gen->chained[index] == 1 ? I86_AX : I86_BX;
			if (gen->chained[index] == 1 && value_parts(gen, index) == 2) gen->regs[index * PARTS + 1] = I86_BX;
			continue;
		}
		if (gen->start[index] < 0 || !live_value(gen, index)) continue;
		values[count] = index;
		count += 1;
	}
	sort_by_start(gen, values, count);

	for (index = 0; index < count; index += 1)
	{
		int value = values[index];
		int cursor;
		/* Values whose last use came before this one's definition give their
		   registers back; one that ends here is left for coalescing. */
		for (cursor = allocator.active.count - 1; cursor >= 0; cursor -= 1)
		{
			int other = allocator.active.data[cursor];
			if (gen->end[other] < gen->start[value]) release(gen, &allocator, other);
		}
		if (value_size(gen, value) > 4) continue; /* 64-bit values live in the frame */
		if (try_assign(gen, &allocator, value)) continue;

		/* Out of registers: the active value used least, and ending later than
		   this one, gives its registers up if they would do. */
		{
			int victim = -1;
			for (cursor = 0; cursor < allocator.active.count; cursor += 1)
			{
				int other = allocator.active.data[cursor];
				if (gen->end[other] <= gen->end[value] || gen->weight[other] > gen->weight[value]) continue;
				if (victim < 0 || gen->weight[other] < gen->weight[victim] ||
				    (gen->weight[other] == gen->weight[victim] && gen->end[other] > gen->end[victim]))
					victim = other;
			}
			if (victim >= 0)
			{
				int saved[PARTS];
				int part;
				for (part = 0; part < PARTS; part += 1) saved[part] = gen->regs[victim * PARTS + part];
				release(gen, &allocator, victim);
				if (try_assign(gen, &allocator, value))
				{
					spill(gen, victim);
					continue;
				}
				/* It did not help: the victim keeps its registers. */
				for (part = 0; part < PARTS; part += 1)
				{
					gen->regs[victim * PARTS + part] = saved[part];
					if (saved[part] >= 0) owner[saved[part]] = victim;
				}
				intvec_push(&allocator.active, victim);
			}
		}
		spill(gen, value);
	}

	for (index = 0; index < count; index += 1)
	{
		int value = values[index];
		int part;
		for (part = 0; part < PARTS; part += 1)
		{
			int reg = gen->regs[value * PARTS + part];
			if (reg == I86_SI) gen->saves_si = 1;
			if (reg == I86_DI) gen->saves_di = 1;
		}
	}
	intvec_free(&allocator.active);
	xfree(values);
}

/* ---------------------------------------------------------------- frame */

typedef struct
{
	int offset;
	int size;
	int free_after;
} SpillSlot;

static int align_down(int offset, int align)
{
	int magnitude = -offset;
	if (align < 1) align = 1;
	magnitude = (magnitude + align - 1) / align * align;
	return -magnitude;
}

static int frame_offset(Gen* gen, int frame, int index)
{
	if (frame == 1) return gen->slot_offset[index];
	if (index < 0 || index >= gen->func->param_count) return 0;
	return gen->param_offset[index] + gen->param_size[index];
}

static int assign_frame(Gen* gen)
{
	IrFunc* function = gen->func;
	int cursor = 0;
	int index;
	int offset = 4;
	SpillSlot* slots = NULL;
	int slot_count = 0;
	int* spilled = (int*)xmalloc(sizeof(int) * (size_t)(function->inst_count > 0 ? function->inst_count : 1));
	int spilled_count = 0;

	gen->param_offset = (int*)xcalloc((size_t)(function->param_count > 0 ? function->param_count : 1), sizeof(int));
	gen->param_size = (int*)xcalloc((size_t)(function->param_count > 0 ? function->param_count : 1), sizeof(int));
	for (index = 0; index < function->param_count; index += 1)
	{
		int size = ir_type_size(function->param_types[index]);
		gen->param_offset[index] = offset;
		gen->param_size[index] = size <= 2 ? 2 : size;
		offset += gen->param_size[index];
	}

	if (gen->saves_si) cursor -= 2;
	if (gen->saves_di) cursor -= 2;
	gen->slot_offset = (int*)xcalloc((size_t)(function->slot_count > 0 ? function->slot_count : 1), sizeof(int));
	for (index = 0; index < function->slot_count; index += 1)
	{
		cursor = align_down(cursor - function->slots[index].size, function->slots[index].align > 1 ? 2 : 1);
		gen->slot_offset[index] = cursor;
	}
	cursor = align_down(cursor, 2);

	/* Every value that lives in the frame has a home there: an argument its
	   incoming slot, anything else a word-aligned slot shared with values whose
	   lives do not overlap its own. */
	for (index = 0; index < function->inst_count; index += 1)
	{
		if (!live_value(gen, index) || gen->start[index] < 0) continue;
		if (function->insts[index].op == IR_ARG)
		{
			int parameter = (int)function->insts[index].imm;
			if (parameter >= 0 && parameter < function->param_count)
			{
				gen->home[index] = gen->param_offset[parameter];
				gen->has_home[index] = 1;
				gen->needs_frame = 1;
				continue;
			}
		}
		if (gen->regs[index * PARTS] >= 0) continue;
		spilled[spilled_count] = index;
		spilled_count += 1;
	}
	sort_by_start(gen, spilled, spilled_count);
	for (index = 0; index < spilled_count; index += 1)
	{
		int value = spilled[index];
		int size = value_parts(gen, value) * 2;
		int chosen = -1;
		int slot;
		for (slot = 0; slot < slot_count; slot += 1)
		{
			if (slots[slot].size == size && slots[slot].free_after < gen->start[value])
			{
				chosen = slot;
				break;
			}
		}
		if (chosen < 0)
		{
			slots = (SpillSlot*)xrealloc(slots, sizeof(SpillSlot) * (size_t)(slot_count + 1));
			cursor -= size;
			slots[slot_count].offset = cursor;
			slots[slot_count].size = size;
			chosen = slot_count;
			slot_count += 1;
		}
		slots[chosen].free_after = gen->end[value];
		gen->home[value] = slots[chosen].offset;
		gen->has_home[value] = 1;
	}
	if (gen->needs_scratch)
	{
		cursor -= 16;
		gen->scratch_offset = cursor;
	}
	gen->frame_size = -cursor - (gen->saves_si ? 2 : 0) - (gen->saves_di ? 2 : 0);
	if (gen->frame_size > 0 || function->slot_count > 0) gen->needs_frame = 1;
	xfree(slots);
	xfree(spilled);
	if (-cursor > 32000)
	{
		diag_error(gen->diagnostics, "ddc.backend.stack-frame-too-large", function->source_offset,
		           "the stack frame of '%s' needs %d bytes, more than a 16-bit frame can address", function->name,
		           -cursor);
		return 0;
	}
	return 1;
}

/* ----------------------------------------------------------- locations */

static void set_loc(Loc* loc, int kind)
{
	memset(loc, 0, sizeof(*loc));
	loc->kind = kind;
	loc->reg = -1;
}

static void reg_loc(Loc* loc, int reg)
{
	set_loc(loc, LOC_REG);
	loc->reg = reg;
}

static void imm_loc(Loc* loc, int value)
{
	set_loc(loc, LOC_IMM);
	loc->value = value & 0xffff;
}

static void value_loc(Gen* gen, int value, int part, Loc* loc)
{
	IrInst* inst;
	set_loc(loc, LOC_NONE);
	if (value == IR_NONE)
	{
		imm_loc(loc, 0);
		return;
	}
	inst = &gen->func->insts[value];
	switch (gen->kind[value])
	{
	case VALUE_CONST:
		imm_loc(loc, part >= 4 ? 0 : (int)(((unsigned long long)inst->imm >> (16 * part)) & 0xffff));
		return;
	case VALUE_GLOBAL:
		imm_loc(loc, (int)inst->imm);
		loc->symbol = part == 0 ? inst->symbol : NULL;
		if (part != 0) loc->value = 0;
		return;
	case VALUE_FRAME:
		if (part != 0)
		{
			imm_loc(loc, 0);
			return;
		}
		set_loc(loc, LOC_FRAME);
		loc->offset = frame_offset(gen, inst->op == IR_FRAME_ADDR ? 1 : 2, (int)inst->imm);
		gen->needs_frame = 1;
		return;
	case VALUE_LIVE:
		if (part < PARTS && gen->regs[value * PARTS + part] >= 0)
		{
			reg_loc(loc, gen->regs[value * PARTS + part]);
			return;
		}
		if (gen->has_home[value])
		{
			set_loc(loc, LOC_MEM);
			loc->offset = gen->home[value] + 2 * part;
			return;
		}
		break;
	default: break;
	}
	internal_error(gen, value, "a value with no location");
	imm_loc(loc, 0);
}

static int same_loc(const Loc* left, const Loc* right)
{
	if (left->kind != right->kind) return 0;
	if (left->kind == LOC_REG) return left->reg == right->reg;
	if (left->kind == LOC_MEM) return left->offset == right->offset;
	return 0;
}

static I86Operand* loc_operand(I86Operand* operand, const Loc* loc)
{
	switch (loc->kind)
	{
	case LOC_REG: return i86_reg(operand, loc->reg);
	case LOC_MEM: return i86_mem(operand, I86_BP, I86_NOREG, loc->offset);
	case LOC_IMM:
		if (loc->symbol != NULL) return i86_imm_symbol(operand, loc->symbol, loc->value);
		return i86_imm(operand, loc->value);
	default: return i86_imm(operand, 0);
	}
}

/* ------------------------------------------------------------ emission */

static void move_to_reg(Gen* gen, int reg, const Loc* source)
{
	I86Operand destination;
	I86Operand operand;
	i86_reg(&destination, reg);
	switch (source->kind)
	{
	case LOC_REG:
		if (source->reg != reg) i86_mov(&gen->as, 2, &destination, i86_reg(&operand, source->reg));
		return;
	case LOC_FRAME: i86_lea(&gen->as, reg, i86_mem(&operand, I86_BP, I86_NOREG, source->offset)); return;
	default: i86_mov(&gen->as, 2, &destination, loc_operand(&operand, source)); return;
	}
}

/* Moves a word without touching the flags, so it may sit inside a carry
   chain; AX carries a memory-to-memory move. */
static void move_word(Gen* gen, const Loc* destination, const Loc* source)
{
	I86Operand to;
	I86Operand from;
	if (same_loc(destination, source)) return;
	if (destination->kind == LOC_REG)
	{
		move_to_reg(gen, destination->reg, source);
		return;
	}
	if (source->kind == LOC_REG || source->kind == LOC_IMM)
	{
		i86_mov(&gen->as, 2, loc_operand(&to, destination), loc_operand(&from, source));
		return;
	}
	move_to_reg(gen, I86_AX, source);
	i86_mov(&gen->as, 2, loc_operand(&to, destination), i86_reg(&from, I86_AX));
}

/* destination op= source, a word at a time. A frame address is added or
   subtracted as BP and an offset; for anything else it passes through the
   scratch register the destination is not. */
static void alu_word(Gen* gen, I86Alu operation, const Loc* destination, const Loc* source)
{
	I86Operand to;
	I86Operand from;
	loc_operand(&to, destination);
	if (source->kind == LOC_FRAME && (operation == I86_ADD || operation == I86_SUB))
	{
		i86_alu(&gen->as, operation, 2, &to, i86_reg(&from, I86_BP));
		if (source->offset != 0) i86_alu(&gen->as, operation, 2, &to, i86_imm(&from, source->offset));
		return;
	}
	if (source->kind == LOC_FRAME)
	{
		int scratch = destination->kind == LOC_REG && destination->reg == I86_BX ? I86_AX : I86_BX;
		move_to_reg(gen, scratch, source);
		i86_reg(&from, scratch);
	}
	else if (source->kind == LOC_MEM && destination->kind == LOC_MEM)
	{
		move_to_reg(gen, I86_AX, source);
		i86_reg(&from, I86_AX);
	}
	else
	{
		loc_operand(&from, source);
	}
	i86_alu(&gen->as, operation, 2, &to, &from);
}

static void place_value(Gen* gen, int value, const int* regs, int count);

/* A word that is not itself an immediate or a frame address, ready to be
   read by an instruction that takes a register or memory operand. */
static void readable(Gen* gen, Loc* loc, int scratch)
{
	if (loc->kind == LOC_REG || loc->kind == LOC_MEM) return;
	move_to_reg(gen, scratch, loc);
	reg_loc(loc, scratch);
}

/* Several word moves at once, as phi copies and results in fixed registers
   need: no destination is written while another move still reads it, and a
   cycle is broken through BX. */
static void parallel_move(Gen* gen, Move* moves, int count)
{
	int remaining = 0;
	int index;
	for (index = 0; index < count; index += 1)
	{
		moves[index].done = same_loc(&moves[index].destination, &moves[index].source);
		if (!moves[index].done) remaining += 1;
	}
	while (remaining > 0)
	{
		int progress = 0;
		for (index = 0; index < count; index += 1)
		{
			int other;
			int read = 0;
			if (moves[index].done) continue;
			for (other = 0; other < count && !read; other += 1)
			{
				if (other != index && !moves[other].done && same_loc(&moves[other].source, &moves[index].destination))
					read = 1;
			}
			if (read) continue;
			move_word(gen, &moves[index].destination, &moves[index].source);
			moves[index].done = 1;
			remaining -= 1;
			progress = 1;
		}
		if (!progress)
		{
			Loc saved;
			for (index = 0; index < count && moves[index].done; index += 1)
			{
			}
			reg_loc(&saved, I86_BX);
			move_word(gen, &saved, &moves[index].destination);
			{
				int other;
				Loc held = moves[index].destination;
				for (other = 0; other < count; other += 1)
				{
					if (!moves[other].done && same_loc(&moves[other].source, &held)) moves[other].source = saved;
				}
			}
		}
	}
}

/* Writes fixed registers, part 0 first, to a value's own locations. */
static void place_value(Gen* gen, int value, const int* regs, int count)
{
	Move moves[PARTS];
	int part;
	int parts = value_parts(gen, value);
	if (!live_value(gen, value)) return;
	if (count > parts) count = parts;
	for (part = 0; part < count; part += 1)
	{
		value_loc(gen, value, part, &moves[part].destination);
		reg_loc(&moves[part].source, regs[part]);
	}
	parallel_move(gen, moves, count);
}

static void place_word(Gen* gen, int value, int reg)
{
	int regs[1];
	regs[0] = reg;
	place_value(gen, value, regs, 1);
}

/* Prepares a memory operand for an access through an Address, using BX when
   the address needs a register the terms are not already in. */
static void prepare_address(Gen* gen, const Address* address, I86Operand* operand)
{
	int displacement = (int)address->displacement;
	int base = I86_NOREG;
	int index = I86_NOREG;
	Loc terms[2];
	int count = 0;
	int term;
	const char* symbol = address->symbol;
	int frame = address->frame != 0;

	if (frame)
	{
		displacement += frame_offset(gen, address->frame, address->frame_index);
		gen->needs_frame = 1;
	}
	for (term = 0; term < address->term_count; term += 1)
	{
		Loc loc;
		value_loc(gen, address->terms[term], 0, &loc);
		if (loc.kind == LOC_IMM && (loc.symbol == NULL || (symbol == NULL && !frame)))
		{
			displacement += loc.value;
			if (loc.symbol != NULL) symbol = loc.symbol;
			continue;
		}
		if (loc.kind == LOC_FRAME && !frame && symbol == NULL)
		{
			frame = 1;
			displacement += loc.offset;
			continue;
		}
		terms[count] = loc;
		count += 1;
	}
	if (frame) base = I86_BP;
	if (count == 1)
	{
		if (terms[0].kind == LOC_REG && (terms[0].reg == I86_SI || terms[0].reg == I86_DI))
		{
			index = terms[0].reg;
		}
		else
		{
			I86Operand bx;
			I86Operand bp;
			move_to_reg(gen, I86_BX, &terms[0]);
			if (frame) i86_alu(&gen->as, I86_ADD, 2, i86_reg(&bx, I86_BX), i86_reg(&bp, I86_BP));
			base = I86_BX;
		}
	}
	else if (count == 2)
	{
		Loc bx;
		reg_loc(&bx, I86_BX);
		if (terms[1].kind == LOC_REG && terms[1].reg == I86_BX)
		{
			/* A term passed in BX stays there as the base. */
			Loc swap = terms[0];
			terms[0] = terms[1];
			terms[1] = swap;
		}
		if (terms[1].kind == LOC_REG && (terms[1].reg == I86_SI || terms[1].reg == I86_DI))
		{
			index = terms[1].reg;
			move_to_reg(gen, I86_BX, &terms[0]);
		}
		else if (terms[0].kind == LOC_REG && (terms[0].reg == I86_SI || terms[0].reg == I86_DI))
		{
			index = terms[0].reg;
			move_to_reg(gen, I86_BX, &terms[1]);
		}
		else
		{
			move_to_reg(gen, I86_BX, &terms[0]);
			alu_word(gen, I86_ADD, &bx, &terms[1]);
		}
		if (frame)
		{
			I86Operand to;
			I86Operand bp;
			i86_alu(&gen->as, I86_ADD, 2, i86_reg(&to, I86_BX), i86_reg(&bp, I86_BP));
		}
		base = I86_BX;
	}
	if (symbol != NULL) i86_mem_symbol(operand, base, index, symbol, displacement);
	else i86_mem(operand, base, index, displacement);
}

static I86Operand* at_offset(I86Operand* operand, const I86Operand* memory, int offset)
{
	*operand = *memory;
	operand->value += offset;
	return operand;
}

/* A byte register holding the low byte of a word, moving it through `scratch`
   when the word is in SI, DI, memory or an immediate. */
static int byte_register(Gen* gen, const Loc* loc, int scratch)
{
	if (loc->kind == LOC_REG && (loc->reg == I86_CX || loc->reg == I86_DX)) return loc->reg;
	move_to_reg(gen, scratch, loc);
	return scratch;
}

static void emit_load(Gen* gen, int id)
{
	I86Operand memory;
	I86Operand part_memory;
	I86Operand reg;
	int parts = value_parts(gen, id);
	int part;
	prepare_address(gen, &gen->address[id], &memory);
	if (!live_value(gen, id))
	{
		i86_mov(&gen->as, value_size(gen, id) == 1 ? 1 : 2, i86_reg(&reg, I86_AX), &memory);
		return;
	}
	if (value_size(gen, id) == 1)
	{
		Loc result;
		value_loc(gen, id, 0, &result);
		if (result.kind == LOC_REG && (result.reg == I86_CX || result.reg == I86_DX))
		{
			i86_mov(&gen->as, 1, i86_reg(&reg, result.reg), &memory);
			return;
		}
		i86_mov(&gen->as, 1, i86_reg(&reg, I86_AL), &memory);
		place_word(gen, id, I86_AX);
		return;
	}
	for (part = 0; part < parts; part += 1)
	{
		Loc result;
		value_loc(gen, id, part, &result);
		at_offset(&part_memory, &memory, 2 * part);
		if (result.kind == LOC_REG)
		{
			i86_mov(&gen->as, 2, i86_reg(&reg, result.reg), &part_memory);
		}
		else
		{
			Loc ax;
			reg_loc(&ax, I86_AX);
			i86_mov(&gen->as, 2, i86_reg(&reg, I86_AX), &part_memory);
			move_word(gen, &result, &ax);
		}
	}
}

static void emit_store(Gen* gen, int id)
{
	IrInst* inst = &gen->func->insts[id];
	I86Operand memory;
	I86Operand part_memory;
	I86Operand source;
	int size = ir_type_size((IrType)inst->type);
	int parts = size <= 2 ? 1 : size / 2;
	int part;
	prepare_address(gen, &gen->address[id], &memory);
	if (size == 1)
	{
		Loc value;
		value_loc(gen, inst->arg1, 0, &value);
		if (value.kind == LOC_IMM && value.symbol == NULL)
		{
			i86_mov(&gen->as, 1, &memory, i86_imm(&source, value.value & 0xff));
			return;
		}
		if (value.kind == LOC_MEM)
		{
			i86_mov(&gen->as, 1, i86_reg(&source, I86_AL), loc_operand(&part_memory, &value));
			i86_mov(&gen->as, 1, &memory, i86_reg(&source, I86_AL));
			return;
		}
		i86_mov(&gen->as, 1, &memory, i86_reg(&source, byte_register(gen, &value, I86_AX)));
		return;
	}
	for (part = 0; part < parts; part += 1)
	{
		Loc value;
		value_loc(gen, inst->arg1, part, &value);
		if (value.kind == LOC_MEM || value.kind == LOC_FRAME)
		{
			move_to_reg(gen, I86_AX, &value);
			reg_loc(&value, I86_AX);
		}
		i86_mov(&gen->as, 2, at_offset(&part_memory, &memory, 2 * part), loc_operand(&source, &value));
	}
}

/* r = a op b, a word at a time, with ADC and SBB carrying between words. */
static void emit_binary(Gen* gen, int id)
{
	IrInst* inst = &gen->func->insts[id];
	int parts = value_parts(gen, id);
	int commutative = inst->op != IR_SUB;
	I86Alu low;
	I86Alu high;
	int part;
	switch (inst->op)
	{
	case IR_ADD:
		low = I86_ADD;
		high = I86_ADC;
		break;
	case IR_SUB:
		low = I86_SUB;
		high = I86_SBB;
		break;
	case IR_AND: low = high = I86_AND; break;
	case IR_OR: low = high = I86_OR; break;
	default: low = high = I86_XOR; break;
	}
	if (!live_value(gen, id)) return;
	for (part = 0; part < parts; part += 1)
	{
		Loc result;
		Loc left;
		Loc right;
		I86Alu operation = part == 0 ? low : high;
		value_loc(gen, id, part, &result);
		value_loc(gen, inst->arg0, part, &left);
		value_loc(gen, inst->arg1, part, &right);
		if (commutative && right.kind == LOC_REG && right.reg == I86_AX)
		{
			/* An operand passed in AX is read first, before AX can carry
			   anything else. */
			Loc swap = left;
			left = right;
			right = swap;
		}
		/* A lone word that changes by one or two is an INC or DEC. */
		if (parts == 1 && (inst->op == IR_ADD || inst->op == IR_SUB) && right.kind == LOC_IMM && right.symbol == NULL &&
		    result.kind == LOC_REG)
		{
			int delta = right.value >= 0x8000 ? right.value - 0x10000 : right.value;
			if (inst->op == IR_SUB) delta = -delta;
			if (delta >= -2 && delta <= 2)
			{
				I86Operand reg;
				move_word(gen, &result, &left);
				for (; delta > 0; delta -= 1) i86_incdec(&gen->as, 0, 2, i86_reg(&reg, result.reg));
				for (; delta < 0; delta += 1) i86_incdec(&gen->as, 1, 2, i86_reg(&reg, result.reg));
				return;
			}
		}
		/* Clearing a high byte is a byte move. */
		if (parts == 1 && inst->op == IR_AND && right.kind == LOC_IMM && right.symbol == NULL &&
		    right.value == 0x00ff && result.kind == LOC_REG && result.reg <= I86_BX)
		{
			I86Operand top;
			I86Operand zero;
			move_word(gen, &result, &left);
			i86_mov(&gen->as, 1, i86_reg(&top, result.reg + 4), i86_imm(&zero, 0));
			return;
		}
		if (same_loc(&result, &left))
		{
			alu_word(gen, operation, &result, &right);
		}
		else if (commutative && same_loc(&result, &right))
		{
			alu_word(gen, operation, &result, &left);
		}
		else if (result.kind == LOC_REG)
		{
			move_word(gen, &result, &left);
			alu_word(gen, operation, &result, &right);
		}
		else
		{
			Loc ax;
			reg_loc(&ax, I86_AX);
			move_word(gen, &ax, &left);
			alu_word(gen, operation, &ax, &right);
			move_word(gen, &result, &ax);
		}
	}
}

static void emit_unary(Gen* gen, int id)
{
	IrInst* inst = &gen->func->insts[id];
	int parts = value_parts(gen, id);
	int part;
	I86Operand operand;
	if (!live_value(gen, id)) return;
	for (part = 0; part < parts; part += 1)
	{
		Loc result;
		Loc source;
		value_loc(gen, id, part, &result);
		value_loc(gen, inst->arg0, part, &source);
		move_word(gen, &result, &source);
	}
	if (inst->op == IR_NOT || parts == 4)
	{
		for (part = 0; part < parts; part += 1)
		{
			Loc result;
			value_loc(gen, id, part, &result);
			i86_unary(&gen->as, I86_NOT, 2, loc_operand(&operand, &result));
		}
		if (inst->op == IR_NEG)
		{
			I86Operand one;
			for (part = 0; part < parts; part += 1)
			{
				Loc result;
				value_loc(gen, id, part, &result);
				i86_alu(&gen->as, part == 0 ? I86_ADD : I86_ADC, 2, loc_operand(&operand, &result),
				        i86_imm(&one, part == 0 ? 1 : 0));
			}
		}
		return;
	}
	if (parts == 1)
	{
		Loc result;
		value_loc(gen, id, 0, &result);
		i86_unary(&gen->as, I86_NEG, 2, loc_operand(&operand, &result));
		return;
	}
	{
		/* Negating a pair: the low word borrows from the high one. */
		Loc low;
		Loc high;
		I86Operand zero;
		value_loc(gen, id, 0, &low);
		value_loc(gen, id, 1, &high);
		i86_unary(&gen->as, I86_NEG, 2, loc_operand(&operand, &high));
		i86_unary(&gen->as, I86_NEG, 2, loc_operand(&operand, &low));
		i86_alu(&gen->as, I86_SBB, 2, loc_operand(&operand, &high), i86_imm(&zero, 0));
	}
}

/* Pushes a word, through AX where an 8086 cannot push it directly. */
static void push_word(Gen* gen, const Loc* loc)
{
	I86Operand operand;
	Loc word = *loc;
	if (word.kind == LOC_IMM && gen->cpu >= I86_CPU_386)
	{
		i86_push(&gen->as, loc_operand(&operand, &word));
		return;
	}
	if (word.kind == LOC_IMM && word.symbol == NULL && word.value == 0)
	{
		/* No flags are live between pushes, so zero is the shorter XOR. */
		I86Operand same;
		i86_alu(&gen->as, I86_XOR, 2, i86_reg(&operand, I86_AX), i86_reg(&same, I86_AX));
		i86_push(&gen->as, &operand);
		return;
	}
	readable(gen, &word, I86_AX);
	i86_push(&gen->as, loc_operand(&operand, &word));
}

static void push_value(Gen* gen, int value)
{
	int part;
	for (part = value_parts(gen, value) - 1; part >= 0; part -= 1)
	{
		Loc loc;
		value_loc(gen, value, part, &loc);
		push_word(gen, &loc);
	}
}

static void drop_arguments(Gen* gen, int bytes)
{
	I86Operand sp;
	I86Operand amount;
	if (bytes <= 0) return;
	i86_alu(&gen->as, I86_ADD, 2, i86_reg(&sp, I86_SP), i86_imm(&amount, bytes));
}

/* A 64-bit operand handed to a helper by address: its home, or for a constant
   a copy in the frame's scratch area. */
static void push_address_of(Gen* gen, int value, int scratch)
{
	I86Operand ax;
	I86Operand memory;
	Loc loc;
	int offset;
	value_loc(gen, value, 0, &loc);
	if (loc.kind == LOC_MEM)
	{
		offset = loc.offset;
	}
	else
	{
		int part;
		offset = gen->scratch_offset + 8 * scratch;
		for (part = 0; part < 4; part += 1)
		{
			Loc word;
			Loc copy;
			value_loc(gen, value, part, &word);
			set_loc(&copy, LOC_MEM);
			copy.offset = offset + 2 * part;
			move_word(gen, &copy, &word);
		}
	}
	i86_lea(&gen->as, I86_AX, i86_mem(&memory, I86_BP, I86_NOREG, offset));
	i86_push(&gen->as, i86_reg(&ax, I86_AX));
}

/* result = helper(&result, &a, b or &b): the 64-bit operations that are calls. */
static void call_helper64(Gen* gen, int id, const char* helper, int count_operand)
{
	IrInst* inst = &gen->func->insts[id];
	Loc result;
	if (count_operand)
	{
		Loc count;
		value_loc(gen, inst->arg1, 0, &count);
		push_word(gen, &count);
	}
	else
	{
		push_address_of(gen, inst->arg1, 1);
	}
	push_address_of(gen, inst->arg0, 0);
	value_loc(gen, id, 0, &result);
	if (result.kind != LOC_MEM)
	{
		internal_error(gen, id, "a 64-bit result outside the frame");
		return;
	}
	{
		I86Operand memory;
		I86Operand ax;
		i86_lea(&gen->as, I86_AX, i86_mem(&memory, I86_BP, I86_NOREG, result.offset));
		i86_push(&gen->as, i86_reg(&ax, I86_AX));
	}
	i86_call(&gen->as, helper);
	drop_arguments(gen, 6);
}

/* result = helper(a, b) for the 32-bit divisions: DX:AX back. */
static void call_helper32(Gen* gen, int id, const char* helper)
{
	IrInst* inst = &gen->func->insts[id];
	int regs[2];
	push_value(gen, inst->arg1);
	push_value(gen, inst->arg0);
	i86_call(&gen->as, helper);
	drop_arguments(gen, 8);
	regs[0] = I86_AX;
	regs[1] = I86_DX;
	place_value(gen, id, regs, 2);
}

/* MUL by a word that may be an immediate, which goes through `scratch`. */
static void multiply_by(Gen* gen, const Loc* by, int scratch)
{
	I86Operand operand;
	Loc word = *by;
	readable(gen, &word, scratch);
	i86_unary(&gen->as, I86_MUL, 2, loc_operand(&operand, &word));
}

static int is_zero(const Loc* loc)
{
	return loc->kind == LOC_IMM && loc->symbol == NULL && loc->value == 0;
}

static void emit_multiply(Gen* gen, int id)
{
	IrInst* inst = &gen->func->insts[id];
	int size = value_size(gen, id);
	Loc left;
	Loc right;
	if (size == 8)
	{
		call_helper64(gen, id, "__ddc_mul64", 0);
		return;
	}
	if (size == 4)
	{
		/* The low 32 bits of a product need three 16-bit multiplies: the
		   cross terms only contribute their low words to the high word. */
		Loc left_high;
		Loc right_high;
		I86Operand bx;
		I86Operand dx;
		I86Operand ax;
		int regs[2];
		int cross = 0;
		value_loc(gen, inst->arg0, 0, &left);
		value_loc(gen, inst->arg0, 1, &left_high);
		value_loc(gen, inst->arg1, 0, &right);
		value_loc(gen, inst->arg1, 1, &right_high);
		if (!is_zero(&left_high))
		{
			move_to_reg(gen, I86_AX, &left_high);
			multiply_by(gen, &right, I86_DX);
			i86_mov(&gen->as, 2, i86_reg(&bx, I86_BX), i86_reg(&ax, I86_AX));
			cross = 1;
		}
		if (!is_zero(&right_high))
		{
			move_to_reg(gen, I86_AX, &left);
			multiply_by(gen, &right_high, I86_DX);
			if (cross) i86_alu(&gen->as, I86_ADD, 2, i86_reg(&bx, I86_BX), i86_reg(&ax, I86_AX));
			else i86_mov(&gen->as, 2, i86_reg(&bx, I86_BX), i86_reg(&ax, I86_AX));
			cross = 1;
		}
		move_to_reg(gen, I86_AX, &left);
		multiply_by(gen, &right, I86_DX);
		if (cross) i86_alu(&gen->as, I86_ADD, 2, i86_reg(&dx, I86_DX), i86_reg(&bx, I86_BX));
		regs[0] = I86_AX;
		regs[1] = I86_DX;
		place_value(gen, id, regs, 2);
		return;
	}
	value_loc(gen, inst->arg0, 0, &left);
	value_loc(gen, inst->arg1, 0, &right);
	if ((left.kind == LOC_IMM && right.kind != LOC_IMM) || (right.kind == LOC_REG && right.reg == I86_AX))
	{
		Loc swap = left;
		left = right;
		right = swap;
	}
	if (gen->cpu >= I86_CPU_386)
	{
		Loc result;
		I86Operand from;
		int work;
		value_loc(gen, id, 0, &result);
		work = result.kind == LOC_REG ? result.reg : I86_AX;
		if (right.kind == LOC_REG && right.reg == work)
		{
			/* The result reuses an operand's register: that operand is the
			   one multiplied into. */
			Loc swap = left;
			left = right;
			right = swap;
		}
		if (right.kind == LOC_IMM && right.symbol == NULL)
		{
			Loc source = left;
			readable(gen, &source, work == I86_BX ? I86_AX : I86_BX);
			i86_imul_immediate(&gen->as, work, loc_operand(&from, &source),
			                   right.value >= 0x8000 ? right.value - 0x10000 : right.value);
		}
		else
		{
			Loc source = right;
			Loc target;
			reg_loc(&target, work);
			move_word(gen, &target, &left);
			readable(gen, &source, work == I86_BX ? I86_AX : I86_BX);
			i86_imul_register(&gen->as, work, loc_operand(&from, &source));
		}
		if (work == I86_AX) place_word(gen, id, I86_AX);
		return;
	}
	move_to_reg(gen, I86_AX, &left);
	multiply_by(gen, &right, I86_BX);
	place_word(gen, id, I86_AX);
}

static void emit_divide(Gen* gen, int id)
{
	IrInst* inst = &gen->func->insts[id];
	int size = value_size(gen, id);
	int is_signed = inst->op == IR_SDIV || inst->op == IR_SREM;
	int remainder = inst->op == IR_SREM || inst->op == IR_UREM;
	Loc left;
	Loc right;
	I86Operand operand;
	I86Operand other;
	if (size == 8)
	{
		call_helper64(gen, id,
		              is_signed ? (remainder ? "__ddc_smod64" : "__ddc_sdiv64")
		                        : (remainder ? "__ddc_umod64" : "__ddc_udiv64"),
		              0);
		return;
	}
	if (size == 4)
	{
		call_helper32(gen, id,
		              is_signed ? (remainder ? "__ddc_smod32" : "__ddc_sdiv32")
		                        : (remainder ? "__ddc_umod32" : "__ddc_udiv32"));
		return;
	}
	value_loc(gen, inst->arg0, 0, &left);
	value_loc(gen, inst->arg1, 0, &right);
	if (size == 1)
	{
		/* A byte divides as the word it widens to, which cannot overflow. */
		move_to_reg(gen, I86_AX, &right);
		if (is_signed) i86_byte(&gen->as, 0x98);
		else i86_mov(&gen->as, 1, i86_reg(&operand, I86_AH), i86_imm(&other, 0));
		i86_mov(&gen->as, 2, i86_reg(&operand, I86_BX), i86_reg(&other, I86_AX));
		move_to_reg(gen, I86_AX, &left);
		if (is_signed) i86_byte(&gen->as, 0x98);
		else i86_mov(&gen->as, 1, i86_reg(&operand, I86_AH), i86_imm(&other, 0));
		reg_loc(&right, I86_BX);
	}
	else
	{
		move_to_reg(gen, I86_AX, &left);
		readable(gen, &right, I86_BX);
	}
	if (is_signed) i86_byte(&gen->as, 0x99);
	else i86_alu(&gen->as, I86_XOR, 2, i86_reg(&operand, I86_DX), i86_reg(&other, I86_DX));
	i86_unary(&gen->as, is_signed ? I86_IDIV : I86_DIV, 2, loc_operand(&operand, &right));
	place_word(gen, id, remainder ? I86_DX : I86_AX);
}

/* Shifts the word in `reg` by a constant, without CL wherever an 8086 can. */
static void shift_word(Gen* gen, I86Shift operation, int reg, int count)
{
	I86Operand operand;
	I86Operand other;
	i86_reg(&operand, reg);
	if (count <= 0) return;
	if (count >= 16)
	{
		if (operation == I86_SAR) count = 15;
		else
		{
			i86_mov(&gen->as, 2, &operand, i86_imm(&other, 0));
			return;
		}
	}
	if (gen->cpu >= I86_CPU_386)
	{
		i86_shift(&gen->as, operation, 2, &operand, count);
		return;
	}
	if (count >= 8 && count <= 12 && reg <= I86_BX)
	{
		/* A byte move shifts by eight. */
		I86Operand high;
		I86Operand low;
		i86_reg(&high, reg + 4);
		i86_reg(&low, reg);
		if (operation == I86_SHL)
		{
			i86_mov(&gen->as, 1, &high, &low);
			i86_mov(&gen->as, 1, &low, i86_imm(&other, 0));
		}
		else if (operation == I86_SHR)
		{
			i86_mov(&gen->as, 1, &low, &high);
			i86_mov(&gen->as, 1, &high, i86_imm(&other, 0));
		}
		else if (reg == I86_AX)
		{
			i86_mov(&gen->as, 1, &low, &high);
			i86_byte(&gen->as, 0x98);
		}
		else
		{
			count += 8;
		}
		count -= 8;
	}
	if (count <= 4 || (count >= 8 && count <= 12 && reg <= I86_BX))
	{
		for (; count > 0; count -= 1) i86_shift(&gen->as, operation, 2, &operand, 1);
		return;
	}
	i86_mov(&gen->as, 1, i86_reg(&other, I86_CL), i86_imm(&operand, count));
	i86_shift(&gen->as, operation, 2, i86_reg(&operand, reg), I86_SHIFT_CL);
}

static I86Shift shift_kind(IrOp op)
{
	return op == IR_SHL ? I86_SHL : op == IR_SHR ? I86_SHR : I86_SAR;
}

static void emit_shift(Gen* gen, int id)
{
	IrInst* inst = &gen->func->insts[id];
	int size = value_size(gen, id);
	I86Shift operation = shift_kind((IrOp)inst->op);
	long long constant = 0;
	int is_constant = constant_of(gen, inst->arg1, &constant);
	I86Operand operand;
	I86Operand other;
	Loc count;
	if (!live_value(gen, id)) return;
	if (size == 8)
	{
		call_helper64(gen, id,
		              operation == I86_SHL   ? "__ddc_shl64"
		              : operation == I86_SHR ? "__ddc_shr64"
		                                     : "__ddc_sar64",
		              1);
		return;
	}
	value_loc(gen, inst->arg1, 0, &count);
	if (size == 4)
	{
		Loc low;
		Loc high;
		int regs[2];
		/* When every use truncates the result, its high word is not wanted. */
		int words = gen->low_only[id] ? 1 : 2;
		value_loc(gen, inst->arg0, 0, &low);
		value_loc(gen, inst->arg0, 1, &high);
		regs[0] = I86_AX;
		regs[1] = I86_BX;
		if (is_constant && (constant & 31) >= 16)
		{
			/* One word moves into the other's place, and what is left is a
			   word shift. */
			int amount = (int)(constant & 31) - 16;
			if (operation == I86_SHL)
			{
				move_to_reg(gen, I86_BX, &low);
				shift_word(gen, I86_SHL, I86_BX, amount);
				i86_mov(&gen->as, 2, i86_reg(&operand, I86_AX), i86_imm(&other, 0));
			}
			else
			{
				move_to_reg(gen, I86_AX, &high);
				if (words == 2 && operation == I86_SAR)
				{
					i86_mov(&gen->as, 2, i86_reg(&operand, I86_BX), i86_reg(&other, I86_AX));
					i86_shift(&gen->as, I86_SHL, 2, i86_reg(&operand, I86_BX), 1);
					i86_alu(&gen->as, I86_SBB, 2, i86_reg(&operand, I86_BX), i86_reg(&other, I86_BX));
				}
				else if (words == 2)
				{
					i86_mov(&gen->as, 2, i86_reg(&operand, I86_BX), i86_imm(&other, 0));
				}
				shift_word(gen, operation, I86_AX, amount);
			}
			place_value(gen, id, regs, words);
			return;
		}
		move_to_reg(gen, I86_AX, &low);
		move_to_reg(gen, I86_BX, &high);
		if (is_constant)
		{
			int amount = (int)(constant & 31);
			if (amount > 0 && gen->cpu >= I86_CPU_386)
			{
				if (operation == I86_SHL)
				{
					i86_double_shift(&gen->as, 0, i86_reg(&operand, I86_BX), I86_AX, amount);
					i86_shift(&gen->as, I86_SHL, 2, i86_reg(&operand, I86_AX), amount);
				}
				else
				{
					i86_double_shift(&gen->as, 1, i86_reg(&operand, I86_AX), I86_BX, amount);
					i86_shift(&gen->as, operation, 2, i86_reg(&operand, I86_BX), amount);
				}
			}
			else if (amount > 0)
			{
				int single = amount;
				if (amount >= 8 && amount <= 11)
				{
					/* Eight bits move as bytes between the two words. */
					I86Operand a;
					I86Operand b;
					if (operation == I86_SHL)
					{
						i86_mov(&gen->as, 1, i86_reg(&a, I86_BH), i86_reg(&b, I86_BL));
						i86_mov(&gen->as, 1, i86_reg(&a, I86_BL), i86_reg(&b, I86_AH));
						i86_mov(&gen->as, 1, i86_reg(&a, I86_AH), i86_reg(&b, I86_AL));
						i86_mov(&gen->as, 1, i86_reg(&a, I86_AL), i86_imm(&b, 0));
					}
					else if (operation == I86_SHR)
					{
						i86_mov(&gen->as, 1, i86_reg(&a, I86_AL), i86_reg(&b, I86_AH));
						i86_mov(&gen->as, 1, i86_reg(&a, I86_AH), i86_reg(&b, I86_BL));
						i86_mov(&gen->as, 1, i86_reg(&a, I86_BL), i86_reg(&b, I86_BH));
						i86_mov(&gen->as, 1, i86_reg(&a, I86_BH), i86_imm(&b, 0));
					}
					else
					{
						i86_mov(&gen->as, 1, i86_reg(&a, I86_AL), i86_reg(&b, I86_AH));
						i86_mov(&gen->as, 1, i86_reg(&a, I86_AH), i86_reg(&b, I86_BL));
						i86_xchg(&gen->as, 2, I86_AX, i86_reg(&b, I86_BX));
						i86_mov(&gen->as, 1, i86_reg(&a, I86_AL), i86_reg(&b, I86_AH));
						i86_byte(&gen->as, 0x98);
						i86_xchg(&gen->as, 2, I86_AX, i86_reg(&b, I86_BX));
					}
					single = amount - 8;
				}
				if (single <= 4)
				{
					for (; single > 0; single -= 1)
					{
						if (operation == I86_SHL)
						{
							i86_shift(&gen->as, I86_SHL, 2, i86_reg(&operand, I86_AX), 1);
							i86_shift(&gen->as, I86_RCL, 2, i86_reg(&operand, I86_BX), 1);
						}
						else
						{
							i86_shift(&gen->as, operation, 2, i86_reg(&operand, I86_BX), 1);
							i86_shift(&gen->as, I86_RCR, 2, i86_reg(&operand, I86_AX), 1);
						}
					}
				}
				else
				{
					int loop = i86_label(&gen->as);
					i86_mov(&gen->as, 2, i86_reg(&operand, I86_CX), i86_imm(&other, single));
					i86_bind(&gen->as, loop);
					if (operation == I86_SHL)
					{
						i86_shift(&gen->as, I86_SHL, 2, i86_reg(&operand, I86_AX), 1);
						i86_shift(&gen->as, I86_RCL, 2, i86_reg(&operand, I86_BX), 1);
					}
					else
					{
						i86_shift(&gen->as, operation, 2, i86_reg(&operand, I86_BX), 1);
						i86_shift(&gen->as, I86_RCR, 2, i86_reg(&operand, I86_AX), 1);
					}
					i86_short_branch(&gen->as, 0xe2, loop);
				}
			}
		}
		else
		{
			/* A variable count shifts a bit at a time, CX counting. */
			int loop = i86_label(&gen->as);
			int done = i86_label(&gen->as);
			move_to_reg(gen, I86_CX, &count);
			i86_alu(&gen->as, I86_AND, 2, i86_reg(&operand, I86_CX), i86_imm(&other, 31));
			i86_jump_if(&gen->as, I86_E, done);
			i86_bind(&gen->as, loop);
			if (operation == I86_SHL)
			{
				i86_shift(&gen->as, I86_SHL, 2, i86_reg(&operand, I86_AX), 1);
				i86_shift(&gen->as, I86_RCL, 2, i86_reg(&operand, I86_BX), 1);
			}
			else
			{
				i86_shift(&gen->as, operation, 2, i86_reg(&operand, I86_BX), 1);
				i86_shift(&gen->as, I86_RCR, 2, i86_reg(&operand, I86_AX), 1);
			}
			i86_short_branch(&gen->as, 0xe2, loop);
			i86_bind(&gen->as, done);
		}
		place_value(gen, id, regs, 2);
		return;
	}

	{
		/* A word or a byte shifts in a register: the result's own unless it is
		   CX and CL holds the count, or a byte move needs a byte register. */
		Loc result;
		Loc source;
		int work;
		int amount = is_constant ? (int)(constant & 31) : 0;
		int uses_cl = !is_constant || !word_shift_without_cl(gen, amount);
		value_loc(gen, id, 0, &result);
		value_loc(gen, inst->arg0, 0, &source);
		work = I86_AX;
		if (result.kind == LOC_REG && !(uses_cl && result.reg == I86_CX) &&
		    !(is_constant && amount >= 8 && amount <= 12 && gen->cpu < I86_CPU_386 && result.reg > I86_BX))
			work = result.reg;
		if (size == 1 && operation != I86_SHL)
		{
			/* A byte shifted right is first widened by its signedness. */
			move_to_reg(gen, I86_AX, &source);
			if (operation == I86_SAR) i86_byte(&gen->as, 0x98);
			else i86_mov(&gen->as, 1, i86_reg(&operand, I86_AH), i86_imm(&other, 0));
			if (work != I86_AX) i86_mov(&gen->as, 2, i86_reg(&operand, work), i86_reg(&other, I86_AX));
		}
		else
		{
			Loc target;
			reg_loc(&target, work);
			move_word(gen, &target, &source);
		}
		if (is_constant)
		{
			shift_word(gen, operation, work, amount);
		}
		else
		{
			move_to_reg(gen, I86_CX, &count);
			i86_shift(&gen->as, operation, 2, i86_reg(&operand, work), I86_SHIFT_CL);
		}
		if (work != (result.kind == LOC_REG ? result.reg : -1)) place_word(gen, id, work);
	}
}

/* ------------------------------------------------------------- conversions */

/* The sign of a word, as 0 or FFFFh in AX, without touching DX. */
static void sign_word(Gen* gen, const Loc* word)
{
	I86Operand ax;
	I86Operand same;
	move_to_reg(gen, I86_AX, word);
	i86_shift(&gen->as, I86_SHL, 2, i86_reg(&ax, I86_AX), 1);
	i86_alu(&gen->as, I86_SBB, 2, i86_reg(&ax, I86_AX), i86_reg(&same, I86_AX));
}

static void emit_convert(Gen* gen, int id)
{
	IrInst* inst = &gen->func->insts[id];
	int from_size = value_size(gen, inst->arg0);
	int to_parts = value_parts(gen, id);
	int from_parts = value_parts(gen, inst->arg0);
	int part;
	I86Operand operand;
	I86Operand other;
	Loc result;
	Loc source;
	if (!live_value(gen, id)) return;

	if (inst->op == IR_TRUNC || inst->op == IR_BITCAST || from_size >= value_size(gen, id))
	{
		for (part = 0; part < to_parts; part += 1)
		{
			value_loc(gen, id, part, &result);
			value_loc(gen, inst->arg0, part, &source);
			move_word(gen, &result, &source);
		}
		return;
	}

	value_loc(gen, id, 0, &result);
	value_loc(gen, inst->arg0, 0, &source);
	if (from_size == 1)
	{
		/* A byte widens to a word first: with MOVSX or MOVZX on a 386, from a
		   byte register or the frame, and otherwise with CBW or by clearing
		   the high byte. */
		if (gen->cpu >= I86_CPU_386 && (source.kind == LOC_MEM || (source.kind == LOC_REG && source.reg <= I86_BX)))
		{
			int work = result.kind == LOC_REG ? result.reg : I86_AX;
			i86_extend(&gen->as, inst->op == IR_SEXT, work, loc_operand(&operand, &source));
			if (work == I86_AX) place_word(gen, id, I86_AX);
		}
		else if (inst->op == IR_SEXT)
		{
			move_to_reg(gen, I86_AX, &source);
			i86_byte(&gen->as, 0x98);
			place_word(gen, id, I86_AX);
		}
		else if (result.kind == LOC_REG && result.reg <= I86_BX)
		{
			move_word(gen, &result, &source);
			i86_mov(&gen->as, 1, i86_reg(&operand, result.reg + 4), i86_imm(&other, 0));
		}
		else
		{
			move_to_reg(gen, I86_AX, &source);
			i86_mov(&gen->as, 1, i86_reg(&operand, I86_AH), i86_imm(&other, 0));
			place_word(gen, id, I86_AX);
		}
		from_parts = 1;
	}
	else
	{
		for (part = 0; part < from_parts; part += 1)
		{
			value_loc(gen, id, part, &result);
			value_loc(gen, inst->arg0, part, &source);
			move_word(gen, &result, &source);
		}
	}
	if (to_parts <= from_parts) return;

	/* The words above are the sign, or zero. */
	if (inst->op == IR_SEXT)
	{
		Loc ax;
		reg_loc(&ax, I86_AX);
		value_loc(gen, id, from_parts - 1, &source);
		sign_word(gen, &source);
		for (part = from_parts; part < to_parts; part += 1)
		{
			value_loc(gen, id, part, &result);
			move_word(gen, &result, &ax);
		}
		return;
	}
	for (part = from_parts; part < to_parts; part += 1)
	{
		Loc zero;
		imm_loc(&zero, 0);
		value_loc(gen, id, part, &result);
		move_word(gen, &result, &zero);
	}
}

/* ------------------------------------------------------------ comparisons */

static I86Condition condition_of(IrOp op, int swapped)
{
	switch (op)
	{
	case IR_EQ: return I86_E;
	case IR_NE: return I86_NE;
	case IR_SLT: return swapped ? I86_G : I86_L;
	case IR_SLE: return swapped ? I86_GE : I86_LE;
	case IR_ULT: return swapped ? I86_A : I86_B;
	default: return swapped ? I86_AE : I86_BE;
	}
}

/* Compares one word, or with `bytes` set one byte, of two operands, and says
   whether they went in swapped, as they must when the left is an immediate. */
static int compare_words(Gen* gen, const Loc* left_loc, const Loc* right_loc, int bytes)
{
	Loc left = *left_loc;
	Loc right = *right_loc;
	I86Operand a;
	I86Operand b;
	int swapped = 0;
	if (right.kind == LOC_REG && right.reg == I86_AX && !(left.kind == LOC_REG && left.reg == I86_AX))
	{
		/* An operand passed in AX goes on the left, where it is read first. */
		Loc swap = left;
		left = right;
		right = swap;
		swapped = 1;
	}
	if (bytes)
	{
		int reg = byte_register(gen, &left, I86_AX);
		if (right.kind == LOC_IMM && right.symbol == NULL && (right.value & 0xff) == 0)
		{
			/* TEST leaves the flags a comparison with zero would. */
			i86_test(&gen->as, 1, i86_reg(&a, reg), i86_reg(&b, reg));
		}
		else if (right.kind == LOC_IMM && right.symbol == NULL)
		{
			i86_alu(&gen->as, I86_CMP, 1, i86_reg(&a, reg), i86_imm(&b, right.value & 0xff));
		}
		else if (right.kind == LOC_MEM)
		{
			i86_alu(&gen->as, I86_CMP, 1, i86_reg(&a, reg), loc_operand(&b, &right));
		}
		else
		{
			i86_alu(&gen->as, I86_CMP, 1, i86_reg(&a, reg), i86_reg(&b, byte_register(gen, &right, I86_BX)));
		}
		return swapped;
	}
	if (left.kind == LOC_IMM && right.kind != LOC_IMM && right.kind != LOC_FRAME)
	{
		Loc swap = left;
		left = right;
		right = swap;
		swapped = !swapped;
	}
	if (left.kind == LOC_IMM || left.kind == LOC_FRAME || (left.kind == LOC_MEM && right.kind == LOC_MEM))
	{
		move_to_reg(gen, I86_AX, &left);
		reg_loc(&left, I86_AX);
	}
	if (right.kind == LOC_FRAME)
	{
		move_to_reg(gen, I86_BX, &right);
		reg_loc(&right, I86_BX);
	}
	if (left.kind == LOC_REG && right.kind == LOC_IMM && right.symbol == NULL && right.value == 0)
	{
		i86_test(&gen->as, 2, loc_operand(&a, &left), loc_operand(&b, &left));
		return swapped;
	}
	i86_alu(&gen->as, I86_CMP, 2, loc_operand(&a, &left), loc_operand(&b, &right));
	return swapped;
}

/* Jumps to `if_true` when the comparison holds and to `if_false` when it does
   not; the last jump is left out when its target comes next. */
static void compare_and_branch(Gen* gen, IrOp op, int left, int right, int if_true, int if_false)
{
	int parts = value_parts(gen, left);
	int bytes = value_size(gen, left) == 1;
	int part;
	Loc a;
	Loc b;
	if (parts == 1)
	{
		int swapped;
		value_loc(gen, left, 0, &a);
		value_loc(gen, right, 0, &b);
		swapped = compare_words(gen, &a, &b, bytes);
		i86_jump_if(&gen->as, condition_of(op, swapped), if_true);
		i86_jump(&gen->as, if_false);
		return;
	}
	if (op == IR_EQ || op == IR_NE)
	{
		for (part = 0; part < parts; part += 1)
		{
			value_loc(gen, left, part, &a);
			value_loc(gen, right, part, &b);
			compare_words(gen, &a, &b, 0);
			i86_jump_if(&gen->as, I86_NE, op == IR_EQ ? if_false : if_true);
		}
		i86_jump(&gen->as, op == IR_EQ ? if_true : if_false);
		return;
	}
	/* Ordered: the high words decide unless they are equal, signed only at the
	   top, and the low word last, where equality counts for <=. */
	for (part = parts - 1; part >= 0; part -= 1)
	{
		int is_signed = part == parts - 1 && (op == IR_SLT || op == IR_SLE);
		int swapped;
		I86Condition less;
		I86Condition greater;
		value_loc(gen, left, part, &a);
		value_loc(gen, right, part, &b);
		swapped = compare_words(gen, &a, &b, 0);
		less = is_signed ? I86_L : I86_B;
		greater = is_signed ? I86_G : I86_A;
		if (swapped)
		{
			I86Condition swap = less;
			less = greater;
			greater = swap;
		}
		if (part > 0)
		{
			i86_jump_if(&gen->as, less, if_true);
			i86_jump_if(&gen->as, greater, if_false);
			continue;
		}
		if (op == IR_SLE || op == IR_ULE) i86_jump_if(&gen->as, swapped ? I86_AE : I86_BE, if_true);
		else i86_jump_if(&gen->as, swapped ? I86_A : I86_B, if_true);
		i86_jump(&gen->as, if_false);
	}
}

/* The comparison that holds exactly when this one does not. */
static void invert_comparison(IrOp* op, int* left, int* right)
{
	int swap;
	switch (*op)
	{
	case IR_EQ: *op = IR_NE; return;
	case IR_NE: *op = IR_EQ; return;
	case IR_SLT: *op = IR_SLE; break;
	case IR_SLE: *op = IR_SLT; break;
	case IR_ULT: *op = IR_ULE; break;
	default: *op = IR_ULT; break;
	}
	swap = *left;
	*left = *right;
	*right = swap;
}

static void emit_compare(Gen* gen, int id)
{
	IrInst* inst = &gen->func->insts[id];
	int parts = value_parts(gen, id);
	int part;
	Loc result;
	if (!live_value(gen, id)) return;
	value_loc(gen, id, 0, &result);
	if (gen->cpu >= I86_CPU_386 && value_parts(gen, inst->arg0) == 1)
	{
		Loc a;
		Loc b;
		I86Operand al;
		I86Operand zero;
		int swapped;
		value_loc(gen, inst->arg0, 0, &a);
		value_loc(gen, inst->arg1, 0, &b);
		swapped = compare_words(gen, &a, &b, value_size(gen, inst->arg0) == 1);
		i86_set(&gen->as, condition_of((IrOp)inst->op, swapped), i86_reg(&al, I86_AL));
		i86_mov(&gen->as, 1, i86_reg(&al, I86_AH), i86_imm(&zero, 0));
		place_word(gen, id, I86_AX);
	}
	else
	{
		int done = i86_label(&gen->as);
		int zero = i86_label(&gen->as);
		Loc one;
		Loc nothing;
		imm_loc(&one, 1);
		imm_loc(&nothing, 0);
		move_word(gen, &result, &one);
		compare_and_branch(gen, (IrOp)inst->op, inst->arg0, inst->arg1, done, zero);
		i86_bind(&gen->as, zero);
		move_word(gen, &result, &nothing);
		i86_bind(&gen->as, done);
	}
	for (part = 1; part < parts; part += 1)
	{
		Loc nothing;
		imm_loc(&nothing, 0);
		value_loc(gen, id, part, &result);
		move_word(gen, &result, &nothing);
	}
}

/* Jumps to `if_true` when a value is nonzero and to `if_false` when it is not;
   a byte is only its low byte. `next` is the label that follows, if known. */
static void test_value(Gen* gen, int value, int if_true, int if_false, int next)
{
	int parts = value_parts(gen, value);
	I86Operand a;
	I86Operand b;
	Loc word;
	int part;
	if (gen->kind[value] == VALUE_CONST)
	{
		i86_jump(&gen->as, gen->func->insts[value].imm != 0 ? if_true : if_false);
		return;
	}
	if (gen->kind[value] == VALUE_GLOBAL || gen->kind[value] == VALUE_FRAME)
	{
		i86_jump(&gen->as, if_true);
		return;
	}
	value_loc(gen, value, 0, &word);
	if (value_size(gen, value) == 1)
	{
		if (word.kind == LOC_MEM)
		{
			i86_alu(&gen->as, I86_CMP, 1, loc_operand(&a, &word), i86_imm(&b, 0));
		}
		else
		{
			int reg = byte_register(gen, &word, I86_AX);
			i86_test(&gen->as, 1, i86_reg(&a, reg), i86_reg(&b, reg));
		}
	}
	else if (parts == 1)
	{
		if (word.kind == LOC_REG) i86_test(&gen->as, 2, i86_reg(&a, word.reg), i86_reg(&b, word.reg));
		else i86_alu(&gen->as, I86_CMP, 2, loc_operand(&a, &word), i86_imm(&b, 0));
	}
	else
	{
		Loc ax;
		reg_loc(&ax, I86_AX);
		move_to_reg(gen, I86_AX, &word);
		for (part = 1; part < parts; part += 1)
		{
			value_loc(gen, value, part, &word);
			alu_word(gen, I86_OR, &ax, &word);
		}
	}
	if (if_true == next)
	{
		i86_jump_if(&gen->as, I86_E, if_false);
		return;
	}
	i86_jump_if(&gen->as, I86_NE, if_true);
	i86_jump(&gen->as, if_false);
}

static void emit_select(Gen* gen, int id)
{
	IrInst* inst = &gen->func->insts[id];
	int parts = value_parts(gen, id);
	int chosen = i86_label(&gen->as);
	int other = i86_label(&gen->as);
	int done = i86_label(&gen->as);
	int part;
	if (!live_value(gen, id)) return;
	test_value(gen, inst->arg0, chosen, other, chosen);
	i86_bind(&gen->as, chosen);
	for (part = 0; part < parts; part += 1)
	{
		Loc result;
		Loc source;
		value_loc(gen, id, part, &result);
		value_loc(gen, inst->arg1, part, &source);
		move_word(gen, &result, &source);
	}
	i86_jump(&gen->as, done);
	i86_bind(&gen->as, other);
	for (part = 0; part < parts; part += 1)
	{
		Loc result;
		Loc source;
		value_loc(gen, id, part, &result);
		value_loc(gen, inst->arg2, part, &source);
		move_word(gen, &result, &source);
	}
	i86_bind(&gen->as, done);
}

/* ------------------------------------------------------------------ calls */

static void emit_call(Gen* gen, int id)
{
	IrFunc* function = gen->func;
	IrInst* inst = &function->insts[id];
	int bytes = 0;
	int index;
	for (index = inst->extra_count - 1; index >= 0; index -= 1)
	{
		int value = function->extra.data[inst->extra_start + index];
		push_value(gen, value);
		bytes += 2 * value_parts(gen, value);
	}
	if (inst->symbol != NULL)
	{
		i86_call(&gen->as, inst->symbol);
	}
	else
	{
		Loc target;
		I86Operand operand;
		value_loc(gen, inst->arg0, 0, &target);
		if (target.kind == LOC_IMM && target.symbol != NULL && target.value == 0)
		{
			i86_call(&gen->as, target.symbol);
		}
		else
		{
			readable(gen, &target, I86_BX);
			i86_call_indirect(&gen->as, loc_operand(&operand, &target));
		}
	}
	/* The caller removes the arguments: POP CX is shorter for a word or two,
	   and CX is not live across a call. */
	if (inst->type != IRT_VOID && value_size(gen, id) == 8)
	{
		drop_arguments(gen, bytes);
	}
	else if (bytes == 2 || bytes == 4)
	{
		I86Operand cx;
		for (; bytes > 0; bytes -= 2) i86_pop(&gen->as, i86_reg(&cx, I86_CX));
	}
	else
	{
		drop_arguments(gen, bytes);
	}
	if (inst->type != IRT_VOID)
	{
		int regs[4];
		regs[0] = I86_AX;
		regs[1] = value_size(gen, id) == 8 ? I86_BX : I86_DX;
		regs[2] = I86_CX;
		regs[3] = I86_DX;
		place_value(gen, id, regs, value_parts(gen, id));
	}
}

static void emit_block_operation(Gen* gen, int id)
{
	IrInst* inst = &gen->func->insts[id];
	I86Operand operand;
	I86Operand other;
	Loc destination;
	Loc source;
	long long size = inst->imm;
	if (size <= 0) return;
	value_loc(gen, inst->arg0, 0, &destination);
	value_loc(gen, inst->arg1, 0, &source);
	if (inst->op == IR_MEMCPY)
	{
		push_word(gen, &destination);
		push_word(gen, &source);
		i86_pop(&gen->as, i86_reg(&operand, I86_SI));
		i86_pop(&gen->as, i86_reg(&operand, I86_DI));
		i86_mov(&gen->as, 2, i86_reg(&operand, I86_CX), i86_imm(&other, (int)(size / 2)));
		if (size >= 2)
		{
			i86_byte(&gen->as, 0xf3);
			i86_byte(&gen->as, 0xa5);
		}
		if (size % 2 != 0) i86_byte(&gen->as, 0xa4);
		return;
	}
	push_word(gen, &destination);
	i86_pop(&gen->as, i86_reg(&operand, I86_DI));
	move_to_reg(gen, I86_AX, &source);
	if (size % 2 == 0)
	{
		i86_mov(&gen->as, 1, i86_reg(&operand, I86_AH), i86_reg(&other, I86_AL));
		i86_mov(&gen->as, 2, i86_reg(&operand, I86_CX), i86_imm(&other, (int)(size / 2)));
		i86_byte(&gen->as, 0xf3);
		i86_byte(&gen->as, 0xab);
		return;
	}
	i86_mov(&gen->as, 2, i86_reg(&operand, I86_CX), i86_imm(&other, (int)size));
	i86_byte(&gen->as, 0xf3);
	i86_byte(&gen->as, 0xaa);
}

/* ---------------------------------------------------------- control flow */

static void emit_phi_copies(Gen* gen, int from, int to)
{
	IrFunc* function = gen->func;
	IrBlock* block = &function->blocks[to];
	Move* moves = NULL;
	int count = 0;
	int capacity = 0;
	int cursor;
	for (cursor = 0; cursor < block->instructions.count; cursor += 1)
	{
		int phi = block->instructions.data[cursor];
		int input;
		int part;
		if (function->insts[phi].op != IR_PHI) break;
		if (!live_value(gen, phi)) continue;
		for (input = 0; input < ir_arg_count(function, phi); input += 1)
		{
			int value;
			if (ir_phi_pred(function, phi, input) != from) continue;
			value = ir_arg(function, phi, input);
			if (value == IR_NONE) break;
			for (part = 0; part < value_parts(gen, phi); part += 1)
			{
				if (count == capacity)
				{
					capacity = capacity != 0 ? capacity * 2 : 8;
					moves = (Move*)xrealloc(moves, sizeof(Move) * (size_t)capacity);
				}
				value_loc(gen, phi, part, &moves[count].destination);
				value_loc(gen, value, part, &moves[count].source);
				count += 1;
			}
			break;
		}
	}
	if (count > 0) parallel_move(gen, moves, count);
	xfree(moves);
}

static void emit_epilogue(Gen* gen)
{
	I86Operand operand;
	I86Operand memory;
	int saves = (gen->saves_si ? 1 : 0) + (gen->saves_di ? 1 : 0);
	if (gen->frame_size > 0)
	{
		if (saves > 0) i86_lea(&gen->as, I86_SP, i86_mem(&memory, I86_BP, I86_NOREG, -2 * saves));
		else i86_mov(&gen->as, 2, i86_reg(&operand, I86_SP), i86_reg(&memory, I86_BP));
	}
	if (gen->saves_di) i86_pop(&gen->as, i86_reg(&operand, I86_DI));
	if (gen->saves_si) i86_pop(&gen->as, i86_reg(&operand, I86_SI));
	if (gen->needs_frame) i86_pop(&gen->as, i86_reg(&operand, I86_BP));
	i86_byte(&gen->as, 0xc3);
}

static void emit_return(Gen* gen, int id)
{
	IrInst* inst = &gen->func->insts[id];
	if (inst->arg0 != IR_NONE)
	{
		Move moves[PARTS];
		int parts = value_parts(gen, inst->arg0);
		int part;
		static const int word_regs[4] = {I86_AX, I86_BX, I86_CX, I86_DX};
		for (part = 0; part < parts; part += 1)
		{
			reg_loc(&moves[part].destination, parts == 2 && part == 1 ? I86_DX : word_regs[part]);
			value_loc(gen, inst->arg0, part, &moves[part].source);
		}
		/* AX and BX are never sources, so the destinations cannot be read
		   after they are written, except DX and CX for a 64-bit value, which
		   lives in the frame. */
		parallel_move(gen, moves, parts);
	}
	if (gen->epilogue_bytes > 0) emit_epilogue(gen);
	else i86_jump(&gen->as, gen->epilogue);
}

static void emit_branch(Gen* gen, int id, int next)
{
	IrFunc* function = gen->func;
	IrInst* inst = &function->insts[id];
	int taken = gen->block_label[inst->target0];
	int not_taken = gen->block_label[inst->target1];
	int condition = inst->arg0;
	if (gen->kind[condition] == VALUE_FUSED)
	{
		IrOp op = (IrOp)function->insts[condition].op;
		int left = function->insts[condition].arg0;
		int right = function->insts[condition].arg1;
		if (inst->target0 == next)
		{
			invert_comparison(&op, &left, &right);
			compare_and_branch(gen, op, left, right, not_taken, taken);
		}
		else
		{
			compare_and_branch(gen, op, left, right, taken, not_taken);
		}
		return;
	}
	test_value(gen, condition, taken, not_taken, inst->target0 == next ? taken : -1);
}

static void emit_instruction(Gen* gen, int id, int next_block)
{
	IrFunc* function = gen->func;
	IrInst* inst = &function->insts[id];
	switch (inst->op)
	{
	case IR_NOP:
	case IR_PHI:
	case IR_CONST:
	case IR_GLOBAL_ADDR:
	case IR_FRAME_ADDR:
	case IR_ARGS_ADDR: return;
	case IR_ARG:
	{
		int part;
		if (!live_value(gen, id) || gen->regs[id * PARTS] < 0) return;
		for (part = 0; part < value_parts(gen, id); part += 1)
		{
			Loc result;
			Loc home;
			value_loc(gen, id, part, &result);
			set_loc(&home, LOC_MEM);
			home.offset = gen->home[id] + 2 * part;
			move_word(gen, &result, &home);
		}
		return;
	}
	case IR_ADD:
	case IR_SUB:
	case IR_AND:
	case IR_OR:
	case IR_XOR: emit_binary(gen, id); return;
	case IR_NEG:
	case IR_NOT: emit_unary(gen, id); return;
	case IR_MUL:
		if (live_value(gen, id)) emit_multiply(gen, id);
		return;
	case IR_SDIV:
	case IR_UDIV:
	case IR_SREM:
	case IR_UREM:
		if (live_value(gen, id)) emit_divide(gen, id);
		return;
	case IR_SHL:
	case IR_SHR:
	case IR_SAR: emit_shift(gen, id); return;
	case IR_EQ:
	case IR_NE:
	case IR_SLT:
	case IR_SLE:
	case IR_ULT:
	case IR_ULE:
		if (gen->kind[id] != VALUE_FUSED) emit_compare(gen, id);
		return;
	case IR_SEXT:
	case IR_ZEXT:
	case IR_TRUNC:
	case IR_BITCAST: emit_convert(gen, id); return;
	case IR_SELECT: emit_select(gen, id); return;
	case IR_LOAD: emit_load(gen, id); return;
	case IR_STORE: emit_store(gen, id); return;
	case IR_CALL: emit_call(gen, id); return;
	case IR_MEMCPY:
	case IR_MEMSET: emit_block_operation(gen, id); return;
	case IR_JUMP:
		emit_phi_copies(gen, inst->block, inst->target0);
		i86_jump(&gen->as, gen->block_label[inst->target0]);
		return;
	case IR_BRANCH: emit_branch(gen, id, next_block); return;
	case IR_RETURN: emit_return(gen, id); return;
	case IR_UNREACHABLE: return;
	default: internal_error(gen, id, ir_op_name((IrOp)inst->op)); return;
	}
}

/* The bytes the epilogue takes; one that short is copied to each return
   rather than jumped to. */
static int epilogue_size(Gen* gen)
{
	int size = 1;
	int saves = (gen->saves_si ? 1 : 0) + (gen->saves_di ? 1 : 0);
	if (gen->frame_size > 0) size += saves > 0 ? 3 : 2;
	size += saves;
	if (gen->needs_frame) size += 1;
	return size;
}

static void emit_prologue(Gen* gen)
{
	I86Operand operand;
	I86Operand other;
	if (gen->needs_frame)
	{
		i86_push(&gen->as, i86_reg(&operand, I86_BP));
		i86_mov(&gen->as, 2, i86_reg(&operand, I86_BP), i86_reg(&other, I86_SP));
	}
	if (gen->saves_si) i86_push(&gen->as, i86_reg(&operand, I86_SI));
	if (gen->saves_di) i86_push(&gen->as, i86_reg(&operand, I86_DI));
	if (gen->frame_size > 0)
	{
		i86_alu(&gen->as, I86_SUB, 2, i86_reg(&operand, I86_SP), i86_imm(&other, gen->frame_size));
	}
}

/* Whether the code reaches anything through BP. */
static void find_frame_uses(Gen* gen)
{
	IrFunc* function = gen->func;
	int position;
	for (position = 0; position < gen->order.count; position += 1)
	{
		int id = gen->order.data[position];
		IrInst* inst = &function->insts[id];
		int part;
		if (!gen->needed[id] && gen->kind[id] != VALUE_FUSED) continue;
		if ((inst->op == IR_LOAD || inst->op == IR_STORE) && gen->address[id].frame != 0) gen->needs_frame = 1;
		if (live_value(gen, id) && gen->has_home[id]) gen->needs_frame = 1;
		for (part = 0; part < ir_arg_count(function, id); part += 1)
		{
			int value = ir_arg(function, id, part);
			if (value != IR_NONE && gen->kind[value] == VALUE_FRAME) gen->needs_frame = 1;
			if (value != IR_NONE && value_size(gen, value) == 8 && gen->kind[value] == VALUE_CONST &&
			    (inst->op == IR_MUL || inst->op == IR_SDIV || inst->op == IR_UDIV || inst->op == IR_SREM ||
			     inst->op == IR_UREM || inst->op == IR_SHL || inst->op == IR_SHR || inst->op == IR_SAR))
				gen->needs_scratch = 1;
		}
		if (inst->op == IR_LOAD || inst->op == IR_STORE)
		{
			int term;
			for (term = 0; term < gen->address[id].term_count; term += 1)
			{
				if (gen->kind[gen->address[id].terms[term]] == VALUE_FRAME) gen->needs_frame = 1;
			}
		}
	}
	if (gen->needs_scratch) gen->needs_frame = 1;
}

static void generate_function(Gen* gen, IrFunc* function, DosObject* out)
{
	int count;
	int index;
	StrBuf code;

	gen->func = function;
	split_edges(function);
	ir_remove_dead_code(function);
	ir_analyze(function);

	count = function->inst_count > 0 ? function->inst_count : 1;
	gen->kind = (unsigned char*)xcalloc((size_t)count, 1);
	gen->needed = (unsigned char*)xcalloc((size_t)count, 1);
	gen->address = (Address*)xcalloc((size_t)count, sizeof(Address));
	gen->use_count = (int*)xcalloc((size_t)count, sizeof(int));
	gen->regs = (int*)xcalloc((size_t)count * PARTS, sizeof(int));
	gen->home = (int*)xcalloc((size_t)count, sizeof(int));
	gen->has_home = (unsigned char*)xcalloc((size_t)count, 1);
	gen->start = (int*)xmalloc(sizeof(int) * (size_t)count);
	gen->end = (int*)xmalloc(sizeof(int) * (size_t)count);
	gen->weight = (int*)xcalloc((size_t)count, sizeof(int));
	gen->phi_hint = (int*)xmalloc(sizeof(int) * (size_t)count);
	gen->address_term = (unsigned char*)xcalloc((size_t)count, 1);
	gen->chained = (unsigned char*)xcalloc((size_t)count, 1);
	gen->low_only = (unsigned char*)xcalloc((size_t)count, 1);
	for (index = 0; index < count; index += 1)
	{
		gen->start[index] = -1;
		gen->end[index] = -1;
		gen->phi_hint[index] = -1;
	}
	gen->saves_si = 0;
	gen->saves_di = 0;
	gen->needs_frame = 0;
	gen->needs_scratch = 0;
	gen->frame_size = 0;

	build_layout(gen);
	classify_values(gen);
	find_chains(gen);
	collect_kills(gen);
	build_intervals(gen);
	allocate_registers(gen);
	find_frame_uses(gen);
	if (assign_frame(gen))
	{
		i86_init(&gen->as, gen->cpu);
		gen->epilogue = i86_label(&gen->as);
		for (index = 0; index < function->block_count; index += 1) gen->block_label[index] = i86_label(&gen->as);
		gen->epilogue_bytes = epilogue_size(gen) <= 3 ? epilogue_size(gen) : 0;
		emit_prologue(gen);
		for (index = 0; index < gen->layout.count; index += 1)
		{
			int block = gen->layout.data[index];
			int next = index + 1 < gen->layout.count ? gen->layout.data[index + 1] : -1;
			int cursor;
			i86_bind(&gen->as, gen->block_label[block]);
			for (cursor = 0; cursor < function->blocks[block].instructions.count; cursor += 1)
			{
				int id = function->blocks[block].instructions.data[cursor];
				if (!gen->needed[id] && gen->kind[id] != VALUE_FUSED) continue;
				emit_instruction(gen, id, next);
			}
		}
		i86_bind(&gen->as, gen->epilogue);
		if (gen->epilogue_bytes == 0) emit_epilogue(gen);
		sb_init(&code);
		if (!i86_finish(&gen->as, &code)) internal_error(gen, -1, "an instruction");
		else if (!gen->failed) dos_object_add_code(out, function->name, function->is_static, &code, &gen->as);
		sb_free(&code);
		i86_free(&gen->as);
	}

	xfree(gen->kind);
	xfree(gen->needed);
	xfree(gen->address);
	xfree(gen->use_count);
	xfree(gen->regs);
	xfree(gen->home);
	xfree(gen->has_home);
	xfree(gen->start);
	xfree(gen->end);
	xfree(gen->weight);
	xfree(gen->phi_hint);
	xfree(gen->address_term);
	xfree(gen->chained);
	xfree(gen->low_only);
	xfree(gen->kill);
	xfree(gen->kill_use);
	xfree(gen->kill_prefix);
	xfree(gen->slot_offset);
	xfree(gen->param_offset);
	xfree(gen->param_size);
	xfree(gen->block_start);
	xfree(gen->block_end);
	xfree(gen->block_label);
	intvec_free(&gen->order);
	intvec_free(&gen->layout);
	gen->slot_offset = NULL;
	gen->param_offset = NULL;
	gen->param_size = NULL;
	gen->kill = NULL;
	gen->kill_use = NULL;
	gen->kill_prefix = NULL;
}

/* ------------------------------------------------------------------- data */

static void generate_data(Obj* object, Diagnostics* diagnostics, DosObject* out)
{
	Relocation* relocation;
	int zero = object->relocations == NULL;
	int size = object->init_size > 0 ? object->init_size : (object->type->size > 0 ? object->type->size : 1);
	int align = object->align > 0 ? object->align : object->type->align;
	int atom;
	int index;
	for (index = 0; zero && index < object->init_size; index += 1)
	{
		if (object->init_bytes[index] != 0) zero = 0;
	}
	atom = dos_object_define(out, object->name, zero ? DOS_BSS : DOS_DATA, object->is_static, align);
	out->atoms[atom].size = size;
	if (zero) return;
	if (object->init_size > 0) sb_addn(&out->atoms[atom].bytes, object->init_bytes, (size_t)object->init_size);
	while ((int)out->atoms[atom].bytes.count < size) sb_addch(&out->atoms[atom].bytes, 0);
	for (relocation = object->relocations; relocation != NULL; relocation = relocation->next)
	{
		if (relocation->size < 2 || relocation->offset < 0 || relocation->offset + 2 > size)
		{
			diag_error(diagnostics, "ddc.dos.invalid-relocation", object->offset,
			           "an address cannot initialise a %d-byte object", relocation->size);
			continue;
		}
		out->atoms[atom].bytes.data[relocation->offset] = 0;
		out->atoms[atom].bytes.data[relocation->offset + 1] = 0;
		dos_atom_relocate(out, atom, relocation->offset, I86_FIX_ABS16, relocation->symbol, (int)relocation->addend);
	}
}

int i86_generate(IrModule* module, TranslationUnit* unit, Diagnostics* diagnostics, I86Cpu cpu, DosObject* out)
{
	Gen gen;
	IrFunc* function;
	Obj* object;
	memset(&gen, 0, sizeof(gen));
	gen.diagnostics = diagnostics;
	gen.cpu = cpu;
	for (function = module->functions; function != NULL; function = function->next)
	{
		gen.failed = 0;
		generate_function(&gen, function, out);
		if (diagnostics->error_count != 0) return 0;
	}
	for (object = unit->globals; object != NULL; object = object->next)
	{
		if (object->kind != OBJ_GLOBAL || !object->is_definition) continue;
		generate_data(object, diagnostics, out);
	}
	return diagnostics->error_count == 0;
}
