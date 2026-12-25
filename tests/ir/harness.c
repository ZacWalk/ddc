#include "fixtures.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static const IrTestWord sentinel = 0xa5a5a5a5a5a5a5a5ULL;
static const IrTestWord conditions[] =
	{0, 1, 0x80, 0x100, 0x8000, 0x10000, 0x80000000, 0x100000000ULL, 0x8000000000000000ULL, 0xffffffffffffffffULL};
static const IrTestWord patterns32[] = {0,          1,          0x80,       0x8000,     0x80000000,
                                        0xffffffff, 0x3f800000, 0xbf800000, 0x7f800000, 0xff800000,
                                        0x7fc00123, 0x7f800001, 0xffc0abcd, 0x00400000, 0x1234fedc};
static const IrTestWord patterns64[] = {0,
                                        1,
                                        0x8000000000000000ULL,
                                        0xffffffffffffffffULL,
                                        0x3ff0000000000000ULL,
                                        0xbff0000000000000ULL,
                                        0x7ff0000000000000ULL,
                                        0xfff0000000000000ULL,
                                        0x7ff8000000000123ULL,
                                        0x7ff0000000000001ULL,
                                        0xfff80000abcdef01ULL,
                                        0x0010000000000000ULL,
                                        0x123456789abcdef0ULL,
                                        0x100000000ULL};
static IrSelectFixture select_functions[] = {ir_select_i8,  ir_select_i16, ir_select_i32,
                                             ir_select_i64, ir_select_f32, ir_select_f64};
static IrSelectFixture pressure_functions[] = {ir_pressure_i8,  ir_pressure_i16, ir_pressure_i32,
                                               ir_pressure_i64, ir_pressure_f32, ir_pressure_f64};
static unsigned int checks;

static IrTestWord width_mask(int width)
{
	return width == 8 ? 0xffffffffffffffffULL : (1ULL << (width * 8)) - 1;
}

static IrTestWord stored(IrTestWord value, int width)
{
	IrTestWord mask = width_mask(width);
	return (sentinel & ~mask) | (value & mask);
}

static void initialize(IrTestWord* words, int count)
{
	int index;
	for (index = 0; index < count; index += 1) words[index] = sentinel;
}

static int compare(const char* tag, const char* kind, IrTestWord condition, const IrTestWord* actual,
                   const IrTestWord* expected, int count)
{
	int index;
	for (index = 0; index < count; index += 1)
	{
		checks += 1;
		if (actual[index] != expected[index])
		{
			fprintf(stderr, "%s %s condition=%016llx slot=%d: got %016llx, expected %016llx\n", tag, kind, condition,
			        index, actual[index], expected[index]);
			return 0;
		}
	}
	return 1;
}

static int check_select(int test_index, const IrTestWord* patterns, int pattern_count)
{
	const IrScalarCase* test = &ir_scalar_cases[test_index];
	int c;
	int a;
	int b;
	for (c = 0; c < (int)(sizeof(conditions) / sizeof(conditions[0])); c += 1)
	{
		for (a = 0; a < pattern_count; a += 1)
		{
			for (b = 0; b < pattern_count; b += 1)
			{
				IrTestWord input[3];
				IrTestWord original[3];
				IrTestWord output[IR_SELECT_OUTPUTS + 2];
				IrTestWord expected[IR_SELECT_OUTPUTS + 2];
				int index;
				input[0] = conditions[c];
				input[1] = patterns[a];
				input[2] = patterns[b];
				memcpy(original, input, sizeof(input));
				initialize(output, IR_SELECT_OUTPUTS + 2);
				initialize(expected, IR_SELECT_OUTPUTS + 2);
				for (index = 0; index < 4; index += 1)
				{
					IrTestWord selected = (input[0] & width_mask(1 << index)) ? input[1] : input[2];
					expected[index] = stored(selected, test->width);
				}
				expected[4] = stored(input[0] ? test->true_constant : input[2], test->width);
				expected[5] = stored(input[0] ? input[1] : test->false_constant, test->width);
				expected[6] = stored(input[0] ? test->true_constant : test->false_constant, test->width);
				expected[7] = stored(input[2], test->width);
				expected[8] = stored(input[1], test->width);
				expected[9] = stored(input[1], test->width);
				expected[10] = stored(input[2], test->width);
				expected[11] = input[0];
				select_functions[test_index](input, output);
				if (!compare(test->tag, "select", input[0], output, expected, IR_SELECT_OUTPUTS + 2) ||
				    !compare(test->tag, "input preservation", original[0], input, original, 3))
					return 0;
			}
		}
	}
	return 1;
}

static int check_pressure(int test_index, const IrTestWord* patterns, int pattern_count)
{
	const IrScalarCase* test = &ir_scalar_cases[test_index];
	int c;
	int a;
	for (c = 0; c < (int)(sizeof(conditions) / sizeof(conditions[0])); c += 1)
	{
		for (a = 0; a < pattern_count; a += 1)
		{
			IrTestWord input[IR_PRESSURE_INPUTS];
			IrTestWord original[IR_PRESSURE_INPUTS];
			IrTestWord output[IR_PRESSURE_OUTPUTS + 2];
			IrTestWord expected[IR_PRESSURE_OUTPUTS + 2];
			int index;
			input[0] = conditions[c];
			input[1] = patterns[a];
			input[2] = patterns[(a + 5) % pattern_count];
			initialize(output, IR_PRESSURE_OUTPUTS + 2);
			initialize(expected, IR_PRESSURE_OUTPUTS + 2);
			expected[0] = stored(input[0] ? input[1] : input[2], test->width);
			for (index = 0; index < IR_PRESSURE_VALUES; index += 1)
			{
				input[3 + index] = patterns[(a + index) % pattern_count];
				expected[1 + index] = stored(input[3 + index], test->width);
			}
			for (index = 0; index < IR_PRESSURE_GUARDS; index += 1)
			{
				IrTestWord guard = 0xfedcba9876543210ULL ^ (0x123456789abcdefULL * (index + 1));
				input[3 + IR_PRESSURE_VALUES + index] = guard;
				expected[1 + IR_PRESSURE_VALUES + index] = guard;
			}
			expected[IR_PRESSURE_TRUE] = stored(input[1], test->width);
			expected[IR_PRESSURE_FALSE] = stored(input[2], test->width);
			expected[IR_PRESSURE_CONDITION] = input[0];
			expected[IR_PRESSURE_RESULT] = expected[0];
			memcpy(original, input, sizeof(input));
			pressure_functions[test_index](input, output);
			if (!compare(test->tag, "spilled select", input[0], output, expected, IR_PRESSURE_OUTPUTS + 2) ||
			    !compare(test->tag, "pressure input preservation", original[0], input, original, IR_PRESSURE_INPUTS))
				return 0;
		}
	}
	return 1;
}

static int check_bitcasts(void)
{
	int index;
	for (index = 0; index < (int)(sizeof(patterns32) / sizeof(patterns32[0])); index += 1)
	{
		unsigned int bits = (unsigned int)patterns32[index];
		unsigned int actual;
		float input;
		float output;
		memcpy(&input, &bits, sizeof(input));
		output = ir_i32_to_f32(bits);
		memcpy(&actual, &output, sizeof(actual));
		checks += 2;
		if (actual != bits || ir_f32_to_i32(input) != bits)
		{
			fprintf(stderr, "32-bit BITCAST did not preserve %08x\n", bits);
			return 0;
		}
	}
	for (index = 0; index < (int)(sizeof(patterns64) / sizeof(patterns64[0])); index += 1)
	{
		IrTestWord bits = patterns64[index];
		IrTestWord actual;
		double input;
		double output;
		memcpy(&input, &bits, sizeof(input));
		output = ir_i64_to_f64(bits);
		memcpy(&actual, &output, sizeof(actual));
		checks += 2;
		if (actual != bits || ir_f64_to_i64(input) != bits)
		{
			fprintf(stderr, "64-bit BITCAST did not preserve %016llx\n", bits);
			return 0;
		}
	}
	return 1;
}

static int check_unreachable(void)
{
	const unsigned char* code = (const unsigned char*)(uintptr_t)&ir_unreachable;
	/* Frameless leaf functions emit the trap directly; framed ones start with
	   push rbp; mov rbp, rsp. Accept either encoding of int 3. */
	if (code[0] == 0xcc || (code[0] == 0xcd && code[1] == 3) ||
	    (code[0] == 0x55 && code[1] == 0x48 &&
	     ((code[2] == 0x89 && code[3] == 0xe5) || (code[2] == 0x8b && code[3] == 0xec)) &&
	     (code[4] == 0xcc || (code[4] == 0xcd && code[5] == 3))))
	{
		checks += 1;
		return 1;
	}
	fprintf(stderr, "UNREACHABLE function is missing its breakpoint encoding\n");
	return 0;
}

static int check_divide(void)
{
	static const int narrow[] = {0, 1, 2, 3, 7, 100, 127, 128, 255, 0x7fff, 0x8000, 0xfff9, 0xffff, 0x1234};
	static const IrTestWord upper[] = {0, 0xffffffffffff0000ULL, 0x123456789abc0000ULL};
	static IrSelectFixture functions[] = {ir_divide_i8, ir_divide_i16};
	int width;
	for (width = 1; width <= 2; width += 1)
	{
		int bits = width * 8;
		long long half = 1LL << (bits - 1);
		IrTestWord mask = width_mask(width);
		int a;
		int b;
		for (a = 0; a < (int)(sizeof(narrow) / sizeof(narrow[0])); a += 1)
		{
			for (b = 0; b < (int)(sizeof(narrow) / sizeof(narrow[0])); b += 1)
			{
				IrTestWord dividend_bits = (IrTestWord)narrow[a] & mask;
				IrTestWord divisor_bits = (IrTestWord)narrow[b] & mask;
				long long dividend = (long long)dividend_bits - ((long long)dividend_bits >= half ? 2 * half : 0);
				long long divisor = (long long)divisor_bits - ((long long)divisor_bits >= half ? 2 * half : 0);
				IrTestWord input[2];
				IrTestWord output[6];
				IrTestWord expected[6];
				if (divisor_bits == 0) continue;
				/* Upper bits that differ between the operands, beyond the narrow width. */
				input[0] = dividend_bits | (upper[(a + b) % 3] & ~mask);
				input[1] = divisor_bits | (upper[(a + 2 * b + 1) % 3] & ~mask);
				initialize(output, 6);
				initialize(expected, 6);
				expected[0] = stored((IrTestWord)(dividend / divisor), width);
				expected[1] = stored((IrTestWord)(dividend % divisor), width);
				expected[2] = stored(dividend_bits / divisor_bits, width);
				expected[3] = stored(dividend_bits % divisor_bits, width);
				functions[width - 1](input, output);
				if (!compare(width == 1 ? "i8" : "i16", "divide", input[0], output, expected, 6)) return 0;
			}
		}
	}
	return 1;
}

int main(void)
{
	int index;
	for (index = 0; index < 6; index += 1)
	{
		const IrTestWord* patterns = ir_scalar_cases[index].width == 8 ? patterns64 : patterns32;
		int count = ir_scalar_cases[index].width == 8 ? (int)(sizeof(patterns64) / sizeof(patterns64[0]))
		                                              : (int)(sizeof(patterns32) / sizeof(patterns32[0]));
		if (!check_select(index, patterns, count) || !check_pressure(index, patterns, count)) return 1;
	}
	if (!check_divide() || !check_bitcasts() || !check_unreachable()) return 1;
	printf("%u synthetic IR checks passed (SELECT, narrow division, BITCAST, UNREACHABLE)\n", checks);
	return 0;
}
