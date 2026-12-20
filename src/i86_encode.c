#include "i86_encode.h"

#include <stdlib.h>
#include <string.h>

I86Operand* i86_reg(I86Operand* operand, int reg)
{
	memset(operand, 0, sizeof(*operand));
	operand->kind = I86_OPERAND_REG;
	operand->reg = (unsigned char)reg;
	operand->base = I86_NOREG;
	operand->index = I86_NOREG;
	return operand;
}

I86Operand* i86_imm(I86Operand* operand, int value)
{
	memset(operand, 0, sizeof(*operand));
	operand->kind = I86_OPERAND_IMM;
	operand->base = I86_NOREG;
	operand->index = I86_NOREG;
	operand->value = value;
	return operand;
}

I86Operand* i86_imm_symbol(I86Operand* operand, const char* symbol, int addend)
{
	i86_imm(operand, addend);
	operand->symbol = symbol;
	return operand;
}

I86Operand* i86_mem(I86Operand* operand, int base, int index, int displacement)
{
	memset(operand, 0, sizeof(*operand));
	operand->kind = I86_OPERAND_MEM;
	operand->base = (unsigned char)base;
	operand->index = (unsigned char)index;
	operand->value = displacement;
	return operand;
}

I86Operand* i86_mem_symbol(I86Operand* operand, int base, int index, const char* symbol, int addend)
{
	i86_mem(operand, base, index, addend);
	operand->symbol = symbol;
	return operand;
}

/* ------------------------------------------------------------------ items */

void i86_init(I86Asm* assembler, I86Cpu cpu)
{
	memset(assembler, 0, sizeof(*assembler));
	sb_init(&assembler->bytes);
	assembler->cpu = cpu;
	assembler->bound_at = -1;
}

void i86_free(I86Asm* assembler)
{
	sb_free(&assembler->bytes);
	xfree(assembler->items);
	xfree(assembler->labels);
	xfree(assembler->fixups);
	xfree(assembler->fixup_items);
	memset(assembler, 0, sizeof(*assembler));
}

static I86Item* new_item(I86Asm* assembler, int kind)
{
	I86Item* item;
	if (assembler->item_count == assembler->item_capacity)
	{
		assembler->item_capacity = assembler->item_capacity != 0 ? assembler->item_capacity * 2 : 32;
		assembler->items = (I86Item*)xrealloc(assembler->items, (size_t)assembler->item_capacity * sizeof(I86Item));
	}
	item = &assembler->items[assembler->item_count];
	memset(item, 0, sizeof(*item));
	item->kind = kind;
	item->start = (int)assembler->bytes.count;
	item->end = item->start;
	item->label = -1;
	assembler->item_count += 1;
	return item;
}

/* Bytes extend the item before them, unless a label or a branch has to start a
   new one there. */
static I86Item* open_bytes(I86Asm* assembler)
{
	if (assembler->item_count > 0 && assembler->bound_at != assembler->item_count &&
	    assembler->items[assembler->item_count - 1].kind == I86_ITEM_BYTES)
	{
		return &assembler->items[assembler->item_count - 1];
	}
	return new_item(assembler, I86_ITEM_BYTES);
}

static void put(I86Asm* assembler, int value)
{
	I86Item* item = open_bytes(assembler);
	sb_addch(&assembler->bytes, (char)(unsigned char)(value & 0xff));
	item->end = (int)assembler->bytes.count;
}

static void put_fixup(I86Asm* assembler, int kind, const char* symbol, int addend)
{
	I86Fixup* fixup;
	open_bytes(assembler);
	if (assembler->fixup_count == assembler->fixup_capacity)
	{
		assembler->fixup_capacity = assembler->fixup_capacity != 0 ? assembler->fixup_capacity * 2 : 16;
		assembler->fixups = (I86Fixup*)xrealloc(assembler->fixups,
		                                        (size_t)assembler->fixup_capacity * sizeof(I86Fixup));
		assembler->fixup_items = (int*)xrealloc(assembler->fixup_items,
		                                        (size_t)assembler->fixup_capacity * sizeof(int));
	}
	fixup = &assembler->fixups[assembler->fixup_count];
	fixup->offset = (int)assembler->bytes.count;
	fixup->kind = kind;
	fixup->symbol = symbol;
	fixup->addend = addend;
	assembler->fixup_items[assembler->fixup_count] = assembler->item_count - 1;
	assembler->fixup_count += 1;
}

/* A 16-bit field: a number, or a symbol's address that the linker writes. */
static void put_word(I86Asm* assembler, int value, const char* symbol)
{
	if (symbol != NULL)
	{
		put_fixup(assembler, I86_FIX_ABS16, symbol, value);
		value = 0;
	}
	put(assembler, value);
	put(assembler, value >> 8);
}

static int signed16(int value)
{
	value &= 0xffff;
	return value >= 0x8000 ? value - 0x10000 : value;
}

static int fits_byte(int value)
{
	value = signed16(value);
	return value >= -128 && value <= 127;
}

void i86_byte(I86Asm* assembler, int value)
{
	put(assembler, value);
}

/* --------------------------------------------------------------- encoding */

/* The 16-bit ModR/M forms: [BX+SI] [BX+DI] [BP+SI] [BP+DI] [SI] [DI] [BP] [BX],
   with an 8- or 16-bit displacement, or a direct address. */
static void put_modrm(I86Asm* assembler, int field, const I86Operand* operand)
{
	int base = operand->base;
	int index = operand->index;
	int rm;
	int mod;
	if (operand->kind == I86_OPERAND_REG)
	{
		put(assembler, 0xc0 | (field << 3) | (operand->reg & 7));
		return;
	}
	if (operand->kind != I86_OPERAND_MEM)
	{
		assembler->failed = 1;
		return;
	}
	if (base == I86_NOREG && index != I86_NOREG)
	{
		base = index;
		index = I86_NOREG;
	}
	if ((base == I86_SI || base == I86_DI) && (index == I86_BX || index == I86_BP))
	{
		int swap = base;
		base = index;
		index = swap;
	}
	if (base == I86_NOREG)
	{
		put(assembler, (field << 3) | 6);
		put_word(assembler, operand->value, operand->symbol);
		return;
	}
	if (index == I86_NOREG)
	{
		switch (base)
		{
		case I86_SI: rm = 4; break;
		case I86_DI: rm = 5; break;
		case I86_BP: rm = 6; break;
		case I86_BX: rm = 7; break;
		default: assembler->failed = 1; return;
		}
	}
	else if (base == I86_BX && index == I86_SI) rm = 0;
	else if (base == I86_BX && index == I86_DI) rm = 1;
	else if (base == I86_BP && index == I86_SI) rm = 2;
	else if (base == I86_BP && index == I86_DI) rm = 3;
	else
	{
		assembler->failed = 1;
		return;
	}
	if (operand->symbol != NULL) mod = 2;
	else if (signed16(operand->value) == 0 && rm != 6) mod = 0;
	else if (fits_byte(operand->value)) mod = 1;
	else mod = 2;
	put(assembler, (mod << 6) | (field << 3) | rm);
	if (mod == 1) put(assembler, operand->value);
	else if (mod == 2) put_word(assembler, operand->value, operand->symbol);
}

static void put_immediate(I86Asm* assembler, int wide, const I86Operand* operand)
{
	if (wide)
	{
		put_word(assembler, operand->value, operand->symbol);
		return;
	}
	if (operand->symbol != NULL) assembler->failed = 1;
	put(assembler, operand->value);
}

static int is_direct(const I86Operand* operand)
{
	return operand->kind == I86_OPERAND_MEM && operand->base == I86_NOREG && operand->index == I86_NOREG;
}

void i86_mov(I86Asm* assembler, int width, const I86Operand* destination, const I86Operand* source)
{
	int wide = width != 1;
	if (destination->kind == I86_OPERAND_REG && source->kind == I86_OPERAND_IMM)
	{
		put(assembler, (wide ? 0xb8 : 0xb0) + destination->reg);
		put_immediate(assembler, wide, source);
		return;
	}
	/* The accumulator reaches a direct address in one byte less. */
	if (destination->kind == I86_OPERAND_REG && destination->reg == I86_AX && is_direct(source))
	{
		put(assembler, 0xa0 + wide);
		put_word(assembler, source->value, source->symbol);
		return;
	}
	if (source->kind == I86_OPERAND_REG && source->reg == I86_AX && is_direct(destination))
	{
		put(assembler, 0xa2 + wide);
		put_word(assembler, destination->value, destination->symbol);
		return;
	}
	if (destination->kind == I86_OPERAND_MEM && source->kind == I86_OPERAND_IMM)
	{
		put(assembler, 0xc6 + wide);
		put_modrm(assembler, 0, destination);
		put_immediate(assembler, wide, source);
		return;
	}
	if (source->kind == I86_OPERAND_REG && destination->kind != I86_OPERAND_IMM)
	{
		put(assembler, 0x88 + wide);
		put_modrm(assembler, source->reg, destination);
		return;
	}
	if (destination->kind == I86_OPERAND_REG && source->kind == I86_OPERAND_MEM)
	{
		put(assembler, 0x8a + wide);
		put_modrm(assembler, destination->reg, source);
		return;
	}
	assembler->failed = 1;
}

void i86_alu(I86Asm* assembler, I86Alu operation, int width, const I86Operand* destination, const I86Operand* source)
{
	int wide = width != 1;
	if (source->kind == I86_OPERAND_IMM)
	{
		int small = wide && source->symbol == NULL && fits_byte(source->value);
		if (destination->kind == I86_OPERAND_REG && destination->reg == I86_AX && !small)
		{
			put(assembler, ((int)operation << 3) | 4 | wide);
			put_immediate(assembler, wide, source);
			return;
		}
		if (small)
		{
			put(assembler, 0x83);
			put_modrm(assembler, operation, destination);
			put(assembler, source->value);
			return;
		}
		put(assembler, 0x80 + wide);
		put_modrm(assembler, operation, destination);
		put_immediate(assembler, wide, source);
		return;
	}
	if (source->kind == I86_OPERAND_REG && destination->kind != I86_OPERAND_IMM)
	{
		put(assembler, ((int)operation << 3) | wide);
		put_modrm(assembler, source->reg, destination);
		return;
	}
	if (destination->kind == I86_OPERAND_REG && source->kind == I86_OPERAND_MEM)
	{
		put(assembler, ((int)operation << 3) | 2 | wide);
		put_modrm(assembler, destination->reg, source);
		return;
	}
	assembler->failed = 1;
}

void i86_test(I86Asm* assembler, int width, const I86Operand* destination, const I86Operand* source)
{
	int wide = width != 1;
	if (source->kind == I86_OPERAND_IMM)
	{
		if (destination->kind == I86_OPERAND_REG && destination->reg == I86_AX)
		{
			put(assembler, 0xa8 + wide);
		}
		else
		{
			put(assembler, 0xf6 + wide);
			put_modrm(assembler, 0, destination);
		}
		put_immediate(assembler, wide, source);
		return;
	}
	if (source->kind == I86_OPERAND_REG && destination->kind != I86_OPERAND_IMM)
	{
		put(assembler, 0x84 + wide);
		put_modrm(assembler, source->reg, destination);
		return;
	}
	if (destination->kind == I86_OPERAND_REG && source->kind == I86_OPERAND_MEM)
	{
		put(assembler, 0x84 + wide);
		put_modrm(assembler, destination->reg, source);
		return;
	}
	assembler->failed = 1;
}

void i86_unary(I86Asm* assembler, I86Unary operation, int width, const I86Operand* operand)
{
	put(assembler, 0xf6 + (width != 1));
	put_modrm(assembler, operation, operand);
}

void i86_incdec(I86Asm* assembler, int decrement, int width, const I86Operand* operand)
{
	if (width != 1 && operand->kind == I86_OPERAND_REG)
	{
		put(assembler, (decrement ? 0x48 : 0x40) + operand->reg);
		return;
	}
	put(assembler, 0xfe + (width != 1));
	put_modrm(assembler, decrement ? 1 : 0, operand);
}

void i86_shift(I86Asm* assembler, I86Shift operation, int width, const I86Operand* operand, int count)
{
	int wide = width != 1;
	if (count == 1)
	{
		put(assembler, 0xd0 + wide);
		put_modrm(assembler, operation, operand);
		return;
	}
	if (count == I86_SHIFT_CL)
	{
		put(assembler, 0xd2 + wide);
		put_modrm(assembler, operation, operand);
		return;
	}
	if (assembler->cpu < I86_CPU_386) assembler->failed = 1;
	put(assembler, 0xc0 + wide);
	put_modrm(assembler, operation, operand);
	put(assembler, count);
}

void i86_double_shift(I86Asm* assembler, int right, const I86Operand* destination, int source, int count)
{
	if (assembler->cpu < I86_CPU_386) assembler->failed = 1;
	put(assembler, 0x0f);
	put(assembler, (right ? 0xac : 0xa4) + (count == I86_SHIFT_CL ? 1 : 0));
	put_modrm(assembler, source, destination);
	if (count != I86_SHIFT_CL) put(assembler, count);
}

void i86_lea(I86Asm* assembler, int reg, const I86Operand* memory)
{
	if (memory->kind != I86_OPERAND_MEM) assembler->failed = 1;
	put(assembler, 0x8d);
	put_modrm(assembler, reg, memory);
}

void i86_push(I86Asm* assembler, const I86Operand* operand)
{
	if (operand->kind == I86_OPERAND_REG)
	{
		put(assembler, 0x50 + operand->reg);
		return;
	}
	if (operand->kind == I86_OPERAND_IMM)
	{
		if (assembler->cpu < I86_CPU_386) assembler->failed = 1;
		if (operand->symbol == NULL && fits_byte(operand->value))
		{
			put(assembler, 0x6a);
			put(assembler, operand->value);
			return;
		}
		put(assembler, 0x68);
		put_word(assembler, operand->value, operand->symbol);
		return;
	}
	put(assembler, 0xff);
	put_modrm(assembler, 6, operand);
}

void i86_pop(I86Asm* assembler, const I86Operand* operand)
{
	if (operand->kind == I86_OPERAND_REG)
	{
		put(assembler, 0x58 + operand->reg);
		return;
	}
	put(assembler, 0x8f);
	put_modrm(assembler, 0, operand);
}

void i86_xchg(I86Asm* assembler, int width, int reg, const I86Operand* other)
{
	if (width != 1 && other->kind == I86_OPERAND_REG && (reg == I86_AX || other->reg == I86_AX))
	{
		put(assembler, 0x90 + (reg == I86_AX ? other->reg : reg));
		return;
	}
	put(assembler, 0x86 + (width != 1));
	put_modrm(assembler, reg, other);
}

void i86_mov_from_segment(I86Asm* assembler, int reg, int segment)
{
	I86Operand destination;
	put(assembler, 0x8c);
	put_modrm(assembler, segment, i86_reg(&destination, reg));
}

void i86_mov_to_segment(I86Asm* assembler, int segment, int reg)
{
	I86Operand source;
	if (segment == I86_CS) assembler->failed = 1;
	put(assembler, 0x8e);
	put_modrm(assembler, segment, i86_reg(&source, reg));
}

void i86_extend(I86Asm* assembler, int is_signed, int reg, const I86Operand* source)
{
	if (assembler->cpu < I86_CPU_386) assembler->failed = 1;
	put(assembler, 0x0f);
	put(assembler, is_signed ? 0xbe : 0xb6);
	put_modrm(assembler, reg, source);
}

void i86_set(I86Asm* assembler, I86Condition condition, const I86Operand* destination)
{
	if (assembler->cpu < I86_CPU_386) assembler->failed = 1;
	put(assembler, 0x0f);
	put(assembler, 0x90 + (int)condition);
	put_modrm(assembler, 0, destination);
}

void i86_imul_immediate(I86Asm* assembler, int reg, const I86Operand* source, int value)
{
	if (assembler->cpu < I86_CPU_386) assembler->failed = 1;
	if (fits_byte(value))
	{
		put(assembler, 0x6b);
		put_modrm(assembler, reg, source);
		put(assembler, value);
		return;
	}
	put(assembler, 0x69);
	put_modrm(assembler, reg, source);
	put_word(assembler, value, NULL);
}

void i86_imul_register(I86Asm* assembler, int reg, const I86Operand* source)
{
	if (assembler->cpu < I86_CPU_386) assembler->failed = 1;
	put(assembler, 0x0f);
	put(assembler, 0xaf);
	put_modrm(assembler, reg, source);
}

void i86_interrupt(I86Asm* assembler, int number)
{
	put(assembler, 0xcd);
	put(assembler, number);
}

/* ------------------------------------------------------------- branches */

int i86_label(I86Asm* assembler)
{
	if (assembler->label_count == assembler->label_capacity)
	{
		assembler->label_capacity = assembler->label_capacity != 0 ? assembler->label_capacity * 2 : 16;
		assembler->labels = (int*)xrealloc(assembler->labels, (size_t)assembler->label_capacity * sizeof(int));
	}
	assembler->labels[assembler->label_count] = -1;
	assembler->label_count += 1;
	return assembler->label_count - 1;
}

void i86_bind(I86Asm* assembler, int label)
{
	assembler->labels[label] = assembler->item_count;
	assembler->bound_at = assembler->item_count;
}

static void branch(I86Asm* assembler, int kind, int condition, int label)
{
	I86Item* item = new_item(assembler, kind);
	item->condition = condition;
	item->label = label;
}

void i86_jump(I86Asm* assembler, int label)
{
	branch(assembler, I86_ITEM_JUMP, 0, label);
}

void i86_jump_if(I86Asm* assembler, I86Condition condition, int label)
{
	branch(assembler, I86_ITEM_JCC, (int)condition, label);
}

void i86_short_branch(I86Asm* assembler, int opcode, int label)
{
	branch(assembler, I86_ITEM_SHORT, opcode, label);
}

void i86_call(I86Asm* assembler, const char* symbol)
{
	put(assembler, 0xe8);
	put_fixup(assembler, I86_FIX_REL16, symbol, 0);
	put(assembler, 0);
	put(assembler, 0);
}

void i86_call_indirect(I86Asm* assembler, const I86Operand* target)
{
	put(assembler, 0xff);
	put_modrm(assembler, 2, target);
}

/* ---------------------------------------------------------------- layout */

static int label_position(const I86Asm* assembler, int label, int end)
{
	int item = assembler->labels[label];
	return item < assembler->item_count ? assembler->items[item].position : end;
}

static int place(I86Asm* assembler)
{
	int position = 0;
	int index;
	for (index = 0; index < assembler->item_count; index += 1)
	{
		I86Item* item = &assembler->items[index];
		item->position = position;
		position += item->kind == I86_ITEM_BYTES ? item->end - item->start : item->size;
	}
	return position;
}

static int long_size(const I86Asm* assembler, int kind)
{
	if (kind == I86_ITEM_JUMP) return 3;
	return assembler->cpu >= I86_CPU_386 ? 4 : 5;
}

static void put_out(StrBuf* out, int value)
{
	sb_addch(out, (char)(unsigned char)(value & 0xff));
}

int i86_finish(I86Asm* assembler, StrBuf* out)
{
	int index;
	int end;
	int changed = 1;

	for (index = 0; index < assembler->item_count; index += 1)
	{
		const I86Item* item = &assembler->items[index];
		if (item->kind != I86_ITEM_BYTES && (item->label < 0 || assembler->labels[item->label] < 0)) return 0;
	}

	/* A branch to an unconditional jump goes straight to that jump's target,
	   unless it goes to the instruction after it and so disappears. */
	for (index = 0; index < assembler->item_count; index += 1)
	{
		I86Item* item = &assembler->items[index];
		int steps;
		if (item->kind != I86_ITEM_JUMP && item->kind != I86_ITEM_JCC) continue;
		if (assembler->labels[item->label] == index + 1) continue;
		for (steps = 0; steps < 8; steps += 1)
		{
			int target = assembler->labels[item->label];
			if (target >= assembler->item_count || assembler->items[target].kind != I86_ITEM_JUMP) break;
			if (target == index || assembler->items[target].label == item->label) break;
			item->label = assembler->items[target].label;
		}
	}

	/* A conditional branch over a jump that no branch goes to becomes the
	   opposite branch to where the jump went, and the jump goes. */
	{
		unsigned char* targeted = (unsigned char*)xcalloc((size_t)assembler->item_count + 1, 1);
		for (index = 0; index < assembler->item_count; index += 1)
		{
			const I86Item* item = &assembler->items[index];
			if (item->kind != I86_ITEM_BYTES) targeted[assembler->labels[item->label]] = 1;
		}
		for (index = 0; index + 1 < assembler->item_count; index += 1)
		{
			I86Item* item = &assembler->items[index];
			I86Item* jump = &assembler->items[index + 1];
			if (item->kind != I86_ITEM_JCC || jump->kind != I86_ITEM_JUMP || targeted[index + 1]) continue;
			if (assembler->labels[item->label] != index + 2) continue;
			item->condition ^= 1;
			item->label = jump->label;
			targeted[assembler->labels[item->label]] = 1;
			/* An empty run of bytes takes the jump's place. */
			jump->kind = I86_ITEM_BYTES;
			jump->start = 0;
			jump->end = 0;
		}
		xfree(targeted);
	}

	/* Every branch starts short, or empty when it goes to the instruction after
	   it, and grows only when it cannot reach, so the layout settles. */
	for (index = 0; index < assembler->item_count; index += 1)
	{
		I86Item* item = &assembler->items[index];
		if (item->kind == I86_ITEM_BYTES) continue;
		item->size = item->kind != I86_ITEM_SHORT && assembler->labels[item->label] == index + 1 ? 0 : 2;
	}
	while (changed)
	{
		changed = 0;
		end = place(assembler);
		for (index = 0; index < assembler->item_count; index += 1)
		{
			I86Item* item = &assembler->items[index];
			int displacement;
			if (item->kind == I86_ITEM_BYTES || item->size != 2) continue;
			displacement = label_position(assembler, item->label, end) - (item->position + 2);
			if (displacement >= -128 && displacement <= 127) continue;
			if (item->kind == I86_ITEM_SHORT) return 0;
			item->size = long_size(assembler, item->kind);
			changed = 1;
		}
	}
	end = place(assembler);

	for (index = 0; index < assembler->item_count; index += 1)
	{
		I86Item* item = &assembler->items[index];
		int displacement;
		if (item->kind == I86_ITEM_BYTES)
		{
			sb_addn(out, assembler->bytes.data + item->start, (size_t)(item->end - item->start));
			continue;
		}
		if (item->size == 0) continue;
		displacement = label_position(assembler, item->label, end) - (item->position + item->size);
		if (item->size == 2)
		{
			put_out(out, item->kind == I86_ITEM_JUMP  ? 0xeb
			             : item->kind == I86_ITEM_JCC ? 0x70 + item->condition
			                                          : item->condition);
			put_out(out, displacement);
			continue;
		}
		if (item->kind == I86_ITEM_JUMP)
		{
			put_out(out, 0xe9);
		}
		else if (item->size == 4)
		{
			put_out(out, 0x0f);
			put_out(out, 0x80 + item->condition);
		}
		else
		{
			/* The 8086 jumps over a near jump on the opposite condition. */
			put_out(out, 0x70 + (item->condition ^ 1));
			put_out(out, 3);
			put_out(out, 0xe9);
		}
		put_out(out, displacement);
		put_out(out, displacement >> 8);
	}

	for (index = 0; index < assembler->fixup_count; index += 1)
	{
		I86Item* item = &assembler->items[assembler->fixup_items[index]];
		assembler->fixups[index].offset = item->position + (assembler->fixups[index].offset - item->start);
	}
	return !assembler->failed;
}

int i86_label_offset(const I86Asm* assembler, int label)
{
	int end = 0;
	if (assembler->item_count > 0)
	{
		const I86Item* last = &assembler->items[assembler->item_count - 1];
		end = last->position + (last->kind == I86_ITEM_BYTES ? last->end - last->start : last->size);
	}
	return label_position(assembler, label, end);
}
