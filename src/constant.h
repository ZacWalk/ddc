/* Integer constant arithmetic shared by the preprocessor's #if evaluator, the
   parser's constant expressions and the e-graph's folding, so that the three
   agree on every value and on which operations C leaves undefined. The policy
   is in docs/c23-conformance.md#constant-operations. */
#ifndef DDC_CONSTANT_H
#define DDC_CONSTANT_H

#include "diag.h"

/* An operation C leaves undefined, found while computing a constant. */
typedef enum
{
	CONST_OK = 0,
	CONST_SHIFT_WIDTH,    /* the count is negative or not less than the operand's width */
	CONST_SHIFT_OVERFLOW, /* a left shift of a negative value, or whose result the type cannot hold */
	CONST_DIVIDE_ZERO,    /* a divisor of zero */
	CONST_DIVIDE_OVERFLOW /* the most negative value divided by -1 */
} ConstFault;

/* The low `bits` bits of value, extended to 64 bits: zero when unsigned, and
   otherwise from the sign bit of the `bits`-wide value. */
long long const_reduce(unsigned long long value, int bits, int is_unsigned);

/* left << count when is_left, else left >> count, for a left operand of a
   `bits`-wide type of the given signedness. A count outside [0, bits) is
   CONST_SHIFT_WIDTH and *out is not set. Otherwise *out is the result, and a
   left shift that overflows is the bit pattern the processor produces, whatever
   fault is reported for it. */
ConstFault const_shift(long long left, long long count, int bits, int is_unsigned, int is_left, long long* out);

/* left / right, or left % right when is_remainder, at a `bits`-wide type. A zero
   divisor is CONST_DIVIDE_ZERO and *out is not set. The most negative value
   divided by -1 is CONST_DIVIDE_OVERFLOW, with *out the wrapped result. */
ConstFault const_divide(long long left, long long right, int bits, int is_unsigned, int is_remainder, long long* out);

/* Reports a fault at offset, unless the same diagnostic is already there, so
   that an expression reached twice is reported once. */
void const_report(Diagnostics* diagnostics, ConstFault fault, int is_remainder, int bits, int offset);

/* Warns when a character constant of `units` plain characters holds more of
   them than a `bits`-wide integer keeps (group multichar). */
void const_report_character(Diagnostics* diagnostics, int units, int bits, int offset);

#endif
