#ifndef DDC_INTRIN_H
#define DDC_INTRIN_H

/* The compiler intrinsics the x64 back end emits as instructions. The supplied
   <intrin.h> family only declares them, and a call to one that has no
   definition becomes an IR_VEC or an IR_INTRIN, or a plain load, store or zero.
   Its row in the table goes in the low 16 bits of `imm`, and its constant
   argument above them. */

typedef enum
{
	INTRINSIC_BINARY,  /* result = op(a, b) */
	INTRINSIC_PERMUTE, /* result = op(b, a): the indices come first in the instruction */
	INTRINSIC_SHUFFLE, /* result = op(a, imm) */
	INTRINSIC_EXTRACT, /* result = part `imm` of a */
	INTRINSIC_BLEND,   /* result = b where the mask's bytes are negative, else a */
	INTRINSIC_CAST,    /* result = the low part of a */
	INTRINSIC_SPLAT,   /* an integer in every element */
	INTRINSIC_FROM_INTEGER,
	INTRINSIC_TO_INTEGER,
	INTRINSIC_MOVE_MASK,
	INTRINSIC_CRC32,
	INTRINSIC_FIRST_LOWERED, /* from here on, lowered without a row in the IR */
	INTRINSIC_ZERO = INTRINSIC_FIRST_LOWERED,
	INTRINSIC_LOAD,
	INTRINSIC_STORE,
	INTRINSIC_FIRST_EFFECT, /* from here on, an IR_INTRIN: it reads or writes more than its operands */
	INTRINSIC_CPUID = INTRINSIC_FIRST_EFFECT,
	INTRINSIC_XGETBV,
	INTRINSIC_BARRIER,
	INTRINSIC_EXCHANGE,
	INTRINSIC_COMPARE_EXCHANGE,
	INTRINSIC_EXCHANGE_ADD
} IntrinsicForm;

typedef struct
{
	const char* name;
	/* The result, then the arguments: v void, b 8-bit, i 32-bit, l 64-bit,
	   p pointer, x y z a 128, 256 or 512-bit vector, # a constant. */
	const char* signature;
	IntrinsicForm form;
	const char* mnemonic; /* without the v of its VEX and EVEX forms */
	unsigned char prefix; /* 0, 0x66, 0xf3 or 0xf2 */
	unsigned char map;    /* 1 for 0f, 2 for 0f38, 3 for 0f3a */
	unsigned char wide;   /* the W bit of its VEX and EVEX forms */
	unsigned char opcode;
} Intrinsic;

extern const Intrinsic intrinsic_table[];

/* The row for a name, or -1. */
int intrinsic_find(const char* name);

#endif
