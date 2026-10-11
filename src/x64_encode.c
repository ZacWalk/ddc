#include "x64_encode.h"

static void byte(X64Encoder* encoder, int value)
{
	if (!encoder->failed) sb_addch(encoder->bytes, (char)(unsigned char)value);
}

static void integer(X64Encoder* encoder, unsigned long long value, int size)
{
	int index;
	for (index = 0; index < size; index += 1)
	{
		byte(encoder, (int)(value & 255));
		value >>= 8;
	}
}

static int valid(X64Encoder* encoder, int size, int reg)
{
	if ((size != 1 && size != 2 && size != 4 && size != 8) || reg < 0 || reg > 15)
	{
		encoder->failed = 1;
	}
	return !encoder->failed;
}

static void prefixed_rex(X64Encoder* encoder, int mandatory, int wide, int reg, int index, int base, int byte_reg)
{
	int rex = 0x40 | (wide ? 8 : 0);
	if (mandatory) byte(encoder, mandatory);
	if (reg >= 8) rex |= 4;
	if (index >= 8) rex |= 2;
	if (base >= 8) rex |= 1;
	if (rex != 0x40 || byte_reg) byte(encoder, rex);
}

static void prefix(X64Encoder* encoder, int size, int reg, int index, int base, int byte_reg)
{
	prefixed_rex(encoder, size == 2 ? 0x66 : 0, size == 8, reg, index, base, byte_reg);
}

static void rr(X64Encoder* encoder, int opcode, int size, int reg, int rm)
{
	if (!valid(encoder, size, reg) || !valid(encoder, size, rm)) return;
	prefix(encoder, size, reg, -1, rm, size == 1 && (reg >= 4 || rm >= 4));
	if (opcode > 255) byte(encoder, opcode >> 8);
	byte(encoder, opcode & 255);
	byte(encoder, 0xc0 | ((reg & 7) << 3) | (rm & 7));
}

static int memory_valid(X64Encoder* encoder, X64Memory operand)
{
	if (operand.base < -2 || operand.base > 15 || operand.index < -1 || operand.index > 15 || operand.index == 4 ||
	    (operand.base == -2 && operand.index != -1) ||
	    (operand.scale != 1 && operand.scale != 2 && operand.scale != 4 && operand.scale != 8))
	{
		encoder->failed = 1;
	}
	return !encoder->failed;
}

/* A memory operand's ModRM, SIB and displacement. An 8-bit displacement counts
   `unit` bytes: 1, or the operand's size under EVEX. */
static void memory_operand(X64Encoder* encoder, int reg, X64Memory operand, int unit)
{
	int scale;
	int mode;
	int sib;
	scale = operand.scale == 8 ? 3 : operand.scale == 4 ? 2 : operand.scale == 2 ? 1 : 0;
	if (operand.base == -2)
	{
		byte(encoder, ((reg & 7) << 3) | 5);
		integer(encoder, (unsigned int)operand.displacement, 4);
		return;
	}
	mode = operand.displacement == 0 && operand.base >= 0 && (operand.base & 7) != 5 ? 0
	       : operand.displacement % unit == 0 && operand.displacement / unit >= -128 &&
	               operand.displacement / unit <= 127
	           ? 1
	           : 2;
	if (operand.base == -1) mode = 0;
	sib = operand.index >= 0 || operand.base == -1 || (operand.base & 7) == 4;
	byte(encoder, (mode << 6) | ((reg & 7) << 3) | (sib ? 4 : operand.base & 7));
	if (sib)
	{
		byte(encoder, (scale << 6) | ((operand.index < 0 ? 4 : operand.index & 7) << 3) |
		                  (operand.base < 0 ? 5 : operand.base & 7));
	}
	if (mode == 1) integer(encoder, (unsigned int)(operand.displacement / unit), 1);
	if (mode == 2 || operand.base == -1) integer(encoder, (unsigned int)operand.displacement, 4);
}

static void memory_address(X64Encoder* encoder, int reg, X64Memory operand)
{
	memory_operand(encoder, reg, operand, 1);
}

static void memory(X64Encoder* encoder, int opcode, int size, int reg, X64Memory operand)
{
	if (!valid(encoder, size, reg) || !memory_valid(encoder, operand)) return;
	prefix(encoder, size, reg, operand.index, operand.base, size == 1 && reg >= 4);
	byte(encoder, opcode);
	memory_address(encoder, reg, operand);
}

void xe_init(X64Encoder* encoder, StrBuf* bytes)
{
	encoder->bytes = bytes;
	encoder->failed = 0;
}

void xe_mov(X64Encoder* encoder, int size, int destination, int source)
{
	rr(encoder, size == 1 ? 0x88 : 0x89, size, source, destination);
}

void xe_immediate(X64Encoder* encoder, int size, int destination, unsigned long long value)
{
	if (!valid(encoder, size, destination)) return;
	prefix(encoder, size, 0, -1, destination, size == 1 && destination >= 4);
	byte(encoder, (size == 1 ? 0xb0 : 0xb8) + (destination & 7));
	integer(encoder, value, size);
}

void xe_load(X64Encoder* encoder, int size, int destination, X64Memory operand)
{
	memory(encoder, size == 1 ? 0x8a : 0x8b, size, destination, operand);
}

void xe_store(X64Encoder* encoder, int size, X64Memory operand, int source)
{
	memory(encoder, size == 1 ? 0x88 : 0x89, size, source, operand);
}

void xe_lea(X64Encoder* encoder, int destination, X64Memory operand)
{
	memory(encoder, 0x8d, 8, destination, operand);
}

void xe_lea32(X64Encoder* encoder, int destination, X64Memory operand)
{
	memory(encoder, 0x8d, 4, destination, operand);
}

static int scalar_valid(X64Encoder* encoder, int size, int reg)
{
	if (size != 4 && size != 8) encoder->failed = 1;
	return valid(encoder, 4, reg);
}

static void sse_rr(X64Encoder* encoder, int mandatory, int wide, int opcode, int reg, int rm)
{
	if (!valid(encoder, 4, reg) || !valid(encoder, 4, rm)) return;
	prefixed_rex(encoder, mandatory, wide, reg, -1, rm, 0);
	byte(encoder, 0x0f);
	byte(encoder, opcode);
	byte(encoder, 0xc0 | ((reg & 7) << 3) | (rm & 7));
}

static void sse_memory(X64Encoder* encoder, int opcode, int size, int reg, X64Memory operand)
{
	if (size != 4 && size != 8 && size != 16) encoder->failed = 1;
	if (!valid(encoder, 4, reg) || !memory_valid(encoder, operand)) return;
	prefixed_rex(encoder, size == 4 ? 0xf3 : size == 8 ? 0xf2 : 0, 0, reg, operand.index, operand.base, 0);
	byte(encoder, 0x0f);
	byte(encoder, opcode);
	memory_address(encoder, reg, operand);
}

void xe_sse_move(X64Encoder* encoder, int destination, int source)
{
	sse_rr(encoder, 0, 0, 0x28, destination, source);
}

void xe_sse_movdqa(X64Encoder* encoder, int destination, int source)
{
	sse_rr(encoder, 0x66, 0, 0x6f, destination, source);
}

void xe_sse_load(X64Encoder* encoder, int size, int destination, X64Memory operand)
{
	sse_memory(encoder, 0x10, size, destination, operand);
}

void xe_sse_store(X64Encoder* encoder, int size, X64Memory operand, int source)
{
	sse_memory(encoder, 0x11, size, source, operand);
}

static void sse_prefixed_memory(X64Encoder* encoder, int mandatory, int opcode, int reg, X64Memory operand)
{
	if (!valid(encoder, 4, reg) || !memory_valid(encoder, operand)) return;
	prefixed_rex(encoder, mandatory, 0, reg, operand.index, operand.base, 0);
	byte(encoder, 0x0f);
	byte(encoder, opcode);
	memory_address(encoder, reg, operand);
}

void xe_sse_movdqu_load(X64Encoder* encoder, int destination, X64Memory operand)
{
	sse_prefixed_memory(encoder, 0xf3, 0x6f, destination, operand);
}

void xe_sse_movdqu_store(X64Encoder* encoder, X64Memory operand, int source)
{
	sse_prefixed_memory(encoder, 0xf3, 0x7f, source, operand);
}

void xe_sse_binary(X64Encoder* encoder, int operation, int size, int destination, int source)
{
	int mandatory;
	if (operation != XE_FADD && operation != XE_FSUB && operation != XE_FMUL && operation != XE_FDIV &&
	    operation != XE_FXOR)
		encoder->failed = 1;
	if (!scalar_valid(encoder, size, destination)) return;
	mandatory = operation == XE_FXOR ? (size == 8 ? 0x66 : 0) : (size == 8 ? 0xf2 : 0xf3);
	sse_rr(encoder, mandatory, 0, operation, destination, source);
}

void xe_sse_binary_memory(X64Encoder* encoder, int operation, int size, int destination, X64Memory operand)
{
	if (operation != XE_FADD && operation != XE_FSUB && operation != XE_FMUL && operation != XE_FDIV)
		encoder->failed = 1;
	if (!scalar_valid(encoder, size, destination)) return;
	sse_prefixed_memory(encoder, size == 8 ? 0xf2 : 0xf3, operation, destination, operand);
}

void xe_sse_packed_int(X64Encoder* encoder, int operation, int destination, int source)
{
	sse_rr(encoder, 0x66, 0, operation, destination, source);
}

void xe_sse_packed_int_memory(X64Encoder* encoder, int operation, int destination, X64Memory operand)
{
	sse_prefixed_memory(encoder, 0x66, operation, destination, operand);
}

void xe_sse_pshufd(X64Encoder* encoder, int destination, int source, int mask)
{
	if (mask < 0 || mask > 255) encoder->failed = 1;
	sse_rr(encoder, 0x66, 0, 0x70, destination, source);
	byte(encoder, mask);
}

void xe_sse_pshift_imm(X64Encoder* encoder, int shift, int reg, int count)
{
	int opcode;
	int digit;
	if (count < 0 || count > 255) encoder->failed = 1;
	switch (shift)
	{
	case XE_PSLLD:
		opcode = 0x72;
		digit = 6;
		break;
	case XE_PSRLD:
		opcode = 0x72;
		digit = 2;
		break;
	case XE_PSRAD:
		opcode = 0x72;
		digit = 4;
		break;
	case XE_PSLLQ:
		opcode = 0x73;
		digit = 6;
		break;
	case XE_PSRLQ:
		opcode = 0x73;
		digit = 2;
		break;
	case XE_PSRLDQ:
		opcode = 0x73;
		digit = 3;
		break;
	default: encoder->failed = 1; return;
	}
	if (!valid(encoder, 4, reg)) return;
	prefixed_rex(encoder, 0x66, 0, 0, -1, reg, 0);
	byte(encoder, 0x0f);
	byte(encoder, opcode);
	byte(encoder, 0xc0 | (digit << 3) | (reg & 7));
	byte(encoder, count);
}

void xe_sse_packed_fp(X64Encoder* encoder, int operation, int is_double, int destination, int source)
{
	if (operation != XE_FADD && operation != XE_FSUB && operation != XE_FMUL && operation != XE_FDIV &&
	    operation != XE_UNPCKLPD)
		encoder->failed = 1;
	sse_rr(encoder, is_double ? 0x66 : 0, 0, operation, destination, source);
}

void xe_sse_packed_fp_memory(X64Encoder* encoder, int operation, int is_double, int destination, X64Memory operand)
{
	if (operation != XE_FADD && operation != XE_FSUB && operation != XE_FMUL && operation != XE_FDIV)
		encoder->failed = 1;
	sse_prefixed_memory(encoder, is_double ? 0x66 : 0, operation, destination, operand);
}

void xe_sse_shufps(X64Encoder* encoder, int destination, int source, int mask)
{
	if (mask < 0 || mask > 255) encoder->failed = 1;
	sse_rr(encoder, 0, 0, 0xc6, destination, source);
	byte(encoder, mask);
}

void xe_sse_compare(X64Encoder* encoder, int size, int left, int right)
{
	if (!scalar_valid(encoder, size, left)) return;
	sse_rr(encoder, size == 8 ? 0x66 : 0, 0, 0x2e, left, right);
}

void xe_sse_convert(X64Encoder* encoder, int result_size, int source_size, int destination, int source)
{
	if (result_size == source_size) encoder->failed = 1;
	if (!scalar_valid(encoder, result_size, destination) || !scalar_valid(encoder, source_size, source)) return;
	sse_rr(encoder, source_size == 8 ? 0xf2 : 0xf3, 0, 0x5a, destination, source);
}

void xe_int_to_float(X64Encoder* encoder, int float_size, int int_size, int destination, int source)
{
	if (!scalar_valid(encoder, float_size, destination) || !scalar_valid(encoder, int_size, source)) return;
	sse_rr(encoder, float_size == 8 ? 0xf2 : 0xf3, int_size == 8, 0x2a, destination, source);
}

void xe_float_to_int(X64Encoder* encoder, int int_size, int float_size, int destination, int source)
{
	if (!scalar_valid(encoder, int_size, destination) || !scalar_valid(encoder, float_size, source)) return;
	sse_rr(encoder, float_size == 8 ? 0xf2 : 0xf3, int_size == 8, 0x2c, destination, source);
}

void xe_gpr_to_xmm(X64Encoder* encoder, int size, int destination, int source)
{
	if (!scalar_valid(encoder, size, destination)) return;
	sse_rr(encoder, 0x66, size == 8, 0x6e, destination, source);
}

void xe_xmm_to_gpr(X64Encoder* encoder, int size, int destination, int source)
{
	if (!scalar_valid(encoder, size, destination)) return;
	sse_rr(encoder, 0x66, size == 8, 0x7e, source, destination);
}

static int alu_valid(X64Encoder* encoder, int operation)
{
	if (operation != XE_ADD && operation != XE_OR && operation != XE_AND && operation != XE_SUB &&
	    operation != XE_XOR && operation != XE_CMP)
		encoder->failed = 1;
	return !encoder->failed;
}

void xe_alu(X64Encoder* encoder, int operation, int size, int destination, int source)
{
	if (!alu_valid(encoder, operation)) return;
	rr(encoder, operation * 8 + (size == 1 ? 0 : 1), size, source, destination);
}

void xe_alu_memory(X64Encoder* encoder, int operation, int size, int destination, X64Memory operand)
{
	if (!alu_valid(encoder, operation)) return;
	memory(encoder, operation * 8 + (size == 1 ? 2 : 3), size, destination, operand);
}

void xe_alu_immediate(X64Encoder* encoder, int operation, int size, int destination, int value)
{
	int small = value >= -128 && value <= 127;
	if (!alu_valid(encoder, operation) || !valid(encoder, size, destination)) return;
	prefix(encoder, size, 0, -1, destination, size == 1 && destination >= 4);
	byte(encoder, size == 1 ? 0x80 : small ? 0x83 : 0x81);
	byte(encoder, 0xc0 | (operation << 3) | (destination & 7));
	integer(encoder, (unsigned int)value, size == 1 || small ? 1 : size == 2 ? 2 : 4);
}

void xe_multiply(X64Encoder* encoder, int size, int destination, int source)
{
	if (size == 1) encoder->failed = 1;
	rr(encoder, 0x0faf, size, destination, source);
}

void xe_multiply_memory(X64Encoder* encoder, int size, int destination, X64Memory operand)
{
	if (size == 1) encoder->failed = 1;
	if (!valid(encoder, size, destination) || !memory_valid(encoder, operand)) return;
	prefix(encoder, size, destination, operand.index, operand.base, 0);
	byte(encoder, 0x0f);
	byte(encoder, 0xaf);
	memory_address(encoder, destination, operand);
}

void xe_imul_immediate(X64Encoder* encoder, int size, int destination, int source, int value)
{
	int small = value >= -128 && value <= 127;
	if (size == 1) encoder->failed = 1;
	if (!valid(encoder, size, destination) || !valid(encoder, size, source)) return;
	prefix(encoder, size, destination, -1, source, 0);
	byte(encoder, small ? 0x6b : 0x69);
	byte(encoder, 0xc0 | ((destination & 7) << 3) | (source & 7));
	integer(encoder, (unsigned int)value, small ? 1 : size == 2 ? 2 : 4);
}

void xe_cmov(X64Encoder* encoder, int condition, int size, int destination, int source)
{
	if (condition < 0 || condition > 15 || size == 1) encoder->failed = 1;
	rr(encoder, 0x0f40 + condition, size, destination, source);
}

void xe_unary(X64Encoder* encoder, int negate, int size, int reg)
{
	if (!valid(encoder, size, reg)) return;
	prefix(encoder, size, 0, -1, reg, size == 1 && reg >= 4);
	byte(encoder, size == 1 ? 0xf6 : 0xf7);
	byte(encoder, 0xc0 | ((negate ? 3 : 2) << 3) | (reg & 7));
}

static int shift_valid(X64Encoder* encoder, int operation, int size, int reg)
{
	if (operation != XE_ROL && operation != XE_SHL && operation != XE_SHR && operation != XE_SAR) encoder->failed = 1;
	return valid(encoder, size, reg);
}

void xe_shift(X64Encoder* encoder, int operation, int size, int reg, int count)
{
	if (count < 0 || count > 255) encoder->failed = 1;
	if (!shift_valid(encoder, operation, size, reg)) return;
	prefix(encoder, size, 0, -1, reg, size == 1 && reg >= 4);
	byte(encoder, size == 1 ? 0xc0 : 0xc1);
	byte(encoder, 0xc0 | (operation << 3) | (reg & 7));
	byte(encoder, count);
}

void xe_shift_cl(X64Encoder* encoder, int operation, int size, int reg)
{
	if (!shift_valid(encoder, operation, size, reg)) return;
	prefix(encoder, size, 0, -1, reg, size == 1 && reg >= 4);
	byte(encoder, size == 1 ? 0xd2 : 0xd3);
	byte(encoder, 0xc0 | (operation << 3) | (reg & 7));
}

void xe_sign_extend_dividend(X64Encoder* encoder, int size)
{
	if (size != 4 && size != 8) encoder->failed = 1;
	if (size == 8) byte(encoder, 0x48);
	byte(encoder, 0x99);
}

void xe_divide(X64Encoder* encoder, int sign, int size, int divisor)
{
	if (size != 4 && size != 8) encoder->failed = 1;
	if (!valid(encoder, size, divisor)) return;
	prefix(encoder, size, 0, -1, divisor, 0);
	byte(encoder, 0xf7);
	byte(encoder, (sign ? 0xf8 : 0xf0) | (divisor & 7));
}

void xe_extend(X64Encoder* encoder, int sign, int source_size, int result_size, int destination, int source)
{
	if (!valid(encoder, source_size, source) || !valid(encoder, result_size, destination)) return;
	if (source_size >= result_size)
	{
		encoder->failed = 1;
		return;
	}
	if (source_size == 4)
	{
		if (sign) rr(encoder, 0x63, 8, destination, source);
		else xe_mov(encoder, 4, destination, source);
		return;
	}
	/* REX is mandatory for spl/bpl/sil/dil even when the result is wider. */
	prefix(encoder, result_size, destination, -1, source, source_size == 1 && source >= 4);
	byte(encoder, 0x0f);
	byte(encoder, (sign ? 0xbe : 0xb6) + (source_size == 2 ? 1 : 0));
	byte(encoder, 0xc0 | ((destination & 7) << 3) | (source & 7));
}

void xe_extend_memory(X64Encoder* encoder, int sign, int source_size, int result_size, int destination,
                      X64Memory operand)
{
	if (!valid(encoder, result_size, destination) || !memory_valid(encoder, operand)) return;
	if (source_size >= result_size || (source_size != 1 && source_size != 2 && source_size != 4))
	{
		encoder->failed = 1;
		return;
	}
	if (source_size == 4)
	{
		if (sign) memory(encoder, 0x63, 8, destination, operand);
		else xe_load(encoder, 4, destination, operand);
		return;
	}
	prefix(encoder, result_size, destination, operand.index, operand.base, 0);
	byte(encoder, 0x0f);
	byte(encoder, (sign ? 0xbe : 0xb6) + (source_size == 2 ? 1 : 0));
	memory_address(encoder, destination, operand);
}

void xe_push(X64Encoder* encoder, int reg)
{
	if (!valid(encoder, 8, reg)) return;
	if (reg >= 8) byte(encoder, 0x41);
	byte(encoder, 0x50 + (reg & 7));
}

void xe_pop(X64Encoder* encoder, int reg)
{
	if (!valid(encoder, 8, reg)) return;
	if (reg >= 8) byte(encoder, 0x41);
	byte(encoder, 0x58 + (reg & 7));
}

void xe_return(X64Encoder* encoder)
{
	byte(encoder, 0xc3);
}

static int condition_valid(X64Encoder* encoder, int condition)
{
	if (condition < 0 || condition > 15) encoder->failed = 1;
	return !encoder->failed;
}

void xe_set_condition(X64Encoder* encoder, int condition, int destination)
{
	if (!condition_valid(encoder, condition)) return;
	rr(encoder, 0x0f90 + condition, 1, 0, destination);
}

void xe_jump(X64Encoder* encoder, int displacement)
{
	byte(encoder, 0xe9);
	integer(encoder, (unsigned int)displacement, 4);
}

void xe_jump_condition(X64Encoder* encoder, int condition, int displacement)
{
	if (!condition_valid(encoder, condition)) return;
	byte(encoder, 0x0f);
	byte(encoder, 0x80 + condition);
	integer(encoder, (unsigned int)displacement, 4);
}

void xe_patch_rel32(X64Encoder* encoder, size_t offset, size_t target)
{
	size_t next;
	size_t distance;
	unsigned int displacement;
	int index;
	if (encoder->failed) return;
	if (offset > encoder->bytes->count || encoder->bytes->count - offset < 4 || target > encoder->bytes->count)
	{
		encoder->failed = 1;
		return;
	}
	next = offset + 4;
	distance = target >= next ? target - next : next - target;
	if (distance > (target >= next ? 0x7fffffffULL : 0x80000000ULL))
	{
		encoder->failed = 1;
		return;
	}
	displacement = target >= next ? (unsigned int)distance : 0u - (unsigned int)distance;
	for (index = 0; index < 4; index += 1)
	{
		encoder->bytes->data[offset + (size_t)index] = (char)(unsigned char)(displacement & 255);
		displacement >>= 8;
	}
}

void xe_call_relative(X64Encoder* encoder, int displacement)
{
	byte(encoder, 0xe8);
	integer(encoder, (unsigned int)displacement, 4);
}

void xe_call_register(X64Encoder* encoder, int reg)
{
	if (!valid(encoder, 8, reg)) return;
	if (reg >= 8) byte(encoder, 0x41);
	byte(encoder, 0xff);
	byte(encoder, 0xd0 | (reg & 7));
}

void xe_trap(X64Encoder* encoder)
{
	byte(encoder, 0xcc);
}

void xe_copy_bytes(X64Encoder* encoder)
{
	byte(encoder, 0xf3);
	byte(encoder, 0xa4);
}

void xe_fill_bytes(X64Encoder* encoder)
{
	byte(encoder, 0xf3);
	byte(encoder, 0xaa);
}

/* ------------------------------------------------- VEX, EVEX and the rest */

static int mandatory_code(int prefix_byte)
{
	return prefix_byte == 0x66 ? 1 : prefix_byte == 0xf3 ? 2 : prefix_byte == 0xf2 ? 3 : 0;
}

/* The VEX prefix, or for 64-byte vectors the EVEX one, and the opcode. `first`
   is the operand in the prefix, or -1; `index` and `base` extend ModRM. */
static void vector_prefix(X64Encoder* encoder, X64VectorOp op, int size, int reg, int first, int index, int base)
{
	int not_r = reg < 8;
	int not_x = index < 8;
	int not_b = base < 8;
	int last = (first < 0 ? 15 : ~first & 15) << 3 | mandatory_code(op.prefix);
	if (size == 64)
	{
		byte(encoder, 0x62);
		byte(encoder, not_r << 7 | not_x << 6 | not_b << 5 | 0x10 | op.map);
		byte(encoder, (op.wide ? 0x80 : 0) | last | 4);
		byte(encoder, 0x48);
	}
	else if (not_x && not_b && !op.wide && op.map == 1)
	{
		byte(encoder, 0xc5);
		byte(encoder, not_r << 7 | last | (size == 32 ? 4 : 0));
	}
	else
	{
		byte(encoder, 0xc4);
		byte(encoder, not_r << 7 | not_x << 6 | not_b << 5 | op.map);
		byte(encoder, (op.wide ? 0x80 : 0) | last | (size == 32 ? 4 : 0));
	}
	byte(encoder, op.opcode);
}

static int vector_valid(X64Encoder* encoder, X64VectorOp op, int size, int first)
{
	if ((size != 16 && size != 32 && size != 64) || op.map < 1 || op.map > 3 || first < -1 || first > 15)
		encoder->failed = 1;
	return !encoder->failed;
}

void xe_vector(X64Encoder* encoder, X64VectorOp op, int size, int reg, int first, int rm)
{
	if (!vector_valid(encoder, op, size, first) || !valid(encoder, 4, reg) || !valid(encoder, 4, rm)) return;
	vector_prefix(encoder, op, size, reg, first, -1, rm);
	byte(encoder, 0xc0 | ((reg & 7) << 3) | (rm & 7));
}

void xe_vector_memory(X64Encoder* encoder, X64VectorOp op, int size, int reg, int first, X64Memory operand)
{
	if (!vector_valid(encoder, op, size, first) || !valid(encoder, 4, reg) || !memory_valid(encoder, operand)) return;
	vector_prefix(encoder, op, size, reg, first, operand.index, operand.base);
	memory_operand(encoder, reg, operand, size == 64 ? 64 : 1);
}

void xe_sse_vector(X64Encoder* encoder, X64VectorOp op, int reg, int rm)
{
	if (!vector_valid(encoder, op, 16, -1) || !valid(encoder, 4, reg) || !valid(encoder, 4, rm)) return;
	prefixed_rex(encoder, op.prefix, 0, reg, -1, rm, 0);
	byte(encoder, 0x0f);
	if (op.map != 1) byte(encoder, op.map == 2 ? 0x38 : 0x3a);
	byte(encoder, op.opcode);
	byte(encoder, 0xc0 | ((reg & 7) << 3) | (rm & 7));
}

void xe_byte_immediate(X64Encoder* encoder, int value)
{
	if (value < 0 || value > 255) encoder->failed = 1;
	byte(encoder, value);
}

/* vmovdqa and vmovdqu, with the 64-bit element names EVEX requires. */
static X64VectorOp vector_move(int size, int opcode, int aligned)
{
	X64VectorOp op;
	op.prefix = aligned ? 0x66 : 0xf3;
	op.map = 1;
	op.wide = (unsigned char)(size == 64);
	op.opcode = (unsigned char)opcode;
	return op;
}

void xe_vector_move(X64Encoder* encoder, int size, int destination, int source)
{
	xe_vector(encoder, vector_move(size, 0x6f, 1), size, destination, -1, source);
}

void xe_vector_load(X64Encoder* encoder, int size, int destination, X64Memory operand)
{
	xe_vector_memory(encoder, vector_move(size, 0x6f, 0), size, destination, -1, operand);
}

void xe_vector_store(X64Encoder* encoder, int size, X64Memory operand, int source)
{
	xe_vector_memory(encoder, vector_move(size, 0x7f, 0), size, source, -1, operand);
}

void xe_vzeroupper(X64Encoder* encoder)
{
	byte(encoder, 0xc5);
	byte(encoder, 0xf8);
	byte(encoder, 0x77);
}

void xe_crc32(X64Encoder* encoder, int size, int destination, int source)
{
	if (size == 2) encoder->failed = 1;
	if (!valid(encoder, size, destination) || !valid(encoder, size, source)) return;
	prefixed_rex(encoder, 0xf2, size == 8, destination, -1, source, size == 1 && source >= 4);
	byte(encoder, 0x0f);
	byte(encoder, 0x38);
	byte(encoder, size == 1 ? 0xf0 : 0xf1);
	byte(encoder, 0xc0 | ((destination & 7) << 3) | (source & 7));
}

void xe_cpuid(X64Encoder* encoder)
{
	byte(encoder, 0x0f);
	byte(encoder, 0xa2);
}

void xe_xgetbv(X64Encoder* encoder)
{
	byte(encoder, 0x0f);
	byte(encoder, 0x01);
	byte(encoder, 0xd0);
}

void xe_exchange(X64Encoder* encoder, int size, int address, int reg)
{
	X64Memory operand;
	operand.base = address;
	operand.index = -1;
	operand.scale = 1;
	operand.displacement = 0;
	memory(encoder, 0x87, size, reg, operand);
}

static void locked(X64Encoder* encoder, int opcode, int size, int address, int reg)
{
	X64Memory operand;
	if ((size != 4 && size != 8) || address < 0) encoder->failed = 1;
	if (!valid(encoder, size, reg) || !valid(encoder, 8, address)) return;
	operand.base = address;
	operand.index = -1;
	operand.scale = 1;
	operand.displacement = 0;
	byte(encoder, 0xf0);
	prefix(encoder, size, reg, -1, address, 0);
	byte(encoder, 0x0f);
	byte(encoder, opcode);
	memory_address(encoder, reg, operand);
}

void xe_locked_compare_exchange(X64Encoder* encoder, int size, int address, int reg)
{
	locked(encoder, 0xb1, size, address, reg);
}

void xe_locked_exchange_add(X64Encoder* encoder, int size, int address, int reg)
{
	locked(encoder, 0xc1, size, address, reg);
}
