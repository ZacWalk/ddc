#ifndef DDC_X64_ENCODE_H
#define DDC_X64_ENCODE_H

#include "util.h"

typedef struct
{
	StrBuf* bytes;
	int failed;
} X64Encoder;

typedef struct
{
	int base;  /* -1: no base, -2: RIP relative */
	int index; /* -1: no index */
	int scale;
	int displacement;
} X64Memory;

enum
{
	XE_ADD = 0,
	XE_OR = 1,
	XE_AND = 4,
	XE_SUB = 5,
	XE_XOR = 6,
	XE_CMP = 7,
	XE_ROL = 0,
	XE_SHL = 4,
	XE_SHR = 5,
	XE_SAR = 7
};

enum
{
	XE_BELOW = 2,
	XE_EQUAL = 4,
	XE_NOT_EQUAL = 5,
	XE_BELOW_EQUAL = 6,
	XE_PARITY = 10,
	XE_NOT_PARITY = 11,
	XE_LESS = 12,
	XE_LESS_EQUAL = 14
};

enum
{
	XE_FADD = 0x58,
	XE_FSUB = 0x5c,
	XE_FMUL = 0x59,
	XE_FDIV = 0x5e,
	XE_FXOR = 0x57
};

enum
{
	XE_PADDD = 0xfe,
	XE_PSUBD = 0xfa,
	XE_PADDQ = 0xd4,
	XE_PSUBQ = 0xfb,
	XE_PMULUDQ = 0xf4,
	XE_PAND = 0xdb,
	XE_PANDN = 0xdf,
	XE_POR = 0xeb,
	XE_PXOR = 0xef,
	XE_PCMPGTD = 0x66,
	XE_PUNPCKLDQ = 0x62,
	XE_PUNPCKLQDQ = 0x6c,
	XE_UNPCKLPD = 0x14
};

enum
{
	XE_PSLLD = 0,
	XE_PSRLD = 1,
	XE_PSRAD = 2,
	XE_PSLLQ = 3,
	XE_PSRLQ = 4,
	XE_PSRLDQ = 5
};

/* An instruction on vectors: its mandatory prefix (0, 0x66, 0xf3 or 0xf2), its
   opcode map (1 for 0f, 2 for 0f38, 3 for 0f3a), its W bit and its opcode. */
typedef struct
{
	unsigned char prefix;
	unsigned char map;
	unsigned char wide;
	unsigned char opcode;
} X64VectorOp;

void xe_init(X64Encoder* encoder, StrBuf* bytes);
void xe_mov(X64Encoder* encoder, int size, int destination, int source);
void xe_immediate(X64Encoder* encoder, int size, int destination, unsigned long long value);
void xe_load(X64Encoder* encoder, int size, int destination, X64Memory memory);
void xe_store(X64Encoder* encoder, int size, X64Memory memory, int source);
void xe_lea(X64Encoder* encoder, int destination, X64Memory memory);
void xe_lea32(X64Encoder* encoder, int destination, X64Memory memory);
/* XMM and GPR indices are both 0..15. Sizes are bytes, not register indices. */
void xe_sse_move(X64Encoder* encoder, int destination, int source);
void xe_sse_movdqa(X64Encoder* encoder, int destination, int source);
/* Loads/stores accept 4, 8 or 16 bytes; move always copies all 128 bits. */
void xe_sse_load(X64Encoder* encoder, int size, int destination, X64Memory memory);
void xe_sse_store(X64Encoder* encoder, int size, X64Memory memory, int source);
void xe_sse_movdqu_load(X64Encoder* encoder, int destination, X64Memory memory);
void xe_sse_movdqu_store(X64Encoder* encoder, X64Memory memory, int source);
/* Scalar sizes are 4 or 8; XE_FXOR instead selects packed xorps/xorpd. */
void xe_sse_binary(X64Encoder* encoder, int operation, int size, int destination, int source);
void xe_sse_binary_memory(X64Encoder* encoder, int operation, int size, int destination, X64Memory memory);
void xe_sse_packed_int(X64Encoder* encoder, int operation, int destination, int source);
void xe_sse_packed_int_memory(X64Encoder* encoder, int operation, int destination, X64Memory memory);
void xe_sse_pshufd(X64Encoder* encoder, int destination, int source, int mask);
void xe_sse_pshift_imm(X64Encoder* encoder, int shift, int reg, int count);
void xe_sse_packed_fp(X64Encoder* encoder, int operation, int is_double, int destination, int source);
void xe_sse_packed_fp_memory(X64Encoder* encoder, int operation, int is_double, int destination, X64Memory memory);
void xe_sse_shufps(X64Encoder* encoder, int destination, int source, int mask);
void xe_sse_compare(X64Encoder* encoder, int size, int left, int right);
/* Only 4-to-8 and 8-to-4 floating-point conversions are supported. */
void xe_sse_convert(X64Encoder* encoder, int result_size, int source_size, int destination, int source);
/* Integer conversions are signed, with 4- or 8-byte integer/float widths.
   Float-to-integer conversion truncates toward zero. */
void xe_int_to_float(X64Encoder* encoder, int float_size, int int_size, int destination, int source);
void xe_float_to_int(X64Encoder* encoder, int int_size, int float_size, int destination, int source);
/* Bitwise transfers use movd/movq, with sizes 4 or 8. */
void xe_gpr_to_xmm(X64Encoder* encoder, int size, int destination, int source);
void xe_xmm_to_gpr(X64Encoder* encoder, int size, int destination, int source);
void xe_alu(X64Encoder* encoder, int operation, int size, int destination, int source);
void xe_alu_memory(X64Encoder* encoder, int operation, int size, int destination, X64Memory memory);
void xe_alu_immediate(X64Encoder* encoder, int operation, int size, int destination, int value);
void xe_multiply(X64Encoder* encoder, int size, int destination, int source);
void xe_multiply_memory(X64Encoder* encoder, int size, int destination, X64Memory memory);
void xe_imul_immediate(X64Encoder* encoder, int size, int destination, int source, int value);
void xe_cmov(X64Encoder* encoder, int condition, int size, int destination, int source);
void xe_unary(X64Encoder* encoder, int negate, int size, int reg);
void xe_shift(X64Encoder* encoder, int operation, int size, int reg, int count);
void xe_shift_cl(X64Encoder* encoder, int operation, int size, int reg);
/* Division uses EDX:EAX or RDX:RAX; only 32- and 64-bit operands are supported. */
void xe_sign_extend_dividend(X64Encoder* encoder, int size);
void xe_divide(X64Encoder* encoder, int sign, int size, int divisor);
void xe_extend(X64Encoder* encoder, int sign, int source_size, int result_size, int destination, int source);
void xe_extend_memory(X64Encoder* encoder, int sign, int source_size, int result_size, int destination,
                      X64Memory memory);
void xe_push(X64Encoder* encoder, int reg);
void xe_pop(X64Encoder* encoder, int reg);
void xe_return(X64Encoder* encoder);
void xe_set_condition(X64Encoder* encoder, int condition, int destination);
void xe_jump(X64Encoder* encoder, int displacement);
void xe_jump_condition(X64Encoder* encoder, int condition, int displacement);
void xe_patch_rel32(X64Encoder* encoder, size_t offset, size_t target);
void xe_call_relative(X64Encoder* encoder, int displacement);
void xe_call_register(X64Encoder* encoder, int reg);
void xe_trap(X64Encoder* encoder);
void xe_copy_bytes(X64Encoder* encoder);
void xe_fill_bytes(X64Encoder* encoder);
/* Vector instructions on 16, 32 or 64 bytes: VEX up to 32 and EVEX at 64.
   `first` is the source in the prefix, or -1. An immediate byte follows with
   xe_byte_immediate. xe_sse_vector is the legacy two-operand form. */
void xe_vector(X64Encoder* encoder, X64VectorOp op, int size, int reg, int first, int rm);
void xe_vector_memory(X64Encoder* encoder, X64VectorOp op, int size, int reg, int first, X64Memory memory);
void xe_sse_vector(X64Encoder* encoder, X64VectorOp op, int reg, int rm);
void xe_byte_immediate(X64Encoder* encoder, int value);
void xe_vector_move(X64Encoder* encoder, int size, int destination, int source);
void xe_vector_load(X64Encoder* encoder, int size, int destination, X64Memory memory);
void xe_vector_store(X64Encoder* encoder, int size, X64Memory memory, int source);
void xe_vzeroupper(X64Encoder* encoder);
/* CRC-32C of a 1, 4 or 8-byte source. */
void xe_crc32(X64Encoder* encoder, int size, int destination, int source);
void xe_cpuid(X64Encoder* encoder);
void xe_xgetbv(X64Encoder* encoder);
/* Atomic operations on the memory a register points at. */
void xe_exchange(X64Encoder* encoder, int size, int address, int reg);
void xe_locked_compare_exchange(X64Encoder* encoder, int size, int address, int reg);
void xe_locked_exchange_add(X64Encoder* encoder, int size, int address, int reg);

#endif
