/* The DOS target: the bytes the 16-bit encoder writes, how branches are laid
   out, the data model, and the library interface in include/ddc.h compiling
   programs held in memory. */
#include "ddc.h"
#include "i86_encode.h"
#include "opt.h"
#include "target.h"
#include "type.h"
#include "util.h"

#include <stdio.h>
#include <string.h>

static int failures;
static int checks;

static void check(int condition, const char* what)
{
	checks += 1;
	if (condition) return;
	failures += 1;
	printf("FAIL DOS: %s\n", what);
}

/* Finishes the assembly, compares what it wrote and starts a fresh one. */
static void expect(I86Asm* as, const char* expected, size_t size, const char* name)
{
	StrBuf out;
	I86Cpu cpu = as->cpu;
	int ok;
	sb_init(&out);
	ok = i86_finish(as, &out);
	checks += 1;
	if (!ok || out.count != size || (size > 0 && memcmp(out.data, expected, size) != 0))
	{
		size_t index;
		failures += 1;
		printf("FAIL DOS encoding: %s:", name);
		for (index = 0; index < out.count; index += 1) printf(" %02X", (unsigned char)out.data[index]);
		printf("%s\n", ok ? "" : " (refused)");
	}
	sb_free(&out);
	i86_free(as);
	i86_init(as, cpu);
}

/* Expects the assembly to be refused, as an instruction the processor lacks
   or a branch that cannot reach is. */
static void expect_refused(I86Asm* as, const char* name)
{
	StrBuf out;
	I86Cpu cpu = as->cpu;
	sb_init(&out);
	check(!i86_finish(as, &out), name);
	sb_free(&out);
	i86_free(as);
	i86_init(as, cpu);
}

static void nops(I86Asm* as, int count)
{
	int index;
	for (index = 0; index < count; index += 1) i86_byte(as, 0x90);
}

static void move_tests(I86Asm* as)
{
	I86Operand a;
	I86Operand b;
	i86_mov(as, 2, i86_reg(&a, I86_AX), i86_reg(&b, I86_BX));
	expect(as, "\x89\xd8", 2, "mov ax,bx");
	i86_mov(as, 2, i86_reg(&a, I86_CX), i86_mem(&b, I86_BP, I86_NOREG, -2));
	expect(as, "\x8b\x4e\xfe", 3, "mov cx,[bp-2]");
	i86_mov(as, 2, i86_mem(&a, I86_BX, I86_SI, 0x1234), i86_reg(&b, I86_AX));
	expect(as, "\x89\x80\x34\x12", 4, "mov [bx+si+1234h],ax");
	i86_mov(as, 1, i86_reg(&a, I86_AL), i86_mem(&b, I86_BX, I86_NOREG, 0));
	expect(as, "\x8a\x07", 2, "mov al,[bx]");
	i86_mov(as, 2, i86_reg(&a, I86_AX), i86_mem(&b, I86_BP, I86_NOREG, 0));
	expect(as, "\x8b\x46\x00", 3, "mov ax,[bp] needs a displacement");
	i86_mov(as, 2, i86_reg(&a, I86_AX), i86_mem(&b, I86_BX, I86_DI, 0));
	expect(as, "\x8b\x01", 2, "mov ax,[bx+di]");
	i86_mov(as, 2, i86_reg(&a, I86_AX), i86_mem(&b, I86_SI, I86_BP, 300));
	expect(as, "\x8b\x82\x2c\x01", 4, "mov ax,[bp+si+300]");
	i86_mov(as, 2, i86_mem(&a, I86_BP, I86_NOREG, 4), i86_imm(&b, 5));
	expect(as, "\xc7\x46\x04\x05\x00", 5, "mov word [bp+4],5");
	i86_mov(as, 1, i86_mem(&a, I86_DI, I86_NOREG, 0), i86_imm(&b, 7));
	expect(as, "\xc6\x05\x07", 3, "mov byte [di],7");
	i86_mov(as, 2, i86_reg(&a, I86_AX), i86_imm(&b, 0x1234));
	expect(as, "\xb8\x34\x12", 3, "mov ax,1234h");
	i86_mov(as, 1, i86_reg(&a, I86_CL), i86_imm(&b, 7));
	expect(as, "\xb1\x07", 2, "mov cl,7");
	i86_mov(as, 2, i86_reg(&a, I86_AX), i86_mem(&b, I86_NOREG, I86_NOREG, 0x1234));
	expect(as, "\xa1\x34\x12", 3, "mov ax,[1234h] is the accumulator's form");
	i86_mov(as, 1, i86_mem(&a, I86_NOREG, I86_NOREG, 0x1234), i86_reg(&b, I86_AL));
	expect(as, "\xa2\x34\x12", 3, "mov [1234h],al");
	i86_mov(as, 2, i86_reg(&a, I86_DX), i86_mem(&b, I86_NOREG, I86_NOREG, 0x1234));
	expect(as, "\x8b\x16\x34\x12", 4, "mov dx,[1234h]");
	i86_lea(as, I86_AX, i86_mem(&b, I86_BP, I86_NOREG, -8));
	expect(as, "\x8d\x46\xf8", 3, "lea ax,[bp-8]");
	i86_xchg(as, 2, I86_AX, i86_reg(&b, I86_BX));
	expect(as, "\x93", 1, "xchg ax,bx");
	i86_mov_from_segment(as, I86_AX, I86_CS);
	expect(as, "\x8c\xc8", 2, "mov ax,cs");
	i86_mov_to_segment(as, I86_DS, I86_AX);
	i86_mov_to_segment(as, I86_ES, I86_AX);
	expect(as, "\x8e\xd8\x8e\xc0", 4, "mov ds,ax; mov es,ax");
	i86_mov_to_segment(as, I86_CS, I86_AX);
	expect_refused(as, "mov cs,ax is refused");
	i86_push(as, i86_reg(&a, I86_AX));
	i86_push(as, i86_mem(&a, I86_BP, I86_NOREG, 4));
	i86_pop(as, i86_reg(&a, I86_CX));
	expect(as, "\x50\xff\x76\x04\x59", 5, "push ax; push [bp+4]; pop cx");
	i86_push(as, i86_imm(&a, 5));
	expect_refused(as, "push 5 on an 8086");
	i86_interrupt(as, 0x21);
	expect(as, "\xcd\x21", 2, "int 21h");
}

static void arithmetic_tests(I86Asm* as)
{
	I86Operand a;
	I86Operand b;
	i86_alu(as, I86_ADD, 2, i86_reg(&a, I86_AX), i86_imm(&b, 5));
	expect(as, "\x83\xc0\x05", 3, "add ax,5 sign-extends a byte");
	i86_alu(as, I86_ADD, 2, i86_reg(&a, I86_AX), i86_imm(&b, 1000));
	expect(as, "\x05\xe8\x03", 3, "add ax,1000 is the accumulator's form");
	i86_alu(as, I86_ADD, 2, i86_reg(&a, I86_CX), i86_imm(&b, 200));
	expect(as, "\x81\xc1\xc8\x00", 4, "add cx,200");
	i86_alu(as, I86_SUB, 2, i86_reg(&a, I86_SP), i86_imm(&b, 10));
	expect(as, "\x83\xec\x0a", 3, "sub sp,10");
	i86_alu(as, I86_CMP, 1, i86_mem(&a, I86_BX, I86_NOREG, 0), i86_imm(&b, 0));
	expect(as, "\x80\x3f\x00", 3, "cmp byte [bx],0");
	i86_alu(as, I86_ADC, 2, i86_reg(&a, I86_DX), i86_mem(&b, I86_BP, I86_NOREG, 6));
	expect(as, "\x13\x56\x06", 3, "adc dx,[bp+6]");
	i86_alu(as, I86_AND, 2, i86_reg(&a, I86_BX), i86_imm(&b, 0xff));
	expect(as, "\x81\xe3\xff\x00", 4, "and bx,0ffh cannot sign-extend a byte");
	i86_alu(as, I86_SBB, 2, i86_reg(&a, I86_AX), i86_reg(&b, I86_AX));
	expect(as, "\x19\xc0", 2, "sbb ax,ax");
	i86_test(as, 2, i86_reg(&a, I86_AX), i86_reg(&b, I86_AX));
	expect(as, "\x85\xc0", 2, "test ax,ax");
	i86_unary(as, I86_NEG, 2, i86_reg(&a, I86_DX));
	i86_unary(as, I86_NOT, 2, i86_mem(&a, I86_BP, I86_NOREG, -4));
	i86_unary(as, I86_MUL, 2, i86_reg(&a, I86_BX));
	i86_unary(as, I86_IDIV, 2, i86_reg(&a, I86_CX));
	expect(as, "\xf7\xda\xf7\x56\xfc\xf7\xe3\xf7\xf9", 9, "neg dx; not word [bp-4]; mul bx; idiv cx");
	i86_incdec(as, 0, 2, i86_reg(&a, I86_SI));
	i86_incdec(as, 1, 2, i86_reg(&a, I86_DI));
	i86_incdec(as, 0, 1, i86_mem(&a, I86_BX, I86_NOREG, 0));
	expect(as, "\x46\x4f\xfe\x07", 4, "inc si; dec di; inc byte [bx]");
	i86_shift(as, I86_SHL, 2, i86_reg(&a, I86_AX), 1);
	i86_shift(as, I86_SAR, 2, i86_reg(&a, I86_DX), I86_SHIFT_CL);
	i86_shift(as, I86_RCL, 2, i86_reg(&a, I86_BX), 1);
	expect(as, "\xd1\xe0\xd3\xfa\xd1\xd3", 6, "shl ax,1; sar dx,cl; rcl bx,1");
	i86_shift(as, I86_SHL, 2, i86_reg(&a, I86_AX), 5);
	expect_refused(as, "shl ax,5 on an 8086");
}

static void processor_386_tests(I86Asm* as)
{
	I86Operand a;
	I86Operand b;
	i86_shift(as, I86_SHL, 2, i86_reg(&a, I86_AX), 5);
	expect(as, "\xc1\xe0\x05", 3, "386: shl ax,5");
	i86_push(as, i86_imm(&a, 5));
	i86_push(as, i86_imm(&a, 0x1234));
	expect(as, "\x6a\x05\x68\x34\x12", 5, "386: push 5; push 1234h");
	i86_extend(as, 0, I86_AX, i86_mem(&b, I86_BX, I86_NOREG, 0));
	i86_extend(as, 1, I86_CX, i86_reg(&b, I86_DL));
	expect(as, "\x0f\xb6\x07\x0f\xbe\xca", 6, "386: movzx ax,byte [bx]; movsx cx,dl");
	i86_set(as, I86_L, i86_reg(&a, I86_AL));
	expect(as, "\x0f\x9c\xc0", 3, "386: setl al");
	i86_imul_immediate(as, I86_CX, i86_reg(&b, I86_DX), 10);
	i86_imul_register(as, I86_AX, i86_reg(&b, I86_BX));
	expect(as, "\x6b\xca\x0a\x0f\xaf\xc3", 6, "386: imul cx,dx,10; imul ax,bx");
	i86_double_shift(as, 0, i86_reg(&a, I86_BX), I86_AX, 4);
	expect(as, "\x0f\xa4\xc3\x04", 4, "386: shld bx,ax,4");
}

static void fixup_tests(void)
{
	I86Asm as;
	I86Operand a;
	I86Operand b;
	StrBuf out;
	sb_init(&out);
	i86_init(&as, I86_CPU_8086);
	i86_byte(&as, 0x90);
	i86_mov(&as, 2, i86_reg(&a, I86_AX), i86_imm_symbol(&b, "table", 2));
	i86_call(&as, "helper");
	check(i86_finish(&as, &out) && out.count == 7, "a symbol's address and a call are fields for the linker");
	check(as.fixup_count == 2 && as.fixups[0].offset == 2 && as.fixups[0].kind == I86_FIX_ABS16 &&
	          as.fixups[0].addend == 2 && strcmp(as.fixups[0].symbol, "table") == 0,
	      "an absolute fixup records its field and addend");
	check(as.fixup_count == 2 && as.fixups[1].offset == 5 && as.fixups[1].kind == I86_FIX_REL16 &&
	          strcmp(as.fixups[1].symbol, "helper") == 0,
	      "a call's fixup is relative");
	check(out.count == 7 && (unsigned char)out.data[4] == 0xe8 && out.data[5] == 0 && out.data[6] == 0,
	      "the linker's fields start as zero");
	sb_free(&out);
	i86_free(&as);
}

static void branch_tests(void)
{
	static const unsigned char over_8086[] = {0x75, 0x03, 0xe9, 0xc8, 0x00};
	static const unsigned char near_386[] = {0x0f, 0x84, 0xc8, 0x00};
	static const unsigned char back_near[] = {0xe9, 0x35, 0xff};
	I86Asm as;
	char expected[260];
	int label;
	int other;

	i86_init(&as, I86_CPU_8086);
	label = i86_label(&as);
	i86_jump_if(&as, I86_E, label);
	nops(&as, 3);
	i86_bind(&as, label);
	i86_byte(&as, 0xc3);
	expect(&as, "\x74\x03\x90\x90\x90\xc3", 6, "a conditional branch in reach is short");

	/* Out of reach, an 8086 branches over a near jump on the opposite
	   condition; a 386 has the near form. */
	label = i86_label(&as);
	i86_jump_if(&as, I86_E, label);
	nops(&as, 200);
	i86_bind(&as, label);
	memcpy(expected, over_8086, sizeof(over_8086));
	memset(expected + 5, 0x90, 200);
	expect(&as, expected, 205, "8086: a far conditional branch is a short one over a jump");
	i86_free(&as);
	i86_init(&as, I86_CPU_386);
	label = i86_label(&as);
	i86_jump_if(&as, I86_E, label);
	nops(&as, 200);
	i86_bind(&as, label);
	memcpy(expected, near_386, sizeof(near_386));
	memset(expected + 4, 0x90, 200);
	expect(&as, expected, 204, "386: a far conditional branch is 0F 84");
	i86_free(&as);
	i86_init(&as, I86_CPU_8086);

	label = i86_label(&as);
	i86_bind(&as, label);
	i86_byte(&as, 0x90);
	i86_jump(&as, label);
	expect(&as, "\x90\xeb\xfd", 3, "a jump back in reach is short");
	label = i86_label(&as);
	i86_bind(&as, label);
	nops(&as, 200);
	i86_jump(&as, label);
	memset(expected, 0x90, 200);
	memcpy(expected + 200, back_near, sizeof(back_near));
	expect(&as, expected, 203, "a jump out of reach is near");

	label = i86_label(&as);
	i86_jump(&as, label);
	i86_bind(&as, label);
	i86_byte(&as, 0xc3);
	expect(&as, "\xc3", 1, "a jump to the next instruction goes");

	label = i86_label(&as);
	other = i86_label(&as);
	i86_jump_if(&as, I86_E, label);
	i86_jump(&as, other);
	i86_bind(&as, label);
	i86_byte(&as, 0x90);
	i86_bind(&as, other);
	i86_byte(&as, 0xc3);
	expect(&as, "\x75\x01\x90\xc3", 4, "a branch over a jump is the opposite branch");

	label = i86_label(&as);
	other = i86_label(&as);
	i86_jump(&as, label);
	i86_byte(&as, 0x90);
	i86_bind(&as, label);
	i86_jump(&as, other);
	nops(&as, 3);
	i86_bind(&as, other);
	i86_byte(&as, 0xc3);
	expect(&as, "\xeb\x06\x90\xeb\x03\x90\x90\x90\xc3", 9, "a jump to a jump goes to its target");

	label = i86_label(&as);
	i86_bind(&as, label);
	nops(&as, 200);
	i86_short_branch(&as, 0xe2, label);
	expect_refused(&as, "a LOOP out of reach");
	label = i86_label(&as);
	i86_jump(&as, label);
	expect_refused(&as, "a branch to a label never bound");
	i86_free(&as);
}

static void data_model_tests(void)
{
	TargetKind previous = target_kind();
	Arena arena;
	arena_init(&arena);
	target_select(TARGET_DOS);
	check(type_char()->size == 1 && !type_char()->is_unsigned, "DOS: char is a signed byte");
	check(type_short()->size == 2 && type_int()->size == 2 && type_long()->size == 4 && type_llong()->size == 8,
	      "DOS: short and int 16 bits, long 32, long long 64");
	check(type_pointer_to(&arena, type_char())->size == 2 && type_size_t()->size == 2 && type_ptrdiff_t()->size == 2 &&
	          type_size_t()->is_unsigned,
	      "DOS: near pointers, size_t and ptrdiff_t are 16 bits");
	check(type_long()->align == 2 && type_llong()->align == 2, "DOS: nothing aligns past a word");
	check(type_promote(type_ushort())->is_unsigned && type_promote(type_ushort())->size == 2,
	      "DOS: unsigned short promotes to unsigned int");
	check(!type_promote(type_uchar())->is_unsigned && type_promote(type_uchar())->size == 2,
	      "DOS: unsigned char promotes to int");
	check(!type_usual_arithmetic(type_long(), type_uint())->is_unsigned, "DOS: long holds every unsigned int");
	check(type_usual_arithmetic(type_int(), type_uint())->is_unsigned, "DOS: int meets unsigned int as unsigned");
	target_select(TARGET_WIN64);
	check(type_int()->size == 4 && type_long()->size == 4 && type_pointer_to(&arena, type_char())->size == 8 &&
	          type_size_t()->size == 8,
	      "Win64 comes back as LLP64");
	target_select(previous);
	arena_free(&arena);
}

/* ------------------------------------------------------------ the library */

typedef struct
{
	DdcSources base;
	const char* const* names;
	const char* const* texts;
	int count;
	int asked;
} MemorySources;

/* A file system that, like DOS's, ignores case. */
static int same_name(const char* left, const char* right)
{
	for (;; left += 1, right += 1)
	{
		char a = *left >= 'A' && *left <= 'Z' ? (char)(*left - 'A' + 'a') : *left;
		char b = *right >= 'A' && *right <= 'Z' ? (char)(*right - 'A' + 'a') : *right;
		if (a != b) return 0;
		if (a == '\0') return 1;
	}
}

static int load_memory(DdcSources* self, const char* path, const void** bytes, size_t* size)
{
	MemorySources* sources = (MemorySources*)self;
	int index;
	sources->asked += 1;
	for (index = 0; index < sources->count; index += 1)
	{
		if (!same_name(sources->names[index], path)) continue;
		*bytes = sources->texts[index];
		*size = strlen(sources->texts[index]);
		return 1;
	}
	return 0;
}

static void memory_sources(MemorySources* sources, const char* const* names, const char* const* texts, int count)
{
	sources->base.load = load_memory;
	sources->names = names;
	sources->texts = texts;
	sources->count = count;
	sources->asked = 0;
}

/* Compiles one unit called main.c and returns whether it built. */
static int compile_one(const char* text, const DdcDosOptions* options, DdcDosResult* result)
{
	MemorySources sources;
	const char* names[1];
	const char* texts[1];
	const char* units[1];
	names[0] = "main.c";
	texts[0] = text;
	units[0] = "main.c";
	memory_sources(&sources, names, texts, 1);
	return ddc_dos_compile(units, 1, &sources.base, options, result);
}

static int mentions(const char* text, const char* needle)
{
	return text != NULL && strstr(text, needle) != NULL;
}

static void library_tests(void)
{
	static const char* const names[] = {"main.c", "inc/lib.h", "other.c"};
	static const char* const texts[] =
		{"#include \"lib.h\"\n#include <lib.h>\n#include \"LIB.H\"\n"
	     "#ifndef __DOS__\n#error not DOS\n#endif\n"
	     "static_assert(sizeof(int) == 2 && sizeof(long) == 4 && sizeof(long long) == 8 && sizeof(void*) == 2);\n"
	     "static_assert(sizeof(40000) == 4 && sizeof(40000u) == 2 && sizeof(0x8000) == 2);\n"
	     "static_assert((unsigned short)65535 + 1 == 0 && !(-1 < 0u) && -1L < 0u);\n"
	     "struct packed { char c; int i; long l; };\n"
	     "struct aligned { char c; alignas(2) int i; };\n"
	     "static_assert(sizeof(struct packed) == 7 && alignof(struct packed) == 1 && sizeof(struct aligned) == 4);\n"
	     "static_assert((long)(1.02 * 65536) == 66846L);\n"
	     "int twice(int value);\n"
	     "int main(void) { return twice(ANSWER) + helper(); }\n",
	     "#pragma once\nstatic int helper(void) { return 0; }\n", "int twice(int value) { return 2 * value; }\n"};
	static const char* const units[] = {"main.c", "other.c"};
	static const char* const includes[] = {"inc"};
	static const char* const defines[] = {"ANSWER=21"};
	MemorySources sources;
	DdcDosOptions options;
	DdcDosResult first;
	DdcDosResult second;
	DdcDosResult result;
	int index;
	int ordered = 1;
	int has_main = 0;

	ddc_dos_options_init(&options);
	check(options.optimisation == 2 && options.cpu == DDC_CPU_8086 && options.stack_size == 2048,
	      "the library's defaults: -O2, the 8086 and a 2048-byte stack");
	options.include_dirs = includes;
	options.include_dir_count = 1;
	options.defines = defines;
	options.define_count = 1;
	memory_sources(&sources, names, texts, 3);
	ddc_dos_compile(units, 2, &sources.base, &options, &first);
	check(first.ok && first.error_count == 0, "two units, an include directory and a define build");
	if (!first.ok) printf("%s", first.diagnostics);
	check(first.image_size > 0 && first.image[0] == 0xbc, "the image starts with the startup's MOV SP");
	check(first.stack_top % 2 == 0 && first.stack_top >= 0x100 + (int)first.image_size + first.bss_size + 2048,
	      "the stack sits above the image and its zeroed storage");
	for (index = 0; index < first.function_count; index += 1)
	{
		if (index > 0 && first.functions[index].address < first.functions[index - 1].address) ordered = 0;
		if (strcmp(first.functions[index].name, "main") == 0) has_main = 1;
	}
	check(first.function_count >= 3 && strcmp(first.functions[0].name, "__ddc_start") == 0 &&
	          first.functions[0].address == 0x100 && ordered && has_main,
	      "the function list starts with the startup at 100h, in address order");

	memory_sources(&sources, names, texts, 3);
	ddc_dos_compile(units, 2, &sources.base, &options, &second);
	check(second.ok && second.image_size == first.image_size &&
	          memcmp(second.image, first.image, first.image_size) == 0,
	      "compiling again in the same process gives the same image");
	ddc_dos_result_free(&second);

	options.stack_size = 4096;
	memory_sources(&sources, names, texts, 3);
	ddc_dos_compile(units, 2, &sources.base, &options, &second);
	check(second.ok && second.stack_top == first.stack_top + 2048, "the stack size moves the top of the stack");
	ddc_dos_result_free(&second);
	options.cpu = DDC_CPU_386;
	memory_sources(&sources, names, texts, 3);
	ddc_dos_compile(units, 2, &sources.base, &options, &second);
	check(second.ok, "the same units build for the 386");
	ddc_dos_result_free(&second);
	ddc_dos_result_free(&first);

	ddc_dos_options_init(&options);
	options.emit_ir = 1;
	check(compile_one("int main(void) { return 7; }\n", &options, &result) && mentions(result.ir, "func main") &&
	          result.image == NULL,
	      "emit_ir returns the optimised IR and links nothing");
	ddc_dos_result_free(&result);

	ddc_dos_options_init(&options);
	check(compile_one("int main(void) { return 42; }\n", &options, &result) && result.function_count == 2 &&
	          result.bss_size == 0 && result.data_size == 0,
	      "a program that calls nothing gets only the startup from the runtime");
	ddc_dos_result_free(&result);

	check(!compile_one("alignas(4) int word;\nint main(void) { return word; }\n", &options, &result) &&
	          mentions(result.diagnostics_json, "\"ddc.limit.over-alignment\""),
	      "DOS aligns nothing past a word");
	ddc_dos_result_free(&result);

	check(!compile_one("int missing(void);\nint main(void) { return missing(); }\n", &options, &result) &&
	          mentions(result.diagnostics_json, "\"ddc.dos.undefined-symbol\"") &&
	          mentions(result.diagnostics, "missing"),
	      "an undefined function is a link error");
	ddc_dos_result_free(&result);

	check(!compile_one("double scale;\nint main(void) { scale = 1.5; return 0; }\n", &options, &result) &&
	          mentions(result.diagnostics_json, "\"ddc.limit.floating-point\""),
	      "floating point at run time is refused");
	ddc_dos_result_free(&result);

	check(!compile_one("struct pair { int a; int b; };\nint first(struct pair p) { return p.a; }\n"
	                   "int main(void) { return 0; }\n",
	                   &options, &result) &&
	          mentions(result.diagnostics_json, "\"ddc.limit.aggregate-argument\"") &&
	          mentions(result.diagnostics, "main.c(2,") && !mentions(result.diagnostics, "internal"),
	      "a function taking a structure by value is refused where it is defined");
	ddc_dos_result_free(&result);

	check(!compile_one("struct pair { int a; int b; };\n"
	                   "struct pair make(void) { struct pair p; p.a = 1; p.b = 2; return p; }\n"
	                   "int main(void) { return 0; }\n",
	                   &options, &result) &&
	          mentions(result.diagnostics_json, "\"ddc.limit.aggregate-return\""),
	      "a function returning a structure by value is refused where it is defined");
	ddc_dos_result_free(&result);

	check(!compile_one("char big[65000];\nint main(void) { return big[0]; }\n", &options, &result) &&
	          mentions(result.diagnostics_json, "\"ddc.dos.image-too-large\""),
	      "a program that does not fit 64 KiB is refused");
	ddc_dos_result_free(&result);

	/* Small-model MZ .EXE: separate 64 KiB code and data segments. */
	{
		DdcDosOptions exe_options;
		ddc_dos_options_init(&exe_options);
		exe_options.format = DDC_DOS_EXE;
		check(compile_one("int main(void) { return 42; }\n", &exe_options, &result) && result.ok &&
		          result.image_size >= 34 && result.image[0] == 'M' && result.image[1] == 'Z' &&
		          result.data_size == 0 && result.bss_size == 0 && result.function_count == 2 &&
		          strcmp(result.functions[0].name, "__ddc_start") == 0 && result.functions[0].address == 0,
		      "small-model .EXE produces an MZ image starting at CS:0000 with no BSS");
		ddc_dos_result_free(&result);

		check(compile_one("char big[60000];\nint main(void) { return big[0]; }\n", &exe_options, &result) &&
		          result.ok && result.image[0] == 'M' && result.image[1] == 'Z' && result.bss_size == 60000 &&
		          result.image_size < 1024,
		      "a 60 KiB BSS fits small-model .EXE without inflating the file");
		ddc_dos_result_free(&result);

		check(compile_one("int main(void) { return (int)__psp(); }\n", &exe_options, &result) && result.ok &&
		          result.bss_size == 2,
		      "__psp() pulls in the 2-byte PSP storage in an .EXE");
		ddc_dos_result_free(&result);

		check(!compile_one("char huge[65000];\nint main(void) { return huge[0]; }\n", &exe_options, &result) &&
		          mentions(result.diagnostics_json, "\"ddc.dos.image-too-large\""),
		      "an .EXE whose data and stack exceed 64 KiB is still refused");
		ddc_dos_result_free(&result);
	}

	check(!compile_one("int x;\nchar c = (char)&x;\nint main(void) { return c; }\n", &options, &result) &&
	          mentions(result.diagnostics_json, "\"ddc.dos.invalid-relocation\""),
	      "an address does not fit a byte of initialised data");
	ddc_dos_result_free(&result);

	check(!compile_one("int main(void) { int local = 0; return *__args(local); }\n", &options, &result) &&
	          mentions(result.diagnostics_json, "\"ddc.sema.invalid-args-builtin\""),
	      "__args takes a parameter of its own function");
	ddc_dos_result_free(&result);

	check(!compile_one("int main(void) { return 0 }\n", &options, &result) && result.error_count == 1 &&
	          mentions(result.diagnostics, "main.c(1,"),
	      "a syntax error comes back as text naming the file");
	ddc_dos_result_free(&result);

	{
		static const char* const duplicate_names[] = {"a.c", "b.c"};
		static const char* const duplicate_texts[] = {"int value = 1;\nint main(void) { return value; }\n",
		                                              "int value = 2;\n"};
		memory_sources(&sources, duplicate_names, duplicate_texts, 2);
		check(!ddc_dos_compile(duplicate_names, 2, &sources.base, &options, &result) &&
		          mentions(result.diagnostics_json, "\"ddc.dos.duplicate-symbol\""),
		      "a name defined by two units is a link error");
		ddc_dos_result_free(&result);
	}

	{
		static const char* const missing[] = {"absent.c"};
		memory_sources(&sources, names, texts, 0);
		check(!ddc_dos_compile(missing, 1, &sources.base, &options, &result) &&
		          mentions(result.diagnostics, "cannot open 'absent.c'") && sources.asked == 1,
		      "a source the caller cannot supply is an error, not a file opened");
		ddc_dos_result_free(&result);
	}

	{
		static const char* const single[] = {"main.c"};
		static const char* const single_text[] = {"int helper(int x) { return x + 1; }\n"
		                                          "int main(void) { return helper(41); }\n"};
		static const size_t fail_points[] = {1, 2, 3, 5, 10, 20, 40, 80, 160, 320};
		TargetKind saved_target = target_kind();
		DdcDosResult baseline;
		int oom_hits = 0;
		size_t point;

		target_select(TARGET_WIN64);
		memory_sources(&sources, single, single_text, 1);
		check(!ddc_dos_compile(single, 1, &sources.base, &options, NULL) && target_kind() == TARGET_WIN64,
		      "ddc_dos_compile rejects a NULL result pointer without crashing or changing target");
		ddc_dos_result_free(NULL);

		check(ddc_dos_compile(single, 1, &sources.base, &options, &baseline) && baseline.image_size > 0,
		      "baseline compilation succeeds before OOM fault injection");

		for (point = 0; point < sizeof(fail_points) / sizeof(fail_points[0]); point += 1)
		{
			int ok;
			memory_sources(&sources, single, single_text, 1);
			util_fail_allocation_after(fail_points[point]);
			ok = ddc_dos_compile(single, 1, &sources.base, &options, &result);
			util_fail_allocation_after(0);
			if (!ok)
			{
				oom_hits += 1;
				check(!result.ok && result.error_count == 1 && result.image == NULL && result.functions == NULL &&
				          result.ir == NULL && mentions(result.diagnostics, "out of memory") &&
				          mentions(result.diagnostics_json, "out of memory") && target_kind() == TARGET_WIN64,
				      "simulated OOM returns an error result cleanly and restores target");
			}
			ddc_dos_result_free(&result);
		}
		check(oom_hits >= 4, "simulated OOM triggered across multiple compilation stages");

		memory_sources(&sources, single, single_text, 1);
		check(ddc_dos_compile(single, 1, &sources.base, &options, &result) && result.ok &&
		          result.image_size == baseline.image_size &&
		          memcmp(result.image, baseline.image, baseline.image_size) == 0 && target_kind() == TARGET_WIN64,
		      "subsequent compilation succeeds with identical output after OOM recovery");
		ddc_dos_result_free(&result);
		ddc_dos_result_free(&baseline);
		target_select(saved_target);
	}

	{
		TargetKind saved_target = target_kind();
		OptOptions opt;
		static const char* const sc_name[] = {"sc.c"};
		static const char* const sc_text[] = {
			"int pick(int a, int b) { return a > 0 && b < 10; }\n"
			"int main(void) { return pick(1, 2); }\n",
		};
		DdcDosOptions ir_options;

		target_select(TARGET_DOS);
		opt_defaults(&opt, 2);
		check(!opt.if_convert, "opt_defaults disables if_convert on TARGET_DOS");
		target_select(TARGET_WIN64);
		opt_defaults(&opt, 2);
		check(opt.if_convert != 0, "opt_defaults enables if_convert on TARGET_WIN64");
		target_select(saved_target);

		ddc_dos_options_init(&ir_options);
		ir_options.emit_ir = 1;
		memory_sources(&sources, sc_name, sc_text, 1);
		check(ddc_dos_compile(sc_name, 1, &sources.base, &ir_options, &result) && result.ir != NULL &&
		          !mentions(result.ir, "select "),
		      "DOS -O2 keeps short-circuit branches instead of emitting IR_SELECT");
		ddc_dos_result_free(&result);
	}
}

int run_dos_tests(void)
{
	I86Asm as;
	i86_init(&as, I86_CPU_8086);
	move_tests(&as);
	arithmetic_tests(&as);
	i86_free(&as);
	i86_init(&as, I86_CPU_386);
	processor_386_tests(&as);
	i86_free(&as);
	fixup_tests();
	branch_tests();
	data_model_tests();
	library_tests();
	printf("DOS target: %d checks, %d failures\n", checks, failures);
	return failures;
}
