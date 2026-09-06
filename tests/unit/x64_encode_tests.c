#include "x64_encode.h"

#include <stdio.h>
#include <string.h>

static int failures;
static int checks;

static void expect(X64Encoder* encoder, const char* expected, size_t size, const char* name)
{
	checks += 1;
	if (encoder->failed || encoder->bytes->count != size || memcmp(encoder->bytes->data, expected, size) != 0)
	{
		printf("FAIL x64 encoding: %s\n", name);
		failures += 1;
	}
	sb_clear(encoder->bytes);
}

static void sse_register_tests(X64Encoder* encoder)
{
	xe_sse_move(encoder, 0, 1);
	expect(encoder, "\x0f\x28\xc1", 3, "movaps xmm0,xmm1");
	xe_sse_move(encoder, 9, 2);
	expect(encoder, "\x44\x0f\x28\xca", 4, "movaps xmm9,xmm2");
	xe_sse_move(encoder, 3, 12);
	expect(encoder, "\x41\x0f\x28\xdc", 4, "movaps xmm3,xmm12");
	xe_sse_move(encoder, 15, 8);
	expect(encoder, "\x45\x0f\x28\xf8", 4, "movaps xmm15,xmm8");
	xe_sse_move(encoder, 6, 7);
	expect(encoder, "\x0f\x28\xf7", 3, "movaps xmm6,xmm7 without byte-register REX");

	xe_sse_binary(encoder, XE_FADD, 4, 0, 1);
	expect(encoder, "\xf3\x0f\x58\xc1", 4, "addss xmm0,xmm1");
	xe_sse_binary(encoder, XE_FADD, 8, 9, 10);
	expect(encoder, "\xf2\x45\x0f\x58\xca", 5, "addsd xmm9,xmm10 without REX.W");
	xe_sse_binary(encoder, XE_FSUB, 4, 12, 3);
	expect(encoder, "\xf3\x44\x0f\x5c\xe3", 5, "subss xmm12,xmm3");
	xe_sse_binary(encoder, XE_FSUB, 8, 2, 13);
	expect(encoder, "\xf2\x41\x0f\x5c\xd5", 5, "subsd xmm2,xmm13");
	xe_sse_binary(encoder, XE_FMUL, 4, 15, 8);
	expect(encoder, "\xf3\x45\x0f\x59\xf8", 5, "mulss xmm15,xmm8");
	xe_sse_binary(encoder, XE_FMUL, 8, 6, 7);
	expect(encoder, "\xf2\x0f\x59\xf7", 4, "mulsd xmm6,xmm7");
	xe_sse_binary(encoder, XE_FDIV, 4, 1, 14);
	expect(encoder, "\xf3\x41\x0f\x5e\xce", 5, "divss xmm1,xmm14");
	xe_sse_binary(encoder, XE_FDIV, 8, 8, 1);
	expect(encoder, "\xf2\x44\x0f\x5e\xc1", 5, "divsd xmm8,xmm1");
	xe_sse_binary(encoder, XE_FXOR, 4, 15, 14);
	expect(encoder, "\x45\x0f\x57\xfe", 4, "xorps xmm15,xmm14");
	xe_sse_binary(encoder, XE_FXOR, 8, 8, 9);
	expect(encoder, "\x66\x45\x0f\x57\xc1", 5, "xorpd xmm8,xmm9");
	xe_sse_binary(encoder, XE_FXOR, 4, 0, 0);
	expect(encoder, "\x0f\x57\xc0", 3, "xorps xmm0,xmm0");
	xe_sse_binary(encoder, XE_FXOR, 8, 4, 5);
	expect(encoder, "\x66\x0f\x57\xe5", 4, "xorpd xmm4,xmm5");

	xe_sse_compare(encoder, 4, 0, 1);
	expect(encoder, "\x0f\x2e\xc1", 3, "ucomiss xmm0,xmm1");
	xe_sse_compare(encoder, 4, 9, 10);
	expect(encoder, "\x45\x0f\x2e\xca", 4, "ucomiss xmm9,xmm10");
	xe_sse_compare(encoder, 8, 3, 4);
	expect(encoder, "\x66\x0f\x2e\xdc", 4, "ucomisd xmm3,xmm4");
	xe_sse_compare(encoder, 8, 12, 15);
	expect(encoder, "\x66\x45\x0f\x2e\xe7", 5, "ucomisd xmm12,xmm15");
	xe_sse_convert(encoder, 8, 4, 0, 1);
	expect(encoder, "\xf3\x0f\x5a\xc1", 4, "cvtss2sd xmm0,xmm1");
	xe_sse_convert(encoder, 8, 4, 9, 10);
	expect(encoder, "\xf3\x45\x0f\x5a\xca", 5, "cvtss2sd xmm9,xmm10");
	xe_sse_convert(encoder, 4, 8, 2, 3);
	expect(encoder, "\xf2\x0f\x5a\xd3", 4, "cvtsd2ss xmm2,xmm3");
	xe_sse_convert(encoder, 4, 8, 14, 15);
	expect(encoder, "\xf2\x45\x0f\x5a\xf7", 5, "cvtsd2ss xmm14,xmm15");

	xe_int_to_float(encoder, 4, 4, 0, 1);
	expect(encoder, "\xf3\x0f\x2a\xc1", 4, "cvtsi2ss xmm0,ecx");
	xe_int_to_float(encoder, 8, 4, 2, 3);
	expect(encoder, "\xf2\x0f\x2a\xd3", 4, "cvtsi2sd xmm2,ebx");
	xe_int_to_float(encoder, 4, 8, 4, 5);
	expect(encoder, "\xf3\x48\x0f\x2a\xe5", 5, "cvtsi2ss xmm4,rbp");
	xe_int_to_float(encoder, 8, 8, 6, 7);
	expect(encoder, "\xf2\x48\x0f\x2a\xf7", 5, "cvtsi2sd xmm6,rdi");
	xe_int_to_float(encoder, 4, 4, 8, 9);
	expect(encoder, "\xf3\x45\x0f\x2a\xc1", 5, "cvtsi2ss xmm8,r9d");
	xe_int_to_float(encoder, 8, 4, 10, 11);
	expect(encoder, "\xf2\x45\x0f\x2a\xd3", 5, "cvtsi2sd xmm10,r11d");
	xe_int_to_float(encoder, 4, 8, 12, 13);
	expect(encoder, "\xf3\x4d\x0f\x2a\xe5", 5, "cvtsi2ss xmm12,r13");
	xe_int_to_float(encoder, 8, 8, 14, 15);
	expect(encoder, "\xf2\x4d\x0f\x2a\xf7", 5, "cvtsi2sd xmm14,r15");
	xe_float_to_int(encoder, 4, 4, 0, 1);
	expect(encoder, "\xf3\x0f\x2c\xc1", 4, "cvttss2si eax,xmm1");
	xe_float_to_int(encoder, 4, 8, 2, 3);
	expect(encoder, "\xf2\x0f\x2c\xd3", 4, "cvttsd2si edx,xmm3");
	xe_float_to_int(encoder, 8, 4, 4, 5);
	expect(encoder, "\xf3\x48\x0f\x2c\xe5", 5, "cvttss2si rsp,xmm5");
	xe_float_to_int(encoder, 8, 8, 6, 7);
	expect(encoder, "\xf2\x48\x0f\x2c\xf7", 5, "cvttsd2si rsi,xmm7");
	xe_float_to_int(encoder, 4, 4, 8, 9);
	expect(encoder, "\xf3\x45\x0f\x2c\xc1", 5, "cvttss2si r8d,xmm9");
	xe_float_to_int(encoder, 4, 8, 10, 11);
	expect(encoder, "\xf2\x45\x0f\x2c\xd3", 5, "cvttsd2si r10d,xmm11");
	xe_float_to_int(encoder, 8, 4, 12, 13);
	expect(encoder, "\xf3\x4d\x0f\x2c\xe5", 5, "cvttss2si r12,xmm13");
	xe_float_to_int(encoder, 8, 8, 14, 15);
	expect(encoder, "\xf2\x4d\x0f\x2c\xf7", 5, "cvttsd2si r14,xmm15");

	xe_gpr_to_xmm(encoder, 4, 0, 1);
	expect(encoder, "\x66\x0f\x6e\xc1", 4, "movd xmm0,ecx");
	xe_gpr_to_xmm(encoder, 4, 9, 2);
	expect(encoder, "\x66\x44\x0f\x6e\xca", 5, "movd xmm9,edx");
	xe_gpr_to_xmm(encoder, 4, 3, 12);
	expect(encoder, "\x66\x41\x0f\x6e\xdc", 5, "movd xmm3,r12d");
	xe_gpr_to_xmm(encoder, 4, 15, 8);
	expect(encoder, "\x66\x45\x0f\x6e\xf8", 5, "movd xmm15,r8d");
	xe_gpr_to_xmm(encoder, 8, 0, 1);
	expect(encoder, "\x66\x48\x0f\x6e\xc1", 5, "movq xmm0,rcx");
	xe_gpr_to_xmm(encoder, 8, 9, 2);
	expect(encoder, "\x66\x4c\x0f\x6e\xca", 5, "movq xmm9,rdx");
	xe_gpr_to_xmm(encoder, 8, 3, 12);
	expect(encoder, "\x66\x49\x0f\x6e\xdc", 5, "movq xmm3,r12");
	xe_gpr_to_xmm(encoder, 8, 15, 8);
	expect(encoder, "\x66\x4d\x0f\x6e\xf8", 5, "movq xmm15,r8");
	xe_xmm_to_gpr(encoder, 4, 1, 0);
	expect(encoder, "\x66\x0f\x7e\xc1", 4, "movd ecx,xmm0");
	xe_xmm_to_gpr(encoder, 4, 2, 9);
	expect(encoder, "\x66\x44\x0f\x7e\xca", 5, "movd edx,xmm9");
	xe_xmm_to_gpr(encoder, 4, 12, 3);
	expect(encoder, "\x66\x41\x0f\x7e\xdc", 5, "movd r12d,xmm3");
	xe_xmm_to_gpr(encoder, 4, 8, 15);
	expect(encoder, "\x66\x45\x0f\x7e\xf8", 5, "movd r8d,xmm15");
	xe_xmm_to_gpr(encoder, 8, 1, 0);
	expect(encoder, "\x66\x48\x0f\x7e\xc1", 5, "movq rcx,xmm0");
	xe_xmm_to_gpr(encoder, 8, 2, 9);
	expect(encoder, "\x66\x4c\x0f\x7e\xca", 5, "movq rdx,xmm9");
	xe_xmm_to_gpr(encoder, 8, 12, 3);
	expect(encoder, "\x66\x49\x0f\x7e\xdc", 5, "movq r12,xmm3");
	xe_xmm_to_gpr(encoder, 8, 8, 15);
	expect(encoder, "\x66\x4d\x0f\x7e\xf8", 5, "movq r8,xmm15");
}

static void sse_memory_tests(X64Encoder* encoder)
{
	X64Memory memory;
	memory.base = 0;
	memory.index = -1;
	memory.scale = 1;
	memory.displacement = 0;
	xe_sse_load(encoder, 4, 1, memory);
	expect(encoder, "\xf3\x0f\x10\x08", 4, "movss xmm1,[rax]");
	xe_sse_store(encoder, 4, memory, 2);
	expect(encoder, "\xf3\x0f\x11\x10", 4, "movss [rax],xmm2");
	xe_sse_load(encoder, 8, 3, memory);
	expect(encoder, "\xf2\x0f\x10\x18", 4, "movsd xmm3,[rax]");
	xe_sse_store(encoder, 8, memory, 4);
	expect(encoder, "\xf2\x0f\x11\x20", 4, "movsd [rax],xmm4");
	xe_sse_load(encoder, 16, 5, memory);
	expect(encoder, "\x0f\x10\x28", 3, "movups xmm5,[rax]");
	xe_sse_store(encoder, 16, memory, 6);
	expect(encoder, "\x0f\x11\x30", 3, "movups [rax],xmm6");

	memory.base = 12;
	memory.index = 9;
	memory.scale = 4;
	memory.displacement = -128;
	xe_sse_load(encoder, 4, 10, memory);
	expect(encoder, "\xf3\x47\x0f\x10\x54\x8c\x80", 7, "movss extended SIB and disp8");
	xe_sse_store(encoder, 4, memory, 15);
	expect(encoder, "\xf3\x47\x0f\x11\x7c\x8c\x80", 7, "movss store extended SIB");
	xe_sse_load(encoder, 8, 10, memory);
	expect(encoder, "\xf2\x47\x0f\x10\x54\x8c\x80", 7, "movsd extended SIB without REX.W");
	xe_sse_store(encoder, 8, memory, 15);
	expect(encoder, "\xf2\x47\x0f\x11\x7c\x8c\x80", 7, "movsd store extended SIB");
	xe_sse_load(encoder, 16, 10, memory);
	expect(encoder, "\x47\x0f\x10\x54\x8c\x80", 6, "movups extended SIB load");
	xe_sse_store(encoder, 16, memory, 15);
	expect(encoder, "\x47\x0f\x11\x7c\x8c\x80", 6, "movups extended SIB store");

	memory.base = 4;
	memory.index = -1;
	memory.scale = 1;
	memory.displacement = 32;
	xe_sse_store(encoder, 16, memory, 6);
	xe_sse_load(encoder, 16, 6, memory);
	expect(encoder, "\x0f\x11\x74\x24\x20\x0f\x10\x74\x24\x20", 10, "full128 xmm6 save/restore");
	memory.displacement = 128;
	xe_sse_store(encoder, 16, memory, 15);
	xe_sse_load(encoder, 16, 15, memory);
	expect(encoder,
	       "\x44\x0f\x11\xbc\x24\x80\x00\x00\x00"
	       "\x44\x0f\x10\xbc\x24\x80\x00\x00\x00",
	       18, "full128 xmm15 save/restore");
	memory.base = 5;
	memory.displacement = 0;
	xe_sse_load(encoder, 8, 0, memory);
	expect(encoder, "\xf2\x0f\x10\x45\x00", 5, "movsd rbp zero displacement");
	memory.base = 13;
	xe_sse_store(encoder, 4, memory, 8);
	expect(encoder, "\xf3\x45\x0f\x11\x45\x00", 6, "movss r13 zero displacement");
	memory.base = 0;
	memory.displacement = 127;
	xe_sse_load(encoder, 4, 0, memory);
	expect(encoder, "\xf3\x0f\x10\x40\x7f", 5, "movss disp8 positive limit");
	memory.displacement = -129;
	xe_sse_store(encoder, 8, memory, 1);
	expect(encoder, "\xf2\x0f\x11\x88\x7f\xff\xff\xff", 8, "movsd negative disp32");
	memory.base = 12;
	memory.displacement = 0;
	xe_sse_load(encoder, 16, 2, memory);
	expect(encoder, "\x41\x0f\x10\x14\x24", 5, "movups r12 SIB without index");
	memory.base = -1;
	memory.index = 12;
	memory.scale = 8;
	memory.displacement = 16;
	xe_sse_load(encoder, 4, 9, memory);
	expect(encoder, "\xf3\x46\x0f\x10\x0c\xe5\x10\x00\x00\x00", 10, "movss no base with r12 index");
	memory.index = 1;
	memory.scale = 2;
	memory.displacement = -16;
	xe_sse_store(encoder, 8, memory, 3);
	expect(encoder, "\xf2\x0f\x11\x1c\x4d\xf0\xff\xff\xff", 9, "movsd no base scaled index");
	memory.index = -1;
	memory.scale = 1;
	memory.displacement = 0x12345678;
	xe_sse_load(encoder, 16, 4, memory);
	expect(encoder, "\x0f\x10\x24\x25\x78\x56\x34\x12", 8, "movups absolute disp32");

	memory.base = -2;
	memory.displacement = -4;
	xe_sse_load(encoder, 4, 9, memory);
	expect(encoder, "\xf3\x44\x0f\x10\x0d\xfc\xff\xff\xff", 9, "movss RIP relative load");
	xe_sse_store(encoder, 4, memory, 10);
	expect(encoder, "\xf3\x44\x0f\x11\x15\xfc\xff\xff\xff", 9, "movss RIP relative store");
	xe_sse_load(encoder, 8, 11, memory);
	expect(encoder, "\xf2\x44\x0f\x10\x1d\xfc\xff\xff\xff", 9, "movsd RIP relative load");
	xe_sse_store(encoder, 8, memory, 12);
	expect(encoder, "\xf2\x44\x0f\x11\x25\xfc\xff\xff\xff", 9, "movsd RIP relative store");
	xe_sse_load(encoder, 16, 13, memory);
	expect(encoder, "\x44\x0f\x10\x2d\xfc\xff\xff\xff", 8, "movups RIP relative load");
	xe_sse_store(encoder, 16, memory, 14);
	expect(encoder, "\x44\x0f\x11\x35\xfc\xff\xff\xff", 8, "movups RIP relative store");
}

static void expect_rejected(X64Encoder* encoder, const char* name)
{
	xe_return(encoder);
	checks += 1;
	if (!encoder->failed || encoder->bytes->count != 0)
	{
		printf("FAIL x64 encoding rejection: %s\n", name);
		failures += 1;
	}
	sb_clear(encoder->bytes);
	xe_init(encoder, encoder->bytes);
}

static void sse_invalid_tests(X64Encoder* encoder)
{
	static const int bad_registers[] = {-1, 16, 31};
	static const int bad_sizes[] = {0, 1, 2, 3, 16};
	static const int bad_operations[] = {-1, XE_ADD, XE_XOR, 0x158, 0x5a};
	static const X64Memory bad_memory[] = {
		{-3, -1, 1, 0}, {16, -1, 1, 0}, {0, -2, 1, 0}, {0, 16, 1, 0},  {0, 4, 1, 0},
		{-2, 0, 1, 0},  {0, -1, 0, 0},  {0, -1, 3, 0}, {0, -1, 16, 0},
	};
	X64Memory memory;
	size_t index;
	int value;
	memory.base = 0;
	memory.index = -1;
	memory.scale = 1;
	memory.displacement = 0;
	for (index = 0; index < sizeof(bad_registers) / sizeof(bad_registers[0]); index += 1)
	{
		value = bad_registers[index];
		xe_sse_move(encoder, value, 0);
		expect_rejected(encoder, "movaps destination register");
		xe_sse_move(encoder, 0, value);
		expect_rejected(encoder, "movaps source register");
		xe_sse_load(encoder, 8, value, memory);
		expect_rejected(encoder, "SSE load destination register");
		xe_sse_store(encoder, 4, memory, value);
		expect_rejected(encoder, "SSE store source register");
		xe_sse_binary(encoder, XE_FADD, 4, value, 0);
		expect_rejected(encoder, "SSE binary destination register");
		xe_sse_binary(encoder, XE_FXOR, 8, 0, value);
		expect_rejected(encoder, "SSE binary source register");
		xe_sse_compare(encoder, 8, value, 0);
		expect_rejected(encoder, "SSE compare left register");
		xe_sse_compare(encoder, 4, 0, value);
		expect_rejected(encoder, "SSE compare right register");
		xe_sse_convert(encoder, 4, 8, value, 0);
		expect_rejected(encoder, "SSE conversion destination register");
		xe_sse_convert(encoder, 8, 4, 0, value);
		expect_rejected(encoder, "SSE conversion source register");
		xe_int_to_float(encoder, 4, 8, value, 0);
		expect_rejected(encoder, "integer-to-float destination register");
		xe_int_to_float(encoder, 8, 4, 0, value);
		expect_rejected(encoder, "integer-to-float source register");
		xe_float_to_int(encoder, 8, 4, value, 0);
		expect_rejected(encoder, "float-to-integer destination register");
		xe_float_to_int(encoder, 4, 8, 0, value);
		expect_rejected(encoder, "float-to-integer source register");
		xe_gpr_to_xmm(encoder, 4, value, 0);
		expect_rejected(encoder, "GPR-to-XMM destination register");
		xe_gpr_to_xmm(encoder, 8, 0, value);
		expect_rejected(encoder, "GPR-to-XMM source register");
		xe_xmm_to_gpr(encoder, 8, value, 0);
		expect_rejected(encoder, "XMM-to-GPR destination register");
		xe_xmm_to_gpr(encoder, 4, 0, value);
		expect_rejected(encoder, "XMM-to-GPR source register");
	}
	for (index = 0; index < sizeof(bad_sizes) / sizeof(bad_sizes[0]); index += 1)
	{
		value = bad_sizes[index];
		if (value != 16)
		{
			xe_sse_load(encoder, value, 0, memory);
			expect_rejected(encoder, "SSE load size");
			xe_sse_store(encoder, value, memory, 0);
			expect_rejected(encoder, "SSE store size");
		}
		xe_sse_binary(encoder, XE_FADD, value, 0, 1);
		expect_rejected(encoder, "SSE arithmetic size");
		xe_sse_binary(encoder, XE_FXOR, value, 0, 1);
		expect_rejected(encoder, "packed XOR scalar element size");
		xe_sse_compare(encoder, value, 0, 1);
		expect_rejected(encoder, "SSE compare size");
		xe_sse_convert(encoder, value, 8, 0, 1);
		expect_rejected(encoder, "SSE conversion result size");
		xe_sse_convert(encoder, 4, value, 0, 1);
		expect_rejected(encoder, "SSE conversion source size");
		xe_int_to_float(encoder, value, 8, 0, 1);
		expect_rejected(encoder, "integer-to-float float size");
		xe_int_to_float(encoder, 8, value, 0, 1);
		expect_rejected(encoder, "integer-to-float integer size");
		xe_float_to_int(encoder, value, 8, 0, 1);
		expect_rejected(encoder, "float-to-integer integer size");
		xe_float_to_int(encoder, 8, value, 0, 1);
		expect_rejected(encoder, "float-to-integer float size");
		xe_gpr_to_xmm(encoder, value, 0, 1);
		expect_rejected(encoder, "GPR-to-XMM size");
		xe_xmm_to_gpr(encoder, value, 0, 1);
		expect_rejected(encoder, "XMM-to-GPR size");
	}
	xe_sse_convert(encoder, 4, 4, 0, 1);
	expect_rejected(encoder, "SSE float conversion requires different widths");
	xe_sse_convert(encoder, 8, 8, 0, 1);
	expect_rejected(encoder, "SSE double conversion requires different widths");
	for (index = 0; index < sizeof(bad_operations) / sizeof(bad_operations[0]); index += 1)
	{
		xe_sse_binary(encoder, bad_operations[index], 4, 0, 1);
		expect_rejected(encoder, "SSE binary operation");
	}
	for (index = 0; index < sizeof(bad_memory) / sizeof(bad_memory[0]); index += 1)
	{
		xe_sse_load(encoder, 4, 15, bad_memory[index]);
		expect_rejected(encoder, "SSE load memory operand");
		xe_sse_store(encoder, 8, bad_memory[index], 15);
		expect_rejected(encoder, "SSE store memory operand");
	}

	xe_sse_move(encoder, 0, 1);
	xe_sse_load(encoder, 8, 15, bad_memory[0]);
	xe_sse_move(encoder, 1, 0);
	xe_sse_load(encoder, 16, 0, memory);
	xe_sse_store(encoder, 16, memory, 0);
	xe_sse_binary(encoder, XE_FADD, 8, 0, 1);
	xe_sse_compare(encoder, 8, 0, 1);
	xe_sse_convert(encoder, 8, 4, 0, 1);
	xe_int_to_float(encoder, 4, 8, 0, 1);
	xe_float_to_int(encoder, 8, 4, 0, 1);
	xe_gpr_to_xmm(encoder, 8, 0, 1);
	xe_xmm_to_gpr(encoder, 8, 0, 1);
	xe_return(encoder);
	checks += 1;
	if (!encoder->failed || encoder->bytes->count != 3 || memcmp(encoder->bytes->data, "\x0f\x28\xc1", 3) != 0)
	{
		printf("FAIL x64 encoding: SSE failure must preserve preceding bytes and remain sticky\n");
		failures += 1;
	}
	sb_clear(encoder->bytes);
	xe_init(encoder, encoder->bytes);
}

int run_x64_encode_tests(void)
{
	StrBuf bytes;
	X64Encoder encoder;
	X64Memory memory;
	failures = 0;
	checks = 0;
	sb_init(&bytes);
	xe_init(&encoder, &bytes);
	xe_mov(&encoder, 8, 9, 10);
	expect(&encoder, "\x4d\x89\xd1", 3, "mov r9,r10");
	xe_mov(&encoder, 1, 5, 6);
	expect(&encoder, "\x40\x88\xf5", 3, "mov bpl,sil");
	xe_mov(&encoder, 2, 8, 1);
	expect(&encoder, "\x66\x41\x89\xc8", 4, "mov r8w,cx");
	xe_immediate(&encoder, 8, 9, 0x123456789abcdef0ULL);
	expect(&encoder, "\x49\xb9\xf0\xde\xbc\x9a\x78\x56\x34\x12", 10, "movabs");
	xe_immediate(&encoder, 4, 0, 0x80000000u);
	expect(&encoder, "\xb8\x00\x00\x00\x80", 5, "high bit immediate");
	memory.base = 12;
	memory.index = 9;
	memory.scale = 4;
	memory.displacement = -128;
	xe_load(&encoder, 8, 10, memory);
	expect(&encoder, "\x4f\x8b\x54\x8c\x80", 5, "extended SIB and disp8");
	memory.base = 5;
	memory.index = -1;
	memory.scale = 1;
	memory.displacement = 0;
	xe_load(&encoder, 4, 0, memory);
	expect(&encoder, "\x8b\x45\x00", 3, "rbp zero displacement");
	memory.base = 13;
	xe_load(&encoder, 4, 0, memory);
	expect(&encoder, "\x41\x8b\x45\x00", 4, "r13 zero displacement");
	memory.base = 4;
	xe_store(&encoder, 1, memory, 6);
	expect(&encoder, "\x40\x88\x34\x24", 4, "rsp SIB and byte REX");
	memory.base = 0;
	memory.displacement = 128;
	xe_load(&encoder, 4, 1, memory);
	expect(&encoder, "\x8b\x88\x80\x00\x00\x00", 6, "disp32 boundary");
	memory.displacement = -129;
	xe_load(&encoder, 4, 1, memory);
	expect(&encoder, "\x8b\x88\x7f\xff\xff\xff", 6, "negative disp32");
	memory.base = -1;
	memory.index = 12;
	memory.scale = 8;
	memory.displacement = 16;
	xe_lea(&encoder, 0, memory);
	expect(&encoder, "\x4a\x8d\x04\xe5\x10\x00\x00\x00", 8, "no base with r12 index");
	memory.base = -2;
	memory.index = -1;
	memory.scale = 1;
	memory.displacement = -4;
	xe_lea(&encoder, 9, memory);
	expect(&encoder, "\x4c\x8d\x0d\xfc\xff\xff\xff", 7, "RIP relative");
	xe_alu(&encoder, XE_SUB, 4, 8, 9);
	expect(&encoder, "\x45\x29\xc8", 3, "sub r8d,r9d");
	xe_alu_immediate(&encoder, XE_ADD, 8, 12, -128);
	expect(&encoder, "\x49\x83\xc4\x80", 4, "sign-extended imm8");
	xe_alu_immediate(&encoder, XE_AND, 8, 12, 128);
	expect(&encoder, "\x49\x81\xe4\x80\x00\x00\x00", 7, "imm32 boundary");
	xe_multiply(&encoder, 8, 9, 10);
	expect(&encoder, "\x4d\x0f\xaf\xca", 4, "imul r9,r10");
	xe_shift(&encoder, XE_SAR, 8, 9, 63);
	expect(&encoder, "\x49\xc1\xf9\x3f", 4, "sar r9,63");
	xe_shift(&encoder, XE_ROL, 4, 1, 7);
	expect(&encoder, "\xc1\xc1\x07", 3, "rol ecx,7");
	xe_shift(&encoder, XE_ROL, 8, 8, 13);
	expect(&encoder, "\x49\xc1\xc0\x0d", 4, "rol r8,13");
	xe_shift_cl(&encoder, XE_SHL, 4, 0);
	expect(&encoder, "\xd3\xe0", 2, "shl eax,cl");
	xe_shift_cl(&encoder, XE_SHR, 4, 9);
	expect(&encoder, "\x41\xd3\xe9", 3, "shr r9d,cl");
	xe_shift_cl(&encoder, XE_SAR, 4, 10);
	expect(&encoder, "\x41\xd3\xfa", 3, "sar r10d,cl");
	xe_shift_cl(&encoder, XE_SHL, 8, 12);
	expect(&encoder, "\x49\xd3\xe4", 3, "shl r12,cl");
	xe_shift_cl(&encoder, XE_SHR, 8, 1);
	expect(&encoder, "\x48\xd3\xe9", 3, "shr rcx,cl");
	xe_shift_cl(&encoder, XE_SAR, 8, 15);
	expect(&encoder, "\x49\xd3\xff", 3, "sar r15,cl");
	xe_shift_cl(&encoder, XE_SHL, 1, 6);
	expect(&encoder, "\x40\xd2\xe6", 3, "shl sil,cl");
	xe_shift_cl(&encoder, XE_SHR, 2, 8);
	expect(&encoder, "\x66\x41\xd3\xe8", 4, "shr r8w,cl");
	xe_sign_extend_dividend(&encoder, 4);
	expect(&encoder, "\x99", 1, "cdq");
	xe_sign_extend_dividend(&encoder, 8);
	expect(&encoder, "\x48\x99", 2, "cqo");
	xe_divide(&encoder, 1, 4, 1);
	expect(&encoder, "\xf7\xf9", 2, "idiv ecx");
	xe_divide(&encoder, 0, 4, 11);
	expect(&encoder, "\x41\xf7\xf3", 3, "div r11d");
	xe_divide(&encoder, 1, 8, 11);
	expect(&encoder, "\x49\xf7\xfb", 3, "idiv r11");
	xe_divide(&encoder, 0, 8, 3);
	expect(&encoder, "\x48\xf7\xf3", 3, "div rbx");
	xe_unary(&encoder, 1, 4, 8);
	expect(&encoder, "\x41\xf7\xd8", 3, "neg r8d");
	xe_unary(&encoder, 0, 1, 5);
	expect(&encoder, "\x40\xf6\xd5", 3, "not bpl");
	xe_extend(&encoder, 1, 4, 8, 8, 9);
	expect(&encoder, "\x4d\x63\xc1", 3, "movsxd r8,r9d");
	xe_extend(&encoder, 0, 1, 4, 0, 6);
	expect(&encoder, "\x40\x0f\xb6\xc6", 4, "movzx eax,sil");
	xe_extend(&encoder, 1, 2, 8, 10, 0);
	expect(&encoder, "\x4c\x0f\xbf\xd0", 4, "movsx r10,ax");
	xe_extend(&encoder, 0, 4, 8, 0, 0);
	expect(&encoder, "\x89\xc0", 2, "zero extension must retain self move");
	xe_push(&encoder, 12);
	xe_pop(&encoder, 12);
	xe_return(&encoder);
	expect(&encoder, "\x41\x54\x41\x5c\xc3", 5, "push/pop/ret");
	xe_copy_bytes(&encoder);
	expect(&encoder, "\xf3\xa4", 2, "rep movsb");
	xe_fill_bytes(&encoder);
	expect(&encoder, "\xf3\xaa", 2, "rep stosb");
	xe_alu(&encoder, XE_CMP, 8, 9, 10);
	expect(&encoder, "\x4d\x39\xd1", 3, "cmp r9,r10");
	xe_alu_immediate(&encoder, XE_CMP, 1, 6, 0);
	expect(&encoder, "\x40\x80\xfe\x00", 4, "cmp sil,0");
	xe_alu_immediate(&encoder, XE_CMP, 4, 8, 128);
	expect(&encoder, "\x41\x81\xf8\x80\x00\x00\x00", 7, "cmp r8d,128");
	xe_set_condition(&encoder, XE_EQUAL, 0);
	xe_set_condition(&encoder, XE_NOT_EQUAL, 8);
	xe_set_condition(&encoder, XE_LESS, 6);
	xe_set_condition(&encoder, XE_LESS_EQUAL, 15);
	xe_set_condition(&encoder, XE_BELOW, 1);
	xe_set_condition(&encoder, XE_BELOW_EQUAL, 5);
	expect(&encoder,
	       "\x0f\x94\xc0\x41\x0f\x95\xc0\x40\x0f\x9c\xc6"
	       "\x41\x0f\x9e\xc7\x0f\x92\xc1\x40\x0f\x96\xc5",
	       22, "integer conditions");
	xe_jump(&encoder, -5);
	memory.base = 1;
	memory.index = 2;
	memory.scale = 1;
	memory.displacement = 0;
	sb_clear(encoder.bytes);
	xe_lea32(&encoder, 3, memory);
	expect(&encoder, "\x8d\x1c\x11", 3, "lea ebx,[rcx+rdx]");
	memory.base = 9;
	memory.index = 10;
	memory.scale = 4;
	memory.displacement = 8;
	xe_lea32(&encoder, 8, memory);
	expect(&encoder, "\x47\x8d\x44\x91\x08", 5, "lea r8d,[r9+r10*4+8]");
	xe_cmov(&encoder, XE_NOT_EQUAL, 4, 0, 1);
	expect(&encoder, "\x0f\x45\xc1", 3, "cmovne eax,ecx");
	xe_cmov(&encoder, XE_LESS, 8, 9, 10);
	expect(&encoder, "\x4d\x0f\x4c\xca", 4, "cmovl r9,r10");
	xe_imul_immediate(&encoder, 4, 0, 1, 7);
	expect(&encoder, "\x6b\xc1\x07", 3, "imul eax,ecx,7");
	xe_imul_immediate(&encoder, 8, 9, 10, 1000);
	expect(&encoder, "\x4d\x69\xca\xe8\x03\x00\x00", 7, "imul r9,r10,1000");
	memory.base = 1;
	memory.index = 2;
	memory.scale = 4;
	memory.displacement = 0;
	xe_alu_memory(&encoder, XE_ADD, 4, 0, memory);
	expect(&encoder, "\x03\x04\x91", 3, "add eax,[rcx+rdx*4]");
	memory.base = 10;
	memory.index = -1;
	memory.scale = 1;
	memory.displacement = 16;
	xe_alu_memory(&encoder, XE_CMP, 8, 9, memory);
	expect(&encoder, "\x4d\x3b\x4a\x10", 4, "cmp r9,[r10+16]");
	memory.base = 1;
	memory.index = -1;
	memory.scale = 1;
	memory.displacement = 0;
	xe_multiply_memory(&encoder, 4, 0, memory);
	expect(&encoder, "\x0f\xaf\x01", 3, "imul eax,[rcx]");
	xe_extend_memory(&encoder, 1, 4, 8, 0, memory);
	expect(&encoder, "\x48\x63\x01", 3, "movsxd rax,[rcx]");
	memory.base = 2;
	xe_extend_memory(&encoder, 0, 1, 4, 8, memory);
	expect(&encoder, "\x44\x0f\xb6\x02", 4, "movzx r8d,byte ptr [rdx]");
	memory.base = 1;
	memory.index = 2;
	memory.scale = 8;
	xe_sse_binary_memory(&encoder, XE_FADD, 8, 0, memory);
	expect(&encoder, "\xf2\x0f\x58\x04\xd1", 5, "addsd xmm0,[rcx+rdx*8]");
	xe_sse_movdqa(&encoder, 0, 1);
	expect(&encoder, "\x66\x0f\x6f\xc1", 4, "movdqa xmm0,xmm1");
	memory.base = 1;
	memory.index = -1;
	memory.scale = 1;
	xe_sse_movdqu_load(&encoder, 9, memory);
	expect(&encoder, "\xf3\x44\x0f\x6f\x09", 5, "movdqu xmm9,[rcx]");
	memory.base = 8;
	memory.displacement = 16;
	xe_sse_movdqu_store(&encoder, memory, 10);
	expect(&encoder, "\xf3\x45\x0f\x7f\x50\x10", 6, "movdqu [r8+16],xmm10");
	xe_sse_packed_int(&encoder, XE_PADDD, 0, 1);
	expect(&encoder, "\x66\x0f\xfe\xc1", 4, "paddd xmm0,xmm1");
	memory.base = 1;
	memory.displacement = 0;
	xe_sse_packed_int_memory(&encoder, XE_PADDD, 9, memory);
	expect(&encoder, "\x66\x44\x0f\xfe\x09", 5, "paddd xmm9,[rcx]");
	xe_sse_packed_int(&encoder, XE_PMULUDQ, 2, 3);
	expect(&encoder, "\x66\x0f\xf4\xd3", 4, "pmuludq xmm2,xmm3");
	xe_sse_packed_int(&encoder, XE_PCMPGTD, 0, 1);
	expect(&encoder, "\x66\x0f\x66\xc1", 4, "pcmpgtd xmm0,xmm1");
	xe_sse_packed_int(&encoder, XE_PANDN, 0, 1);
	expect(&encoder, "\x66\x0f\xdf\xc1", 4, "pandn xmm0,xmm1");
	xe_sse_pshufd(&encoder, 0, 1, 0x08);
	expect(&encoder, "\x66\x0f\x70\xc1\x08", 5, "pshufd xmm0,xmm1,8");
	xe_sse_pshift_imm(&encoder, XE_PSRLDQ, 0, 8);
	expect(&encoder, "\x66\x0f\x73\xd8\x08", 5, "psrldq xmm0,8");
	xe_sse_pshift_imm(&encoder, XE_PSRLQ, 9, 32);
	expect(&encoder, "\x66\x41\x0f\x73\xd1\x20", 6, "psrlq xmm9,32");
	xe_sse_pshift_imm(&encoder, XE_PSLLD, 0, 3);
	expect(&encoder, "\x66\x0f\x72\xf0\x03", 5, "pslld xmm0,3");
	xe_sse_pshift_imm(&encoder, XE_PSRAD, 8, 1);
	expect(&encoder, "\x66\x41\x0f\x72\xe0\x01", 6, "psrad xmm8,1");
	xe_sse_packed_fp(&encoder, XE_FADD, 0, 0, 1);
	expect(&encoder, "\x0f\x58\xc1", 3, "addps xmm0,xmm1");
	xe_sse_packed_fp(&encoder, XE_FMUL, 1, 9, 10);
	expect(&encoder, "\x66\x45\x0f\x59\xca", 5, "mulpd xmm9,xmm10");
	xe_sse_packed_fp_memory(&encoder, XE_FADD, 1, 0, memory);
	expect(&encoder, "\x66\x0f\x58\x01", 4, "addpd xmm0,[rcx]");
	xe_sse_shufps(&encoder, 0, 1, 0x00);
	expect(&encoder, "\x0f\xc6\xc1\x00", 4, "shufps xmm0,xmm1,0");
	xe_jump(&encoder, -5);
	expect(&encoder, "\xe9\xfb\xff\xff\xff", 5, "backward jump");
	xe_jump_condition(&encoder, XE_EQUAL, 0x12345678);
	expect(&encoder, "\x0f\x84\x78\x56\x34\x12", 6, "near conditional jump");
	xe_jump(&encoder, 0);
	xe_jump_condition(&encoder, XE_NOT_EQUAL, 0);
	xe_return(&encoder);
	xe_patch_rel32(&encoder, 1, 11);
	xe_patch_rel32(&encoder, 7, 0);
	expect(&encoder, "\xe9\x06\x00\x00\x00\x0f\x85\xf5\xff\xff\xff\xc3", 12, "jump fixups");
	xe_call_relative(&encoder, 0);
	xe_call_register(&encoder, 0);
	xe_call_register(&encoder, 10);
	xe_trap(&encoder);
	expect(&encoder, "\xe8\x00\x00\x00\x00\xff\xd0\x41\xff\xd2\xcc", 11, "calls and trap");
	xe_jump(&encoder, 0);
	xe_patch_rel32(&encoder, 1, 5);
	expect(&encoder, "\xe9\x00\x00\x00\x00", 5, "fixup to end of buffer");
	sse_register_tests(&encoder);
	sse_memory_tests(&encoder);
	sse_invalid_tests(&encoder);
	xe_jump_condition(&encoder, 16, 0);
	checks += 1;
	if (!encoder.failed || bytes.count != 0) failures += 1;
	xe_init(&encoder, &bytes);
	xe_set_condition(&encoder, -1, 0);
	checks += 1;
	if (!encoder.failed || bytes.count != 0) failures += 1;
	xe_init(&encoder, &bytes);
	xe_call_register(&encoder, 16);
	checks += 1;
	if (!encoder.failed || bytes.count != 0) failures += 1;
	xe_init(&encoder, &bytes);
	xe_jump(&encoder, 0);
	xe_patch_rel32(&encoder, 2, 0);
	checks += 1;
	if (!encoder.failed || bytes.count != 5 || (unsigned char)bytes.data[1] != 0) failures += 1;
	xe_init(&encoder, &bytes);
	xe_patch_rel32(&encoder, 1, 6);
	checks += 1;
	if (!encoder.failed || bytes.count != 5) failures += 1;
	sb_clear(&bytes);
	xe_init(&encoder, &bytes);
	memory.index = 4;
	xe_lea(&encoder, 0, memory);
	checks += 1;
	if (!encoder.failed || bytes.count != 0) failures += 1;
	xe_init(&encoder, &bytes);
	xe_mov(&encoder, 3, 0, 1);
	checks += 1;
	if (!encoder.failed || bytes.count != 0) failures += 1;
	xe_init(&encoder, &bytes);
	xe_shift_cl(&encoder, 3, 4, 0);
	checks += 1;
	if (!encoder.failed || bytes.count != 0) failures += 1;
	xe_init(&encoder, &bytes);
	xe_shift_cl(&encoder, XE_SHL, 8, 16);
	checks += 1;
	if (!encoder.failed || bytes.count != 0) failures += 1;
	xe_init(&encoder, &bytes);
	xe_sign_extend_dividend(&encoder, 2);
	xe_return(&encoder);
	checks += 1;
	if (!encoder.failed || bytes.count != 0) failures += 1;
	xe_init(&encoder, &bytes);
	xe_divide(&encoder, 1, 2, 0);
	checks += 1;
	if (!encoder.failed || bytes.count != 0) failures += 1;
	xe_init(&encoder, &bytes);
	xe_divide(&encoder, 0, 8, -1);
	checks += 1;
	if (!encoder.failed || bytes.count != 0) failures += 1;
	sb_free(&bytes);
	printf("x64 encoder: %d checks, %d failures\n", checks, failures);
	return failures;
}
