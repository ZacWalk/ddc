#include "constant.h"

#include <string.h>

static unsigned long long width_mask(int bits)
{
	return bits >= 64 ? ~0ull : ((1ull << bits) - 1ull);
}

long long const_reduce(unsigned long long value, int bits, int is_unsigned)
{
	unsigned long long mask = width_mask(bits);
	unsigned long long reduced = value & mask;
	if (!is_unsigned && bits < 64 && (reduced & (1ull << (bits - 1))) != 0) reduced |= ~mask;
	return (long long)reduced;
}

ConstFault const_shift(long long left, long long count, int bits, int is_unsigned, int is_left, long long* out)
{
	unsigned long long mask = width_mask(bits);
	if (count < 0 || count >= bits) return CONST_SHIFT_WIDTH;
	if (!is_left)
	{
		if (is_unsigned)
		{
			*out = const_reduce(((unsigned long long)left & mask) >> count, bits, 1);
		}
		else if (left < 0)
		{
			/* Arithmetic: the complement of the shifted complement, so no
			   right shift of a negative value is needed. */
			*out = ~((~left) >> count);
		}
		else
		{
			*out = left >> count;
		}
		return CONST_OK;
	}
	*out = const_reduce((unsigned long long)left << count, bits, is_unsigned);
	if (is_unsigned) return CONST_OK;
	if (left < 0) return CONST_SHIFT_OVERFLOW;
	/* The product must not exceed the largest value of the signed type. */
	return (unsigned long long)left <= ((mask >> 1) >> count) ? CONST_OK : CONST_SHIFT_OVERFLOW;
}

ConstFault const_divide(long long left, long long right, int bits, int is_unsigned, int is_remainder, long long* out)
{
	unsigned long long mask = width_mask(bits);
	unsigned long long least;
	if (is_unsigned)
	{
		unsigned long long dividend = (unsigned long long)left & mask;
		unsigned long long divisor = (unsigned long long)right & mask;
		if (divisor == 0) return CONST_DIVIDE_ZERO;
		*out = const_reduce(is_remainder ? dividend % divisor : dividend / divisor, bits, 1);
		return CONST_OK;
	}
	if (right == 0) return CONST_DIVIDE_ZERO;
	/* The most negative value of the type, as a bit pattern: 2^(bits-1) negated. */
	least = (unsigned long long)0 - (1ull << (bits - 1));
	if (right == -1 && (unsigned long long)left == least)
	{
		*out = is_remainder ? 0 : const_reduce((unsigned long long)0 - (unsigned long long)left, bits, 0);
		return CONST_DIVIDE_OVERFLOW;
	}
	*out = const_reduce((unsigned long long)(is_remainder ? left % right : left / right), bits, 0);
	return CONST_OK;
}

static int already_reported(const Diagnostics* diagnostics, const char* code, int offset)
{
	const Diagnostic* walk;
	for (walk = diagnostics->first; walk != NULL; walk = walk->next)
	{
		if (walk->span.start == offset && strcmp(walk->code, code) == 0) return 1;
	}
	return 0;
}

void const_report(Diagnostics* diagnostics, ConstFault fault, int is_remainder, int bits, int offset)
{
	switch (fault)
	{
	case CONST_OK: return;
	case CONST_SHIFT_WIDTH:
		if (already_reported(diagnostics, "ddc.ub.shift-width", offset)) return;
		diag_error(diagnostics, "ddc.ub.shift-width", offset,
		           "shift count is negative or not less than the %d-bit width of the operand, which is undefined",
		           bits);
		return;
	case CONST_SHIFT_OVERFLOW:
		if (already_reported(diagnostics, "ddc.ub.shift-overflow", offset)) return;
		diag_error(diagnostics, "ddc.ub.shift-overflow", offset,
		           "left shift of a negative value, or whose result a %d-bit type cannot hold, is undefined", bits);
		return;
	case CONST_DIVIDE_ZERO:
		if (already_reported(diagnostics, "ddc.ub.division-by-zero", offset)) return;
		diag_error(diagnostics, "ddc.ub.division-by-zero", offset,
		           is_remainder ? "remainder by zero is undefined" : "division by zero is undefined");
		return;
	case CONST_DIVIDE_OVERFLOW:
		if (already_reported(diagnostics, "ddc.ub.division-overflow", offset)) return;
		diag_error(diagnostics, "ddc.ub.division-overflow", offset,
		           is_remainder ? "remainder of the most negative %d-bit value by -1 is undefined"
		                        : "quotient of the most negative %d-bit value by -1 is not representable",
		           bits);
		return;
	}
}

void const_report_character(Diagnostics* diagnostics, int units, int bits, int offset)
{
	if (units * 8 <= bits) return;
	if (already_reported(diagnostics, "ddc.lex.multichar-truncated", offset)) return;
	diag_warning(diagnostics, "ddc.lex.multichar-truncated", "multichar", offset,
	             "character constant holds %d characters, but a %d-bit integer keeps only the last %d", units, bits,
	             bits / 8);
}
