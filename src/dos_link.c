#include "dos_link.h"

#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------ the object */

void dos_object_init(DosObject* object)
{
	memset(object, 0, sizeof(*object));
	arena_init(&object->arena);
}

void dos_object_free(DosObject* object)
{
	int index;
	for (index = 0; index < object->atom_count; index += 1)
	{
		sb_free(&object->atoms[index].bytes);
		xfree(object->atoms[index].relocs);
	}
	xfree(object->atoms);
	xfree(object->symbols);
	arena_free(&object->arena);
	memset(object, 0, sizeof(*object));
}

int dos_object_symbol(DosObject* object, const char* name)
{
	int index;
	for (index = object->symbol_count - 1; index >= 0; index -= 1)
	{
		if (strcmp(object->symbols[index].name, name) == 0) return index;
	}
	if (object->symbol_count == object->symbol_capacity)
	{
		object->symbol_capacity = object->symbol_capacity != 0 ? object->symbol_capacity * 2 : 32;
		object->symbols = (DosSymbol*)xrealloc(object->symbols, (size_t)object->symbol_capacity * sizeof(DosSymbol));
	}
	object->symbols[object->symbol_count].name = arena_strdup(&object->arena, name);
	object->symbols[object->symbol_count].atom = -1;
	object->symbols[object->symbol_count].is_local = 0;
	object->symbol_count += 1;
	return object->symbol_count - 1;
}

int dos_object_define(DosObject* object, const char* name, DosSection section, int is_local, int align)
{
	int symbol = dos_object_symbol(object, name);
	DosAtom* atom;
	if (object->atom_count == object->atom_capacity)
	{
		object->atom_capacity = object->atom_capacity != 0 ? object->atom_capacity * 2 : 32;
		object->atoms = (DosAtom*)xrealloc(object->atoms, (size_t)object->atom_capacity * sizeof(DosAtom));
	}
	atom = &object->atoms[object->atom_count];
	memset(atom, 0, sizeof(*atom));
	sb_init(&atom->bytes);
	atom->symbol = symbol;
	atom->section = section;
	atom->align = align > 1 ? 2 : 1;
	object->symbols[symbol].atom = object->atom_count;
	object->symbols[symbol].is_local = is_local;
	object->atom_count += 1;
	return object->atom_count - 1;
}

void dos_atom_relocate(DosObject* object, int atom, int offset, int kind, const char* symbol, int addend)
{
	int target = dos_object_symbol(object, symbol);
	DosAtom* entry = &object->atoms[atom];
	DosReloc* reloc;
	if (entry->reloc_count == entry->reloc_capacity)
	{
		entry->reloc_capacity = entry->reloc_capacity != 0 ? entry->reloc_capacity * 2 : 8;
		entry->relocs = (DosReloc*)xrealloc(entry->relocs, (size_t)entry->reloc_capacity * sizeof(DosReloc));
	}
	reloc = &entry->relocs[entry->reloc_count];
	reloc->offset = offset;
	reloc->kind = kind;
	reloc->symbol = target;
	reloc->addend = addend;
	entry->reloc_count += 1;
}

static void set_code(DosObject* object, int atom, const StrBuf* code, const I86Asm* assembler)
{
	int index;
	sb_clear(&object->atoms[atom].bytes);
	object->atoms[atom].reloc_count = 0;
	if (code->count > 0) sb_addn(&object->atoms[atom].bytes, code->data, code->count);
	object->atoms[atom].size = (int)code->count;
	for (index = 0; index < assembler->fixup_count; index += 1)
	{
		const I86Fixup* fixup = &assembler->fixups[index];
		dos_atom_relocate(object, atom, fixup->offset, fixup->kind, fixup->symbol, fixup->addend);
	}
}

int dos_object_add_code(DosObject* object, const char* name, int is_local, const StrBuf* code, const I86Asm* assembler)
{
	int atom = dos_object_define(object, name, DOS_TEXT, is_local, 1);
	set_code(object, atom, code, assembler);
	return atom;
}

/* ------------------------------------------------------------ the runtime */

/* Short names for the instruction shapes the runtime is written in, so each
   routine reads much as its assembly would. */
static void mov_rr(I86Asm* as, int to, int from)
{
	I86Operand a;
	I86Operand b;
	i86_mov(as, 2, i86_reg(&a, to), i86_reg(&b, from));
}

static void mov_ri(I86Asm* as, int to, int value)
{
	I86Operand a;
	I86Operand b;
	i86_mov(as, 2, i86_reg(&a, to), i86_imm(&b, value));
}

static void mov_rs(I86Asm* as, int to, const char* symbol)
{
	I86Operand a;
	I86Operand b;
	i86_mov(as, 2, i86_reg(&a, to), i86_imm_symbol(&b, symbol, 0));
}

static void mov_rm(I86Asm* as, int to, int base, int displacement)
{
	I86Operand a;
	I86Operand b;
	i86_mov(as, 2, i86_reg(&a, to), i86_mem(&b, base, I86_NOREG, displacement));
}

static void mov_mr(I86Asm* as, int base, int displacement, int from)
{
	I86Operand a;
	I86Operand b;
	i86_mov(as, 2, i86_mem(&a, base, I86_NOREG, displacement), i86_reg(&b, from));
}

static void mov_byte_ri(I86Asm* as, int to, int value)
{
	I86Operand a;
	I86Operand b;
	i86_mov(as, 1, i86_reg(&a, to), i86_imm(&b, value));
}

static void store_symbol(I86Asm* as, const char* symbol, int from)
{
	I86Operand a;
	I86Operand b;
	i86_mov(as, 2, i86_mem_symbol(&a, I86_NOREG, I86_NOREG, symbol, 0), i86_reg(&b, from));
}

static void alu_rr(I86Asm* as, I86Alu operation, int to, int from)
{
	I86Operand a;
	I86Operand b;
	i86_alu(as, operation, 2, i86_reg(&a, to), i86_reg(&b, from));
}

static void alu_ri(I86Asm* as, I86Alu operation, int to, int value)
{
	I86Operand a;
	I86Operand b;
	i86_alu(as, operation, 2, i86_reg(&a, to), i86_imm(&b, value));
}

static void alu_rm(I86Asm* as, I86Alu operation, int to, int base, int displacement)
{
	I86Operand a;
	I86Operand b;
	i86_alu(as, operation, 2, i86_reg(&a, to), i86_mem(&b, base, I86_NOREG, displacement));
}

static void alu_mr(I86Asm* as, I86Alu operation, int base, int displacement, int from)
{
	I86Operand a;
	I86Operand b;
	i86_alu(as, operation, 2, i86_mem(&a, base, I86_NOREG, displacement), i86_reg(&b, from));
}

static void alu_mi(I86Asm* as, I86Alu operation, int base, int displacement, int value)
{
	I86Operand a;
	I86Operand b;
	i86_alu(as, operation, 2, i86_mem(&a, base, I86_NOREG, displacement), i86_imm(&b, value));
}

static void push_r(I86Asm* as, int reg)
{
	I86Operand a;
	i86_push(as, i86_reg(&a, reg));
}

static void push_m(I86Asm* as, int base, int displacement)
{
	I86Operand a;
	i86_push(as, i86_mem(&a, base, I86_NOREG, displacement));
}

static void pop_r(I86Asm* as, int reg)
{
	I86Operand a;
	i86_pop(as, i86_reg(&a, reg));
}

static void shift_r(I86Asm* as, I86Shift operation, int reg)
{
	I86Operand a;
	i86_shift(as, operation, 2, i86_reg(&a, reg), 1);
}

static void shift_m(I86Asm* as, I86Shift operation, int base, int displacement)
{
	I86Operand a;
	i86_shift(as, operation, 2, i86_mem(&a, base, I86_NOREG, displacement), 1);
}

static void unary_r(I86Asm* as, I86Unary operation, int reg)
{
	I86Operand a;
	i86_unary(as, operation, 2, i86_reg(&a, reg));
}

static void unary_m(I86Asm* as, I86Unary operation, int base, int displacement)
{
	I86Operand a;
	i86_unary(as, operation, 2, i86_mem(&a, base, I86_NOREG, displacement));
}

static void increment(I86Asm* as, int reg, int decrement)
{
	I86Operand a;
	i86_incdec(as, decrement, 2, i86_reg(&a, reg));
}

static void lea_bp(I86Asm* as, int to, int displacement)
{
	I86Operand a;
	i86_lea(as, to, i86_mem(&a, I86_BP, I86_NOREG, displacement));
}

static void ret(I86Asm* as)
{
	i86_byte(as, 0xc3);
}

static void enter(I86Asm* as)
{
	push_r(as, I86_BP);
	mov_rr(as, I86_BP, I86_SP);
}

/* high:low = -(high:low); the low word borrows from the high one. */
static void negate_pair(I86Asm* as, int high, int low)
{
	unary_r(as, I86_NEG, high);
	unary_r(as, I86_NEG, low);
	alu_ri(as, I86_SBB, high, 0);
}

static void negate_quad(I86Asm* as, int base, int displacement)
{
	int word;
	for (word = 0; word < 4; word += 1) unary_m(as, I86_NOT, base, displacement + 2 * word);
	alu_mi(as, I86_ADD, base, displacement, 1);
	for (word = 1; word < 4; word += 1) alu_mi(as, I86_ADC, base, displacement + 2 * word, 0);
}

static void copy_quad(I86Asm* as, int to_base, int to_displacement, int from_base, int from_displacement)
{
	int word;
	for (word = 0; word < 4; word += 1)
	{
		mov_rm(as, I86_AX, from_base, from_displacement + 2 * word);
		mov_mr(as, to_base, to_displacement + 2 * word, I86_AX);
	}
}

static void finish(DosObject* object, const char* name, I86Asm* as)
{
	StrBuf code;
	sb_init(&code);
	i86_finish(as, &code);
	dos_object_add_code(object, name, 0, &code, as);
	sb_free(&code);
	i86_free(as);
}

/* Shrinks the program's memory block to what it uses, so that a program it
   starts has somewhere to load, clears the storage that starts zeroed, calls
   main and exits with what main returned. */
static void assemble_startup(I86Asm* as, int zero_storage)
{
	mov_rs(as, I86_SP, "__ddc_stack_top");
	mov_rs(as, I86_BX, "__ddc_paragraphs");
	mov_byte_ri(as, I86_AH, 0x4a);
	i86_interrupt(as, 0x21);
	i86_byte(as, 0xfc); /* cld */
	if (zero_storage)
	{
		mov_rs(as, I86_DI, "__ddc_bss_start");
		mov_rs(as, I86_CX, "__ddc_bss_words");
		alu_rr(as, I86_XOR, I86_AX, I86_AX);
		i86_byte(as, 0xf3); /* rep stosw */
		i86_byte(as, 0xab);
	}
	i86_call(as, "main");
	mov_byte_ri(as, I86_AH, 0x4c);
	i86_interrupt(as, 0x21);
}

/* Small-model MZ .EXE startup: DOS enters with CS=load, IP=0, SS=data,
   SP=stack_top, and DS=ES=PSP. Points DS at SS, shrinks the PSP memory block,
   points ES at DS, clears zeroed storage, optionally records the PSP segment
   for __psp(), calls main, and exits with AH=4Ch. */
static void assemble_exe_startup(I86Asm* as, int zero_storage, int save_psp)
{
	i86_mov_from_segment(as, I86_AX, I86_SS);
	i86_mov_to_segment(as, I86_DS, I86_AX);
	if (save_psp) i86_byte(as, 0x06); /* push es */
	mov_rs(as, I86_BX, "__ddc_paragraphs");
	mov_byte_ri(as, I86_AH, 0x4a);
	i86_interrupt(as, 0x21);
	i86_mov_from_segment(as, I86_AX, I86_DS);
	i86_mov_to_segment(as, I86_ES, I86_AX);
	i86_byte(as, 0xfc); /* cld */
	if (zero_storage)
	{
		mov_rs(as, I86_DI, "__ddc_bss_start");
		mov_rs(as, I86_CX, "__ddc_bss_words");
		alu_rr(as, I86_XOR, I86_AX, I86_AX);
		i86_byte(as, 0xf3); /* rep stosw */
		i86_byte(as, 0xab);
	}
	if (save_psp)
	{
		pop_r(as, I86_AX);
		store_symbol(as, "__ddc_psp", I86_AX);
	}
	i86_call(as, "main");
	mov_byte_ri(as, I86_AH, 0x4c);
	i86_interrupt(as, 0x21);
}

/* A builtin that calls a DOS or BIOS service: its arguments go in AX, BX, CX,
   DX and optionally SI (extra_reg=1) or DI (extra_reg=2), AX comes back, and
   what the service leaves in BX, CX, DX and the carry flag (and the zero flag
   when save_zf is set) is kept in __bx, __cx, __dx, __cf and __zf. SI, DI, DS
   and ES are put back so real-mode services that clobber DS or ES:DI (such as
   INT 21h AH=4Bh or INT 13h AH=08h) stay safe. */
static void build_interrupt(DosObject* object, I86Cpu cpu, const char* name, int number, int extra_reg, int save_zf)
{
	I86Asm as;
	I86Operand a;
	I86Operand b;
	int no_cf;
	i86_init(&as, cpu);
	no_cf = i86_label(&as);
	enter(&as);
	push_r(&as, I86_SI);
	push_r(&as, I86_DI);
	i86_byte(&as, 0x06); /* push es */
	i86_byte(&as, 0x1e); /* push ds */
	mov_rm(&as, I86_AX, I86_BP, 4);
	mov_rm(&as, I86_BX, I86_BP, 6);
	mov_rm(&as, I86_CX, I86_BP, 8);
	mov_rm(&as, I86_DX, I86_BP, 10);
	if (extra_reg == 1) mov_rm(&as, I86_SI, I86_BP, 12);
	else if (extra_reg == 2) mov_rm(&as, I86_DI, I86_BP, 12);
	i86_interrupt(&as, number);
	i86_byte(&as, 0x1f); /* pop ds; preserves flags */
	store_symbol(&as, "__bx", I86_BX);
	store_symbol(&as, "__cx", I86_CX);
	store_symbol(&as, "__dx", I86_DX);
	i86_mov(&as, 2, i86_mem_symbol(&a, I86_NOREG, I86_NOREG, "__cf", 0), i86_imm(&b, 0));
	i86_jump_if(&as, I86_AE, no_cf);
	i86_mov(&as, 2, i86_mem_symbol(&a, I86_NOREG, I86_NOREG, "__cf", 0), i86_imm(&b, 1));
	i86_bind(&as, no_cf);
	if (save_zf)
	{
		int no_zf = i86_label(&as);
		i86_mov(&as, 2, i86_mem_symbol(&a, I86_NOREG, I86_NOREG, "__zf", 0), i86_imm(&b, 0));
		i86_jump_if(&as, I86_NE, no_zf);
		i86_mov(&as, 2, i86_mem_symbol(&a, I86_NOREG, I86_NOREG, "__zf", 0), i86_imm(&b, 1));
		i86_bind(&as, no_zf);
	}
	i86_byte(&as, 0x07); /* pop es */
	pop_r(&as, I86_DI);
	pop_r(&as, I86_SI);
	pop_r(&as, I86_BP);
	ret(&as);
	finish(object, name, &as);
}

/* The program's data segment, for handing DOS a far pointer. */
static void build_segment(DosObject* object, I86Cpu cpu, int exe)
{
	I86Asm as;
	i86_init(&as, cpu);
	i86_mov_from_segment(&as, I86_AX, exe ? I86_DS : I86_CS);
	ret(&as);
	finish(object, "__seg", &as);
}

/* The program's PSP segment: CS in a .COM, or the saved initial ES in an .EXE. */
static void build_psp(DosObject* object, I86Cpu cpu, int exe)
{
	I86Asm as;
	i86_init(&as, cpu);
	if (exe)
	{
		I86Operand a;
		I86Operand b;
		i86_mov(&as, 2, i86_reg(&a, I86_AX), i86_mem_symbol(&b, I86_NOREG, I86_NOREG, "__ddc_psp", 0));
	}
	else
	{
		i86_mov_from_segment(&as, I86_AX, I86_CS);
	}
	ret(&as);
	finish(object, "__psp", &as);
}

/* void __far_copy(dst_seg, dst_off, src_seg, src_off, count): copies `count`
   bytes between arbitrary real-mode segment:offset pairs using REP MOVSW plus
   a trailing MOVSB when `count` is odd. */
static void build_far_copy(DosObject* object, I86Cpu cpu)
{
	I86Asm as;
	int done;
	i86_init(&as, cpu);
	done = i86_label(&as);
	enter(&as);
	i86_byte(&as, 0x1e); /* push ds */
	i86_byte(&as, 0x06); /* push es */
	push_r(&as, I86_SI);
	push_r(&as, I86_DI);
	mov_rm(&as, I86_AX, I86_BP, 4);
	i86_mov_to_segment(&as, I86_ES, I86_AX);
	mov_rm(&as, I86_DI, I86_BP, 6);
	mov_rm(&as, I86_SI, I86_BP, 10);
	mov_rm(&as, I86_CX, I86_BP, 12);
	mov_rm(&as, I86_AX, I86_BP, 8);
	i86_mov_to_segment(&as, I86_DS, I86_AX);
	i86_byte(&as, 0xfc); /* cld */
	shift_r(&as, I86_SHR, I86_CX);
	i86_byte(&as, 0xf3); /* rep movsw */
	i86_byte(&as, 0xa5);
	i86_jump_if(&as, I86_AE, done);
	i86_byte(&as, 0xa4); /* movsb */
	i86_bind(&as, done);
	pop_r(&as, I86_DI);
	pop_r(&as, I86_SI);
	i86_byte(&as, 0x07); /* pop es */
	i86_byte(&as, 0x1f); /* pop ds */
	pop_r(&as, I86_BP);
	ret(&as);
	finish(object, "__far_copy", &as);
}

/* int __inb(int port): reads one byte from an x86 I/O port. */
static void build_inb(DosObject* object, I86Cpu cpu)
{
	I86Asm as;
	i86_init(&as, cpu);
	enter(&as);
	mov_rm(&as, I86_DX, I86_BP, 4);
	alu_rr(&as, I86_XOR, I86_AX, I86_AX);
	i86_byte(&as, 0xec); /* in al, dx */
	pop_r(&as, I86_BP);
	ret(&as);
	finish(object, "__inb", &as);
}

/* void __outb(int port, int value): writes one byte to an x86 I/O port. */
static void build_outb(DosObject* object, I86Cpu cpu)
{
	I86Asm as;
	i86_init(&as, cpu);
	enter(&as);
	mov_rm(&as, I86_DX, I86_BP, 4);
	mov_rm(&as, I86_AX, I86_BP, 6);
	i86_byte(&as, 0xee); /* out dx, al */
	pop_r(&as, I86_BP);
	ret(&as);
	finish(object, "__outb", &as);
}

/* DX:AX / CX:BX, unsigned: the quotient in DX:AX and the remainder in CX:BX.
   A divisor that fits a word takes two DIVs; a wider one is divided a bit at
   a time, SI:DI holding the remainder, which can outgrow 32 bits by one. */
static void build_udivmod32(DosObject* object, I86Cpu cpu)
{
	I86Asm as;
	int wide;
	int loop;
	int subtract;
	int next;
	I86Operand cx;
	i86_init(&as, cpu);
	wide = i86_label(&as);
	loop = i86_label(&as);
	subtract = i86_label(&as);
	next = i86_label(&as);
	alu_rr(&as, I86_OR, I86_CX, I86_CX);
	i86_jump_if(&as, I86_NE, wide);
	mov_rr(&as, I86_CX, I86_AX);
	mov_rr(&as, I86_AX, I86_DX);
	alu_rr(&as, I86_XOR, I86_DX, I86_DX);
	unary_r(&as, I86_DIV, I86_BX);
	i86_xchg(&as, 2, I86_AX, i86_reg(&cx, I86_CX));
	unary_r(&as, I86_DIV, I86_BX);
	mov_rr(&as, I86_BX, I86_DX);
	mov_rr(&as, I86_DX, I86_CX);
	alu_rr(&as, I86_XOR, I86_CX, I86_CX);
	ret(&as);
	i86_bind(&as, wide);
	push_r(&as, I86_SI);
	push_r(&as, I86_DI);
	push_r(&as, I86_BP);
	alu_rr(&as, I86_XOR, I86_SI, I86_SI);
	alu_rr(&as, I86_XOR, I86_DI, I86_DI);
	mov_ri(&as, I86_BP, 32);
	i86_bind(&as, loop);
	shift_r(&as, I86_SHL, I86_AX);
	shift_r(&as, I86_RCL, I86_DX);
	shift_r(&as, I86_RCL, I86_DI);
	shift_r(&as, I86_RCL, I86_SI);
	i86_jump_if(&as, I86_B, subtract);
	alu_rr(&as, I86_CMP, I86_SI, I86_CX);
	i86_jump_if(&as, I86_B, next);
	i86_jump_if(&as, I86_A, subtract);
	alu_rr(&as, I86_CMP, I86_DI, I86_BX);
	i86_jump_if(&as, I86_B, next);
	i86_bind(&as, subtract);
	alu_rr(&as, I86_SUB, I86_DI, I86_BX);
	alu_rr(&as, I86_SBB, I86_SI, I86_CX);
	increment(&as, I86_AX, 0);
	i86_bind(&as, next);
	increment(&as, I86_BP, 1);
	i86_jump_if(&as, I86_NE, loop);
	mov_rr(&as, I86_CX, I86_SI);
	mov_rr(&as, I86_BX, I86_DI);
	pop_r(&as, I86_BP);
	pop_r(&as, I86_DI);
	pop_r(&as, I86_SI);
	ret(&as);
	finish(object, "__ddc_udivmod32", &as);
}

/* long helper(long a, long b): the 32-bit divisions, DX:AX back. A signed one
   divides the magnitudes; the quotient is negative when the signs differ, the
   remainder when the dividend is negative. */
static void build_divide32(DosObject* object, I86Cpu cpu, const char* name, int is_signed, int remainder)
{
	I86Asm as;
	i86_init(&as, cpu);
	enter(&as);
	if (is_signed) push_r(&as, I86_SI);
	mov_rm(&as, I86_AX, I86_BP, 4);
	mov_rm(&as, I86_DX, I86_BP, 6);
	mov_rm(&as, I86_BX, I86_BP, 8);
	mov_rm(&as, I86_CX, I86_BP, 10);
	if (is_signed)
	{
		int dividend = i86_label(&as);
		int divisor = i86_label(&as);
		mov_rr(&as, I86_SI, I86_DX);
		if (!remainder) alu_rr(&as, I86_XOR, I86_SI, I86_CX);
		alu_rr(&as, I86_OR, I86_DX, I86_DX);
		i86_jump_if(&as, I86_NS, dividend);
		negate_pair(&as, I86_DX, I86_AX);
		i86_bind(&as, dividend);
		alu_rr(&as, I86_OR, I86_CX, I86_CX);
		i86_jump_if(&as, I86_NS, divisor);
		negate_pair(&as, I86_CX, I86_BX);
		i86_bind(&as, divisor);
	}
	i86_call(&as, "__ddc_udivmod32");
	if (remainder)
	{
		mov_rr(&as, I86_AX, I86_BX);
		mov_rr(&as, I86_DX, I86_CX);
	}
	if (is_signed)
	{
		int positive = i86_label(&as);
		alu_rr(&as, I86_OR, I86_SI, I86_SI);
		i86_jump_if(&as, I86_NS, positive);
		negate_pair(&as, I86_DX, I86_AX);
		i86_bind(&as, positive);
		pop_r(&as, I86_SI);
	}
	pop_r(&as, I86_BP);
	ret(&as);
	finish(object, name, &as);
}

static void leave_saved(I86Asm* as)
{
	I86Operand memory;
	i86_lea(as, I86_SP, i86_mem(&memory, I86_BP, I86_NOREG, -4));
	pop_r(as, I86_DI);
	pop_r(as, I86_SI);
	pop_r(as, I86_BP);
	ret(as);
}

/* __ddc_mul64(r, a, b): *r = *a * *b, the low 64 bits, as ten word products
   summed into a four-word total at [BP-12]. */
static void build_mul64(DosObject* object, I86Cpu cpu)
{
	I86Asm as;
	int i;
	int j;
	i86_init(&as, cpu);
	enter(&as);
	push_r(&as, I86_SI);
	push_r(&as, I86_DI);
	alu_ri(&as, I86_SUB, I86_SP, 8);
	alu_rr(&as, I86_XOR, I86_AX, I86_AX);
	for (i = 0; i < 4; i += 1) mov_mr(&as, I86_BP, -12 + 2 * i, I86_AX);
	mov_rm(&as, I86_SI, I86_BP, 6);
	mov_rm(&as, I86_DI, I86_BP, 8);
	for (i = 0; i < 4; i += 1)
	{
		for (j = 0; i + j < 4; j += 1)
		{
			int word = i + j;
			int carry;
			mov_rm(&as, I86_AX, I86_SI, 2 * i);
			unary_m(&as, I86_MUL, I86_DI, 2 * j);
			alu_mr(&as, I86_ADD, I86_BP, -12 + 2 * word, I86_AX);
			if (word + 1 < 4) alu_mr(&as, I86_ADC, I86_BP, -12 + 2 * (word + 1), I86_DX);
			for (carry = word + 2; carry < 4; carry += 1) alu_mi(&as, I86_ADC, I86_BP, -12 + 2 * carry, 0);
		}
	}
	mov_rm(&as, I86_BX, I86_BP, 4);
	copy_quad(&as, I86_BX, 0, I86_BP, -12);
	leave_saved(&as);
	finish(object, "__ddc_mul64", &as);
}

/* __ddc_udivmod64(q, rem, a, b): *q = *a / *b and *rem = *a % *b, unsigned, a
   bit at a time: the dividend becomes the quotient at [BP-20] while the
   remainder builds up at [BP-12]. */
static void build_udivmod64(DosObject* object, I86Cpu cpu)
{
	I86Asm as;
	I86Operand memory;
	I86Operand one;
	int loop;
	int subtract;
	int next;
	int word;
	i86_init(&as, cpu);
	loop = i86_label(&as);
	subtract = i86_label(&as);
	next = i86_label(&as);
	enter(&as);
	push_r(&as, I86_SI);
	push_r(&as, I86_DI);
	alu_ri(&as, I86_SUB, I86_SP, 16);
	mov_rm(&as, I86_SI, I86_BP, 8);
	copy_quad(&as, I86_BP, -20, I86_SI, 0);
	alu_rr(&as, I86_XOR, I86_AX, I86_AX);
	for (word = 0; word < 4; word += 1) mov_mr(&as, I86_BP, -12 + 2 * word, I86_AX);
	mov_rm(&as, I86_DI, I86_BP, 10);
	mov_ri(&as, I86_CX, 64);
	i86_bind(&as, loop);
	shift_m(&as, I86_SHL, I86_BP, -20);
	for (word = 1; word < 8; word += 1) shift_m(&as, I86_RCL, I86_BP, -20 + 2 * word);
	i86_jump_if(&as, I86_B, subtract);
	for (word = 3; word >= 0; word -= 1)
	{
		mov_rm(&as, I86_AX, I86_BP, -12 + 2 * word);
		alu_rm(&as, I86_CMP, I86_AX, I86_DI, 2 * word);
		i86_jump_if(&as, I86_B, next);
		if (word > 0) i86_jump_if(&as, I86_A, subtract);
	}
	i86_bind(&as, subtract);
	for (word = 0; word < 4; word += 1)
	{
		mov_rm(&as, I86_AX, I86_DI, 2 * word);
		alu_mr(&as, word == 0 ? I86_SUB : I86_SBB, I86_BP, -12 + 2 * word, I86_AX);
	}
	i86_alu(&as, I86_OR, 1, i86_mem(&memory, I86_BP, I86_NOREG, -20), i86_imm(&one, 1));
	i86_bind(&as, next);
	increment(&as, I86_CX, 1);
	i86_jump_if(&as, I86_NE, loop);
	mov_rm(&as, I86_BX, I86_BP, 4);
	copy_quad(&as, I86_BX, 0, I86_BP, -20);
	mov_rm(&as, I86_BX, I86_BP, 6);
	copy_quad(&as, I86_BX, 0, I86_BP, -12);
	leave_saved(&as);
	finish(object, "__ddc_udivmod64", &as);
}

/* helper(r, a, b): *r = *a / *b or *a % *b. The unsigned ones keep the other
   result in a temporary; the signed ones divide the magnitudes of copies. */
static void build_divide64(DosObject* object, I86Cpu cpu, const char* name, int is_signed, int remainder)
{
	I86Asm as;
	i86_init(&as, cpu);
	enter(&as);
	if (!is_signed)
	{
		alu_ri(&as, I86_SUB, I86_SP, 8);
		push_m(&as, I86_BP, 8);
		push_m(&as, I86_BP, 6);
		if (remainder)
		{
			push_m(&as, I86_BP, 4);
			lea_bp(&as, I86_AX, -8);
			push_r(&as, I86_AX);
		}
		else
		{
			lea_bp(&as, I86_AX, -8);
			push_r(&as, I86_AX);
			push_m(&as, I86_BP, 4);
		}
		i86_call(&as, "__ddc_udivmod64");
		mov_rr(&as, I86_SP, I86_BP);
		pop_r(&as, I86_BP);
		ret(&as);
	}
	else
	{
		int a_positive = i86_label(&as);
		int b_positive = i86_label(&as);
		int done = i86_label(&as);
		push_r(&as, I86_SI);
		push_r(&as, I86_DI);
		alu_ri(&as, I86_SUB, I86_SP, 24);
		mov_rm(&as, I86_SI, I86_BP, 6);
		copy_quad(&as, I86_BP, -12, I86_SI, 0);
		mov_rm(&as, I86_DI, I86_BP, 8);
		copy_quad(&as, I86_BP, -20, I86_DI, 0);
		mov_rm(&as, I86_AX, I86_BP, -6);
		if (!remainder) alu_rm(&as, I86_XOR, I86_AX, I86_BP, -14);
		push_r(&as, I86_AX);
		alu_mi(&as, I86_CMP, I86_BP, -6, 0);
		i86_jump_if(&as, I86_GE, a_positive);
		negate_quad(&as, I86_BP, -12);
		i86_bind(&as, a_positive);
		alu_mi(&as, I86_CMP, I86_BP, -14, 0);
		i86_jump_if(&as, I86_GE, b_positive);
		negate_quad(&as, I86_BP, -20);
		i86_bind(&as, b_positive);
		lea_bp(&as, I86_AX, -20);
		push_r(&as, I86_AX);
		lea_bp(&as, I86_AX, -12);
		push_r(&as, I86_AX);
		if (remainder)
		{
			push_m(&as, I86_BP, 4);
			lea_bp(&as, I86_AX, -28);
			push_r(&as, I86_AX);
		}
		else
		{
			lea_bp(&as, I86_AX, -28);
			push_r(&as, I86_AX);
			push_m(&as, I86_BP, 4);
		}
		i86_call(&as, "__ddc_udivmod64");
		alu_ri(&as, I86_ADD, I86_SP, 8);
		pop_r(&as, I86_AX);
		alu_rr(&as, I86_OR, I86_AX, I86_AX);
		i86_jump_if(&as, I86_NS, done);
		mov_rm(&as, I86_BX, I86_BP, 4);
		negate_quad(&as, I86_BX, 0);
		i86_bind(&as, done);
		leave_saved(&as);
	}
	finish(object, name, &as);
}

/* helper(r, a, count): *r = *a shifted by count, a bit at a time. */
static void build_shift64(DosObject* object, I86Cpu cpu, const char* name, I86Shift operation)
{
	I86Asm as;
	int loop;
	int done;
	i86_init(&as, cpu);
	loop = i86_label(&as);
	done = i86_label(&as);
	enter(&as);
	push_r(&as, I86_SI);
	push_r(&as, I86_DI);
	mov_rm(&as, I86_SI, I86_BP, 6);
	mov_rm(&as, I86_DI, I86_BP, 4);
	copy_quad(&as, I86_DI, 0, I86_SI, 0);
	mov_rm(&as, I86_CX, I86_BP, 8);
	alu_ri(&as, I86_AND, I86_CX, 63);
	i86_jump_if(&as, I86_E, done);
	i86_bind(&as, loop);
	if (operation == I86_SHL)
	{
		shift_m(&as, I86_SHL, I86_DI, 0);
		shift_m(&as, I86_RCL, I86_DI, 2);
		shift_m(&as, I86_RCL, I86_DI, 4);
		shift_m(&as, I86_RCL, I86_DI, 6);
	}
	else
	{
		shift_m(&as, operation, I86_DI, 6);
		shift_m(&as, I86_RCR, I86_DI, 4);
		shift_m(&as, I86_RCR, I86_DI, 2);
		shift_m(&as, I86_RCR, I86_DI, 0);
	}
	i86_short_branch(&as, 0xe2, loop);
	i86_bind(&as, done);
	pop_r(&as, I86_DI);
	pop_r(&as, I86_SI);
	pop_r(&as, I86_BP);
	ret(&as);
	finish(object, name, &as);
}

static void build_storage(DosObject* object, const char* name)
{
	int atom = dos_object_define(object, name, DOS_BSS, 0, 2);
	object->atoms[atom].size = 2;
}

void dos_runtime_build(DosObject* object, I86Cpu cpu, int exe)
{
	I86Asm as;
	i86_init(&as, cpu);
	if (exe) assemble_exe_startup(&as, 1, 0);
	else assemble_startup(&as, 1);
	finish(object, "__ddc_start", &as);
	build_interrupt(object, cpu, "__int21", 0x21, 0, 0);
	build_interrupt(object, cpu, "__int21si", 0x21, 1, 0);
	build_interrupt(object, cpu, "__int21di", 0x21, 2, 0);
	build_interrupt(object, cpu, "__int10", 0x10, 0, 0);
	build_interrupt(object, cpu, "__int13", 0x13, 0, 0);
	build_interrupt(object, cpu, "__int13si", 0x13, 1, 0);
	build_interrupt(object, cpu, "__int16", 0x16, 0, 1);
	build_segment(object, cpu, exe);
	build_psp(object, cpu, exe);
	build_far_copy(object, cpu);
	build_inb(object, cpu);
	build_outb(object, cpu);
	build_storage(object, "__cf");
	build_storage(object, "__zf");
	build_storage(object, "__bx");
	build_storage(object, "__cx");
	build_storage(object, "__dx");
	if (exe) build_storage(object, "__ddc_psp");
	build_udivmod32(object, cpu);
	build_divide32(object, cpu, "__ddc_udiv32", 0, 0);
	build_divide32(object, cpu, "__ddc_umod32", 0, 1);
	build_divide32(object, cpu, "__ddc_sdiv32", 1, 0);
	build_divide32(object, cpu, "__ddc_smod32", 1, 1);
	build_mul64(object, cpu);
	build_udivmod64(object, cpu);
	build_divide64(object, cpu, "__ddc_udiv64", 0, 0);
	build_divide64(object, cpu, "__ddc_umod64", 0, 1);
	build_divide64(object, cpu, "__ddc_sdiv64", 1, 0);
	build_divide64(object, cpu, "__ddc_smod64", 1, 1);
	build_shift64(object, cpu, "__ddc_shl64", I86_SHL);
	build_shift64(object, cpu, "__ddc_shr64", I86_SHR);
	build_shift64(object, cpu, "__ddc_sar64", I86_SAR);
}

/* ---------------------------------------------------------------- linking */

/* What the linker itself defines: numbers that exist once the image is laid
   out, which the startup code reads. */
static const char* const absolute_names[4] = {"__ddc_stack_top", "__ddc_paragraphs", "__ddc_bss_start",
                                              "__ddc_bss_words"};

typedef struct
{
	const char* name;
	int object;
	int atom;
} LinkEntry;

typedef struct
{
	LinkEntry* entries;
	int count;
	int capacity;
	int* buckets; /* entry + 1, or 0 */
	int bucket_count;
} LinkTable;

typedef struct
{
	DosObject** objects;
	int count; /* the runtime is the last */
	LinkTable programs;
	LinkTable library;
	int absolute[4];
	Diagnostics* diagnostics;
	PtrVec undefined;
} Linker;

typedef struct
{
	int object;
	int atom;
	int absolute;
} LinkTarget;

static uint32_t name_hash(const char* name)
{
	return hash_bytes(name, strlen(name), 0x811c9dc5u);
}

static int table_find(const LinkTable* table, const char* name)
{
	uint32_t mask;
	uint32_t slot;
	if (table->bucket_count == 0) return -1;
	mask = (uint32_t)table->bucket_count - 1u;
	for (slot = name_hash(name) & mask; table->buckets[slot] != 0; slot = (slot + 1u) & mask)
	{
		const LinkEntry* entry = &table->entries[table->buckets[slot] - 1];
		if (strcmp(entry->name, name) == 0) return table->buckets[slot] - 1;
	}
	return -1;
}

static void table_add(LinkTable* table, const char* name, int object, int atom)
{
	uint32_t mask;
	uint32_t slot;
	if ((table->count + 1) * 2 > table->bucket_count)
	{
		int index;
		int count = table->bucket_count != 0 ? table->bucket_count * 2 : 64;
		xfree(table->buckets);
		table->buckets = (int*)xcalloc((size_t)count, sizeof(int));
		table->bucket_count = count;
		mask = (uint32_t)count - 1u;
		for (index = 0; index < table->count; index += 1)
		{
			for (slot = name_hash(table->entries[index].name) & mask; table->buckets[slot] != 0;
			     slot = (slot + 1u) & mask)
			{
			}
			table->buckets[slot] = index + 1;
		}
	}
	if (table->count == table->capacity)
	{
		table->capacity = table->capacity != 0 ? table->capacity * 2 : 64;
		table->entries = (LinkEntry*)xrealloc(table->entries, (size_t)table->capacity * sizeof(LinkEntry));
	}
	table->entries[table->count].name = name;
	table->entries[table->count].object = object;
	table->entries[table->count].atom = atom;
	mask = (uint32_t)table->bucket_count - 1u;
	for (slot = name_hash(name) & mask; table->buckets[slot] != 0; slot = (slot + 1u) & mask)
	{
	}
	table->buckets[slot] = table->count + 1;
	table->count += 1;
}

static void table_free(LinkTable* table)
{
	xfree(table->entries);
	xfree(table->buckets);
	memset(table, 0, sizeof(*table));
}

static int from_entry(const LinkTable* table, int entry, LinkTarget* target)
{
	target->object = table->entries[entry].object;
	target->atom = table->entries[entry].atom;
	target->absolute = -1;
	return 1;
}

/* A symbol is what its own object defines, then what a translation unit
   defines, then the runtime's, then the linker's own. The runtime is a
   library, so a definition in the program takes the place of its own. */
static int resolve(Linker* linker, int object, int symbol, LinkTarget* target)
{
	const DosSymbol* entry = &linker->objects[object]->symbols[symbol];
	int found;
	int index;
	int runtime = object == linker->count - 1;
	if (runtime && !entry->is_local)
	{
		found = table_find(&linker->programs, entry->name);
		if (found >= 0) return from_entry(&linker->programs, found, target);
	}
	if (entry->atom >= 0)
	{
		target->object = object;
		target->atom = entry->atom;
		target->absolute = -1;
		return 1;
	}
	found = table_find(&linker->programs, entry->name);
	if (found >= 0) return from_entry(&linker->programs, found, target);
	found = table_find(&linker->library, entry->name);
	if (found >= 0) return from_entry(&linker->library, found, target);
	for (index = 0; index < 4; index += 1)
	{
		if (strcmp(entry->name, absolute_names[index]) == 0)
		{
			target->object = -1;
			target->atom = -1;
			target->absolute = index;
			return 1;
		}
	}
	return 0;
}

static void report_undefined(Linker* linker, const char* name)
{
	int index;
	for (index = 0; index < linker->undefined.count; index += 1)
	{
		if (strcmp((const char*)linker->undefined.data[index], name) == 0) return;
	}
	ptrvec_push(&linker->undefined, (void*)name);
	diag_error(linker->diagnostics, "ddc.dos.undefined-symbol", -1, "undefined reference to '%s'", name);
}

/* Marks what the startup can reach through relocations: nothing else is laid
   out, so a function no call reaches costs nothing. */
static void mark_reachable(Linker* linker, int object, int atom)
{
	IntVec objects;
	IntVec atoms;
	intvec_init(&objects);
	intvec_init(&atoms);
	linker->objects[object]->atoms[atom].reachable = 1;
	intvec_push(&objects, object);
	intvec_push(&atoms, atom);
	while (objects.count > 0)
	{
		int from_object = objects.data[objects.count - 1];
		int from_atom = atoms.data[atoms.count - 1];
		const DosAtom* entry = &linker->objects[from_object]->atoms[from_atom];
		int index;
		objects.count -= 1;
		atoms.count -= 1;
		for (index = 0; index < entry->reloc_count; index += 1)
		{
			LinkTarget target;
			DosAtom* reached;
			if (!resolve(linker, from_object, entry->relocs[index].symbol, &target))
			{
				report_undefined(linker, linker->objects[from_object]->symbols[entry->relocs[index].symbol].name);
				continue;
			}
			if (target.absolute >= 0) continue;
			reached = &linker->objects[target.object]->atoms[target.atom];
			if (reached->reachable) continue;
			reached->reachable = 1;
			intvec_push(&objects, target.object);
			intvec_push(&atoms, target.atom);
		}
	}
	intvec_free(&objects);
	intvec_free(&atoms);
}

void dos_image_init(DosImage* image)
{
	memset(image, 0, sizeof(*image));
	sb_init(&image->image);
	arena_init(&image->names);
}

void dos_image_free(DosImage* image)
{
	sb_free(&image->image);
	xfree(image->functions);
	arena_free(&image->names);
	memset(image, 0, sizeof(*image));
}

/* Sizes stop growing here, far beyond any image that fits, so that adding up
   huge objects cannot wrap round to a total that looks small. */
#define PLACE_LIMIT 0x3fffffff

static int add_size(int total, int size)
{
	return size > PLACE_LIMIT - total ? PLACE_LIMIT : total + size;
}

static int place(DosAtom* atom, int address)
{
	if (atom->align > 1 && address % 2 != 0) address = add_size(address, 1);
	atom->address = address;
	return add_size(address, atom->size);
}

static void put16(StrBuf* image, int at, int value)
{
	image->data[at] = (char)(unsigned char)(value & 0xff);
	image->data[at + 1] = (char)(unsigned char)((value >> 8) & 0xff);
}

int dos_link(DosObject** objects, int count, const DosLinkOptions* options, I86Cpu cpu, Diagnostics* diagnostics,
             DosImage* out)
{
	DosObject runtime;
	Linker linker;
	LinkTarget start;
	const unsigned char nop = 0x90;
	const int exe = options->exe != 0;
	const int header_size = exe ? 32 : 0;
	const int data_guard = exe ? 2 : 0;
	int start_symbol;
	int object;
	int index;
	int address = exe ? 0 : 0x100;
	int code_end;
	int data_para = 0;
	int data_file_base = 0;
	int data_end;
	int bss_start;
	int bss_end;
	int ok = 0;

	memset(&linker, 0, sizeof(linker));
	dos_object_init(&runtime);
	dos_runtime_build(&runtime, cpu, exe);
	linker.count = count + 1;
	linker.objects = (DosObject**)xcalloc((size_t)linker.count, sizeof(DosObject*));
	for (index = 0; index < count; index += 1) linker.objects[index] = objects[index];
	linker.objects[count] = &runtime;
	linker.diagnostics = diagnostics;
	ptrvec_init(&linker.undefined);

	for (object = 0; object < linker.count; object += 1)
	{
		DosObject* entry = linker.objects[object];
		LinkTable* table = object < count ? &linker.programs : &linker.library;
		for (index = 0; index < entry->atom_count; index += 1)
		{
			const DosSymbol* symbol = &entry->symbols[entry->atoms[index].symbol];
			entry->atoms[index].reachable = 0;
			if (symbol->is_local) continue;
			if (table_find(table, symbol->name) >= 0)
			{
				diag_error(diagnostics, "ddc.dos.duplicate-symbol", -1,
				           "'%s' is defined in more than one translation unit", symbol->name);
				continue;
			}
			table_add(table, symbol->name, object, index);
		}
	}
	if (diagnostics->error_count != 0) goto cleanup;

	start_symbol = dos_object_symbol(&runtime, "__ddc_start");
	if (!resolve(&linker, count, start_symbol, &start) || start.absolute >= 0) goto cleanup;
	mark_reachable(&linker, start.object, start.atom);
	if (diagnostics->error_count != 0) goto cleanup;

	/* Trim the startup to what the program actually needs: omit BSS zeroing
	   when nothing lives in BSS, and in an .EXE save the PSP only when
	   __psp() is reached. */
	{
		int zeroed = 0;
		int save_psp = 0;
		for (object = 0; object < linker.count; object += 1)
		{
			for (index = 0; index < linker.objects[object]->atom_count; index += 1)
			{
				const DosAtom* atom = &linker.objects[object]->atoms[index];
				if (atom->reachable && atom->section == DOS_BSS) zeroed = add_size(zeroed, atom->size);
			}
		}
		if (exe)
		{
			int psp_symbol = dos_object_symbol(&runtime, "__ddc_psp");
			int psp_atom = runtime.symbols[psp_symbol].atom;
			if (psp_atom >= 0 && runtime.atoms[psp_atom].reachable) save_psp = 1;
		}
		if (start.object == count && (zeroed == 0 || save_psp))
		{
			StrBuf code;
			I86Asm as;
			sb_init(&code);
			i86_init(&as, cpu);
			if (exe) assemble_exe_startup(&as, zeroed != 0, save_psp);
			else assemble_startup(&as, 0);
			i86_finish(&as, &code);
			set_code(&runtime, start.atom, &code, &as);
			i86_free(&as);
			sb_free(&code);
		}
	}

	/* Place code atoms first (from 100h in .COM, from 0 in .EXE), then data
	   and BSS. In .EXE, data lives in its own segment starting at DS:0002 so
	   no valid C object address is ever zero. */
	address = place(&linker.objects[start.object]->atoms[start.atom], address);
	for (object = 0; object < linker.count; object += 1)
	{
		for (index = 0; index < linker.objects[object]->atom_count; index += 1)
		{
			DosAtom* atom = &linker.objects[object]->atoms[index];
			if (!atom->reachable || atom->section != DOS_TEXT) continue;
			if (object == start.object && index == start.atom) continue;
			address = place(atom, address);
		}
	}
	code_end = address;
	if (exe)
	{
		data_para = (code_end + 15) / 16;
		data_file_base = header_size + data_para * 16;
		address = data_guard;
	}
	for (object = 0; object < linker.count; object += 1)
	{
		for (index = 0; index < linker.objects[object]->atom_count; index += 1)
		{
			DosAtom* atom = &linker.objects[object]->atoms[index];
			if (atom->reachable && atom->section == DOS_DATA) address = place(atom, address);
		}
	}
	data_end = address;
	if (address % 2 != 0) address += 1;
	bss_start = address;
	for (object = 0; object < linker.count; object += 1)
	{
		for (index = 0; index < linker.objects[object]->atom_count; index += 1)
		{
			DosAtom* atom = &linker.objects[object]->atoms[index];
			if (atom->reachable && atom->section == DOS_BSS) address = place(atom, address);
		}
	}
	bss_end = address;
	linker.absolute[0] = (bss_end + options->stack_size + 1) & ~1;
	linker.absolute[2] = bss_start;
	linker.absolute[3] = (bss_end - bss_start + 1) / 2;
	if (exe)
	{
		int data_paras = (linker.absolute[0] + 15) / 16;
		linker.absolute[1] = 0x10 + data_para + data_paras;
		if (code_end > 0xfff0 || linker.absolute[0] > 0xfff0)
		{
			diag_error(diagnostics, "ddc.dos.image-too-large", -1,
			           "the program does not fit the small DOS model (64 KiB code, 64 KiB data): %d bytes of code, "
			           "%d of data, %d zeroed and a %d-byte stack",
			           code_end, data_end - data_guard, bss_end - bss_start, options->stack_size);
			goto cleanup;
		}
	}
	else
	{
		linker.absolute[1] = (linker.absolute[0] + 15) / 16;
		if (linker.absolute[0] > 0xfff0)
		{
			diag_error(diagnostics, "ddc.dos.image-too-large", -1,
			           "the program does not fit one 64 KiB segment: %d bytes of code, %d of data, %d zeroed and a "
			           "%d-byte stack",
			           code_end - 0x100, data_end - code_end, bss_end - bss_start, options->stack_size);
			goto cleanup;
		}
	}

	sb_clear(&out->image);
	if (exe)
	{
		int file_size = data_file_base + data_end;
		int data_paras = (linker.absolute[0] + 15) / 16;
		int min_alloc = data_paras - ((data_end + 15) / 16);
		for (index = 0; index < header_size; index += 1) sb_addch(&out->image, 0);
		for (index = 0; index < data_para * 16; index += 1) sb_addch(&out->image, (char)nop);
		for (index = 0; index < data_end; index += 1) sb_addch(&out->image, 0);
		out->image.data[0] = 'M';
		out->image.data[1] = 'Z';
		put16(&out->image, 0x02, file_size % 512);
		put16(&out->image, 0x04, (file_size + 511) / 512);
		put16(&out->image, 0x06, 0);
		put16(&out->image, 0x08, header_size / 16);
		put16(&out->image, 0x0a, min_alloc);
		put16(&out->image, 0x0c, 0xffff);
		put16(&out->image, 0x0e, data_para);
		put16(&out->image, 0x10, linker.absolute[0]);
		put16(&out->image, 0x12, 0);
		put16(&out->image, 0x14, 0);
		put16(&out->image, 0x16, 0);
		put16(&out->image, 0x18, 0x1c);
		put16(&out->image, 0x1a, 0);
	}
	else
	{
		/* A byte that pads the code to a word boundary is a NOP. */
		for (index = 0x100; index < data_end; index += 1) sb_addch(&out->image, (char)nop);
	}
	for (object = 0; object < linker.count; object += 1)
	{
		for (index = 0; index < linker.objects[object]->atom_count; index += 1)
		{
			const DosAtom* atom = &linker.objects[object]->atoms[index];
			int file_offset;
			if (!atom->reachable || atom->section == DOS_BSS) continue;
			file_offset = exe ? (atom->section == DOS_TEXT ? header_size : data_file_base) + atom->address
			                  : atom->address - 0x100;
			if (atom->bytes.count > 0)
			{
				memcpy(out->image.data + file_offset, atom->bytes.data, atom->bytes.count);
			}
		}
	}
	for (object = 0; object < linker.count; object += 1)
	{
		for (index = 0; index < linker.objects[object]->atom_count; index += 1)
		{
			const DosAtom* atom = &linker.objects[object]->atoms[index];
			int file_base;
			int reloc;
			if (!atom->reachable || atom->section == DOS_BSS) continue;
			file_base = exe ? (atom->section == DOS_TEXT ? header_size : data_file_base) : -0x100;
			for (reloc = 0; reloc < atom->reloc_count; reloc += 1)
			{
				const DosReloc* entry = &atom->relocs[reloc];
				LinkTarget target;
				int site = atom->address + entry->offset;
				int value;
				if (!resolve(&linker, object, entry->symbol, &target)) continue;
				value = target.absolute >= 0 ? linker.absolute[target.absolute]
				                             : linker.objects[target.object]->atoms[target.atom].address;
				value += entry->addend;
				if (entry->kind == I86_FIX_REL16) value -= site + 2;
				put16(&out->image, file_base + site, value);
			}
		}
	}

	out->code_size = exe ? code_end : code_end - 0x100;
	out->data_size = exe ? data_end - data_guard : data_end - code_end;
	out->bss_size = bss_end - bss_start;
	out->stack_top = linker.absolute[0];
	xfree(out->functions);
	out->functions = NULL;
	out->function_count = 0;
	for (object = 0; object < linker.count; object += 1)
	{
		for (index = 0; index < linker.objects[object]->atom_count; index += 1)
		{
			const DosAtom* atom = &linker.objects[object]->atoms[index];
			int at;
			if (!atom->reachable || atom->section != DOS_TEXT) continue;
			out->functions = (DosFunctionSize*)xrealloc(out->functions,
			                                            sizeof(DosFunctionSize) * (size_t)(out->function_count + 1));
			/* In address order: the startup comes first though the runtime's
			   object is last. */
			for (at = out->function_count; at > 0 && out->functions[at - 1].address > atom->address; at -= 1)
			{
				out->functions[at] = out->functions[at - 1];
			}
			out->functions[at].name = arena_strdup(&out->names, linker.objects[object]->symbols[atom->symbol].name);
			out->functions[at].address = atom->address;
			out->functions[at].size = atom->size;
			out->function_count += 1;
		}
	}
	ok = 1;

cleanup:
	if (!ok)
	{
		xfree(out->functions);
		out->functions = NULL;
		out->function_count = 0;
	}
	table_free(&linker.programs);
	table_free(&linker.library);
	ptrvec_free(&linker.undefined);
	xfree(linker.objects);
	dos_object_free(&runtime);
	return ok;
}
