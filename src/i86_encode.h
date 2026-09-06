/* 16-bit x86 instruction encoding, and the assembler that lays out one function
   or runtime routine: labels, branches that start short and grow only when
   their target is out of reach, and the relocations the linker resolves.

   An 8086 has no near conditional branch, so a conditional branch that cannot
   reach is a short branch over a near jump; with the 386 instruction set it is
   0F 8x. Nothing here knows about the IR: i86.c chooses the instructions. */
#ifndef DDC_I86_ENCODE_H
#define DDC_I86_ENCODE_H

#include "util.h"

/* Register numbers as the encoding has them. For a byte operation 0-3 are AL,
   CL, DL and BL, and 4-7 are AH, CH, DH and BH. */
enum
{
	// clang-format off
	I86_AX = 0, I86_CX = 1, I86_DX = 2, I86_BX = 3, I86_SP = 4, I86_BP = 5, I86_SI = 6, I86_DI = 7,
	I86_AL = 0, I86_CL = 1, I86_DL = 2, I86_BL = 3, I86_AH = 4, I86_CH = 5, I86_DH = 6, I86_BH = 7,
	I86_ES = 0, I86_CS = 1, I86_SS = 2, I86_DS = 3,
	I86_NOREG = 0xff
	// clang-format on
};

/* Condition codes, numbered as the Jcc and SETcc opcodes number them; the
   opposite of a condition is it with the low bit flipped. */
typedef enum
{
	// clang-format off
	I86_O = 0, I86_NO, I86_B, I86_AE, I86_E, I86_NE, I86_BE, I86_A,
	I86_S, I86_NS, I86_P, I86_NP, I86_L, I86_GE, I86_LE, I86_G
	// clang-format on
} I86Condition;

/* Which instructions may be used: the 8086's, or those of a 386 in real mode,
   which adds the 186's immediate pushes, shifts and multiplies. */
typedef enum
{
	I86_CPU_8086 = 0,
	I86_CPU_386
} I86Cpu;

typedef enum
{
	I86_OPERAND_NONE = 0,
	I86_OPERAND_REG,
	I86_OPERAND_IMM,
	I86_OPERAND_MEM
} I86OperandKind;

/* A register, an immediate or a memory reference [base + index + value]. The
   base is BX, BP, SI or DI and the index SI or DI, in the combinations the 8086
   has. A symbol adds its address to the immediate or displacement. */
typedef struct
{
	unsigned char kind;
	unsigned char reg;
	unsigned char base;
	unsigned char index;
	int value;
	const char* symbol;
} I86Operand;

/* Each fills in an operand and returns it, so a call can be written in one line. */
I86Operand* i86_reg(I86Operand* operand, int reg);
I86Operand* i86_imm(I86Operand* operand, int value);
I86Operand* i86_imm_symbol(I86Operand* operand, const char* symbol, int addend);
I86Operand* i86_mem(I86Operand* operand, int base, int index, int displacement);
I86Operand* i86_mem_symbol(I86Operand* operand, int base, int index, const char* symbol, int addend);

typedef enum
{
	// clang-format off
	I86_ADD = 0, I86_OR = 1, I86_ADC = 2, I86_SBB = 3, I86_AND = 4, I86_SUB = 5, I86_XOR = 6, I86_CMP = 7
	// clang-format on
} I86Alu;

typedef enum
{
	I86_NOT = 2,
	I86_NEG = 3,
	I86_MUL = 4,
	I86_IMUL = 5,
	I86_DIV = 6,
	I86_IDIV = 7
} I86Unary;

typedef enum
{
	// clang-format off
	I86_ROL = 0, I86_ROR = 1, I86_RCL = 2, I86_RCR = 3, I86_SHL = 4, I86_SHR = 5, I86_SAR = 7
	// clang-format on
} I86Shift;

/* A shift count of this is CL. */
#define I86_SHIFT_CL (-1)

typedef enum
{
	I86_FIX_ABS16 = 0, /* the symbol's address plus the addend */
	I86_FIX_REL16      /* the same, less the address of the byte after the field */
} I86FixupKind;

typedef struct
{
	int offset; /* of the 16-bit field, from the start of the code */
	int kind;
	const char* symbol;
	int addend;
} I86Fixup;

typedef enum
{
	I86_ITEM_BYTES = 0,
	I86_ITEM_JUMP,
	I86_ITEM_JCC,
	I86_ITEM_SHORT /* JCXZ and LOOP, which have no long form */
} I86ItemKind;

typedef struct
{
	int kind;
	int start; /* I86_ITEM_BYTES: a range of `bytes`; a short item: its opcode */
	int end;
	int condition;
	int label;
	int size;     /* settled by the layout */
	int position; /* settled by the layout */
} I86Item;

typedef struct
{
	StrBuf bytes;
	I86Item* items;
	int item_count;
	int item_capacity;
	int* labels; /* label -> the item it is bound before, or -1 */
	int label_count;
	int label_capacity;
	int bound_at;     /* the item the last label was bound before */
	I86Fixup* fixups; /* offsets into `bytes` until i86_finish */
	int* fixup_items;
	int fixup_count;
	int fixup_capacity;
	I86Cpu cpu;
	int failed; /* an operand combination the machine does not have */
} I86Asm;

void i86_init(I86Asm* assembler, I86Cpu cpu);
void i86_free(I86Asm* assembler);

int i86_label(I86Asm* assembler);
void i86_bind(I86Asm* assembler, int label);

/* Raw bytes, for the instructions with no operands. */
void i86_byte(I86Asm* assembler, int value);

void i86_mov(I86Asm* assembler, int width, const I86Operand* destination, const I86Operand* source);
void i86_alu(I86Asm* assembler, I86Alu operation, int width, const I86Operand* destination, const I86Operand* source);
void i86_test(I86Asm* assembler, int width, const I86Operand* destination, const I86Operand* source);
void i86_unary(I86Asm* assembler, I86Unary operation, int width, const I86Operand* operand);
void i86_incdec(I86Asm* assembler, int decrement, int width, const I86Operand* operand);
/* count is 1, I86_SHIFT_CL, or with the 386 instruction set any immediate. */
void i86_shift(I86Asm* assembler, I86Shift operation, int width, const I86Operand* operand, int count);
/* 386: SHLD and SHRD of 16-bit operands. */
void i86_double_shift(I86Asm* assembler, int right, const I86Operand* destination, int source, int count);
void i86_lea(I86Asm* assembler, int reg, const I86Operand* memory);
void i86_push(I86Asm* assembler, const I86Operand* operand);
void i86_pop(I86Asm* assembler, const I86Operand* operand);
void i86_xchg(I86Asm* assembler, int width, int reg, const I86Operand* other);
void i86_mov_from_segment(I86Asm* assembler, int reg, int segment);
void i86_mov_to_segment(I86Asm* assembler, int segment, int reg);
/* 386: MOVSX and MOVZX from a byte. */
void i86_extend(I86Asm* assembler, int is_signed, int reg, const I86Operand* source);
/* 386: SETcc of a byte. */
void i86_set(I86Asm* assembler, I86Condition condition, const I86Operand* destination);
/* 186: IMUL reg, r/m, immediate. 386: IMUL reg, r/m. */
void i86_imul_immediate(I86Asm* assembler, int reg, const I86Operand* source, int value);
void i86_imul_register(I86Asm* assembler, int reg, const I86Operand* source);
void i86_interrupt(I86Asm* assembler, int number);

void i86_jump(I86Asm* assembler, int label);
void i86_jump_if(I86Asm* assembler, I86Condition condition, int label);
/* JCXZ (0xe3) and LOOP (0xe2): branches that only have a short form. */
void i86_short_branch(I86Asm* assembler, int opcode, int label);
void i86_call(I86Asm* assembler, const char* symbol);
void i86_call_indirect(I86Asm* assembler, const I86Operand* target);

/* Settles every branch and writes the code to `out`, with the fixups against
   symbols moved to their final offsets. Returns 0 if a label was never bound,
   a short-only branch cannot reach, or an instruction could not be encoded. */
int i86_finish(I86Asm* assembler, StrBuf* out);

/* Where a label ended up, once i86_finish has run. */
int i86_label_offset(const I86Asm* assembler, int label);

#endif
