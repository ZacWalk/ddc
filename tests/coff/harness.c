#include <windows.h>
#include <intrin.h>
#include <limits.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

int external_value = 19;
int hidden = 1000;
extern int name;
extern int values[4];
extern int* middle;
extern int (*callback)(int, int);
struct Record
{
	int tag;
	int* pointer;
};
extern struct Record record;
int add(int a, int b);
int size(int x);
long long arithmetic(long long a, long long b);
unsigned long long bits(unsigned long long a);
long long signed_shift(long long a);
int negate(int a);
long long widen(int a);
unsigned long long zero_extend(unsigned int a);
unsigned long long narrow(unsigned long long a);
int read_byte(signed char* p);
int read_word(short* p);
int read_index(int* p, long long i);
void store_index(int* p, long long i, int v);
void store_constant(int* p, long long i);
long long many(long long a, long long b, long long c, long long d, long long e, long long f, long long g, long long h,
               long long i, long long j, long long k, long long l, long long m, long long n);
int local_address(int x);
int spill_store(int* p, long long i, int v, long long a, long long b, long long c, long long d, long long e,
                long long f, long long g, long long h, long long j, long long k, long long l, long long m);
unsigned int read_unsigned_byte(unsigned char* p);
void store_byte(unsigned char* p, unsigned char v);
void store_word(unsigned short* p, unsigned short v);
long long call_native(long long x);
long long call_indirect(long long (*fn)(long long, long long, long long, long long, long long, long long), long long a,
                        long long b, long long c, long long d, long long e, long long f, long long g, long long h,
                        long long i, long long j, long long k, long long l, long long m, long long n);
long long pressure_loop(int count, long long a, long long b, long long c, long long d, long long e, long long f,
                        long long g, long long h, long long i, long long j, long long k, long long l, long long m,
                        long long n);
int call_narrow(signed char a, unsigned short b, int c, long long d, signed char e, unsigned short f);
int call_void(int value);
long long unwind_caller(long long value);
static DWORD64 expected_unwind_rsp;
static DWORD64 expected_unwind_function;
static int unwind_enabled = 1;

double fp_add(double a, double b);
double fp_sub(double a, double b);
double fp_mul(double a, double b);
double fp_div(double a, double b);
double fp_neg(double a);
float fp_addf(float a, float b);
float fp_subf(float a, float b);
float fp_mulf(float a, float b);
float fp_divf(float a, float b);
float fp_negf(float a);
int fp_cmp(double a, double b);
int fp_cmpf(float a, float b);
int fp_truth(double a);
_Bool fp_bool(double a);
double fp_extend(float a);
float fp_truncate(double a);
double fp_from_i32(int a);
double fp_from_u32(unsigned int a);
double fp_from_i64(long long a);
double fp_from_u64(unsigned long long a);
float fp_from_i32f(int a);
float fp_from_u32f(unsigned int a);
float fp_from_i64f(long long a);
float fp_from_u64f(unsigned long long a);
int fp_to_i32(double a);
unsigned int fp_to_u32(double a);
long long fp_to_i64(double a);
unsigned long long fp_to_u64(double a);
int fp_to_i32f(float a);
unsigned int fp_to_u32f(float a);
long long fp_to_i64f(float a);
unsigned long long fp_to_u64f(float a);
double fp_narrow(signed char a, unsigned short b);
double fp_call(int a, double b, float c, long long d, double e, float f);
double fp_indirect(double (*fn)(int, double, float, long long, double, float), double x);
double fp_variadic(double x, float y);
double fp_pressure(int marker, double a, double b, double c, double d, double e, double f, double g, double h, double i,
                   double j, double k, double l, double m, double n, double o, double p);
double fp_memory(double* p, float* q, long long i);
double fp_unwind(double value);
struct NativeBytes
{
	unsigned char data[37];
};
void native_copy(struct NativeBytes* dst, struct NativeBytes* src);
int native_partial(int seed);
int probe_small(int x);
int probe_page(int x);
int probe_near(int x);
int probe_far(int x);
double probe_mixed(int a, double b, float c, long long d, double e, float f);

double native_fp(int a, double b, float c, long long d, double e, float f)
{
	return a + b * 2.0 + c * 3.0 + d * 4.0 + e * 5.0 + f * 6.0;
}

double native_variadic(int tag, ...)
{
	va_list args;
	double a;
	int b;
	double c;
	double d;
	va_start(args, tag);
	a = va_arg(args, double);
	b = va_arg(args, int);
	c = va_arg(args, double);
	d = va_arg(args, double);
	va_end(args);
	return tag + a + b + c + d;
}

static int same_double(double a, double b)
{
	unsigned long long left;
	unsigned long long right;
	if (a != a && b != b) return 1;
	memcpy(&left, &a, sizeof(left));
	memcpy(&right, &b, sizeof(right));
	return left == right;
}

static int same_float(float a, float b)
{
	unsigned int left;
	unsigned int right;
	if (a != a && b != b) return 1;
	memcpy(&left, &a, sizeof(left));
	memcpy(&right, &b, sizeof(right));
	return left == right;
}

#define FP_CHECK(expr)                                                                                                 \
	do                                                                                                                 \
	{                                                                                                                  \
		checks++;                                                                                                      \
		if (!(expr))                                                                                                   \
		{                                                                                                              \
			printf("FAIL FP line %d: %s\n", __LINE__, #expr);                                                          \
			return 1;                                                                                                  \
		}                                                                                                              \
	} while (0)

static int check_floating(void)
{
	static const unsigned long long patterns[] = {0,
	                                              0x8000000000000000ULL,
	                                              0x3ff0000000000000ULL,
	                                              0xbff0000000000000ULL,
	                                              0x400c000000000000ULL,
	                                              0xc00c000000000000ULL,
	                                              1,
	                                              0x0010000000000000ULL,
	                                              0x7ff0000000000000ULL,
	                                              0xfff0000000000000ULL,
	                                              0x7ff8000000000042ULL};
	static const unsigned long long integers[] = {0,
	                                              1,
	                                              0xff,
	                                              0x7fffffff,
	                                              0x80000000,
	                                              0xffffffff,
	                                              0x100000001ULL,
	                                              0x7fffffffffffffffULL,
	                                              0x8000000000000000ULL,
	                                              0x8000000000000401ULL,
	                                              0x8000008000000001ULL,
	                                              0xffffffffffffffffULL};
	static const double conversions[] = {-9223372036854775808.0,
	                                     -2147483648.0,
	                                     -65535.75,
	                                     -3.75,
	                                     -0.75,
	                                     0.0,
	                                     0.75,
	                                     3.75,
	                                     65535.75,
	                                     2147483647.0,
	                                     2147483648.0,
	                                     4294967295.0,
	                                     4294967296.0,
	                                     9223372036854773760.0,
	                                     9223372036854775808.0,
	                                     9223372036854777856.0,
	                                     18446744073709549568.0};
	int i;
	int j;
	int checks = 0;
	double p[3] = {1.0, 2.5, 4.0};
	float q[3] = {1.0f, 2.5f, 4.0f};
	for (i = 0; i < (int)(sizeof(patterns) / sizeof(patterns[0])); i++)
	{
		double a;
		float af;
		memcpy(&a, &patterns[i], sizeof(a));
		af = (float)a;
		FP_CHECK(same_double(fp_neg(a), -a));
		FP_CHECK(same_float(fp_negf(af), -af));
		FP_CHECK(fp_truth(a) == (a != 0.0));
		FP_CHECK(fp_bool(a) == (a != 0.0));
		FP_CHECK(same_double(fp_extend(af), (double)af));
		FP_CHECK(same_float(fp_truncate(a), (float)a));
		for (j = 0; j < (int)(sizeof(patterns) / sizeof(patterns[0])); j++)
		{
			double b;
			float bf;
			memcpy(&b, &patterns[j], sizeof(b));
			bf = (float)b;
			FP_CHECK(fp_cmp(a, b) ==
			         (a == b) + 2 * (a != b) + 4 * (a < b) + 8 * (a <= b) + 16 * (a > b) + 32 * (a >= b));
			FP_CHECK(fp_cmpf(af, bf) ==
			         (af == bf) + 2 * (af != bf) + 4 * (af < bf) + 8 * (af <= bf) + 16 * (af > bf) + 32 * (af >= bf));
			FP_CHECK(same_double(fp_add(a, b), a + b));
			FP_CHECK(same_double(fp_sub(a, b), a - b));
			FP_CHECK(same_double(fp_mul(a, b), a * b));
			FP_CHECK(same_float(fp_addf(af, bf), af + bf));
			FP_CHECK(same_float(fp_subf(af, bf), af - bf));
			FP_CHECK(same_float(fp_mulf(af, bf), af * bf));
			if (b != 0.0) FP_CHECK(same_double(fp_div(a, b), a / b));
			if (bf != 0.0f) FP_CHECK(same_float(fp_divf(af, bf), af / bf));
		}
	}
	for (i = 0; i < (int)(sizeof(integers) / sizeof(integers[0])); i++)
	{
		unsigned long long u = integers[i];
		long long s = (long long)u;
		FP_CHECK(same_double(fp_from_u64(u), (double)u));
		FP_CHECK(same_float(fp_from_u64f(u), (float)u));
		FP_CHECK(same_double(fp_from_i64(s), (double)s));
		FP_CHECK(same_float(fp_from_i64f(s), (float)s));
		FP_CHECK(same_double(fp_from_u32((unsigned int)u), (double)(unsigned int)u));
		FP_CHECK(same_float(fp_from_u32f((unsigned int)u), (float)(unsigned int)u));
		FP_CHECK(same_double(fp_from_i32((int)s), (double)(int)s));
		FP_CHECK(same_float(fp_from_i32f((int)s), (float)(int)s));
	}
	for (i = 0; i < (int)(sizeof(conversions) / sizeof(conversions[0])); i++)
	{
		double a = conversions[i];
		float af = (float)a;
		if (a >= -2147483648.0 && a < 2147483648.0) FP_CHECK(fp_to_i32(a) == (int)a);
		if (a >= 0 && a < 4294967296.0) FP_CHECK(fp_to_u32(a) == (unsigned int)a);
		if (a >= -9223372036854775808.0 && a < 9223372036854775808.0) FP_CHECK(fp_to_i64(a) == (long long)a);
		if (a >= 0 && a < 18446744073709551616.0) FP_CHECK(fp_to_u64(a) == (unsigned long long)a);
		if (af >= -2147483648.0f && af < 2147483648.0f) FP_CHECK(fp_to_i32f(af) == (int)af);
		if (af >= 0 && af < 4294967296.0f) FP_CHECK(fp_to_u32f(af) == (unsigned int)af);
		if (af >= -9223372036854775808.0f && af < 9223372036854775808.0f) FP_CHECK(fp_to_i64f(af) == (long long)af);
		if (af >= 0 && af < 18446744073709551616.0f) FP_CHECK(fp_to_u64f(af) == (unsigned long long)af);
	}
	FP_CHECK(fp_narrow(-101, 60000) == 59899.0);
	FP_CHECK(fp_call(3, 1.5, 2.5f, 7, 2.5, 0.5f) == 57.0);
	FP_CHECK(fp_indirect(native_fp, 1.5) == 57.0);
	FP_CHECK(fp_variadic(1.5, 2.5f) == 19.0);
	FP_CHECK(fp_pressure(3, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16) == 262.5);
	FP_CHECK(fp_memory(p + 1, q + 1, -1) == 8.0 && p[0] == 5.0 && q[0] == 3.0f);
	printf("pass floating point against MSVC (%d checks)\n", checks);
	return 0;
}

#undef FP_CHECK

int quotient32(int a, int b);
int remainder32(int a, int b);
unsigned int uquotient32(unsigned int a, unsigned int b);
unsigned int uremainder32(unsigned int a, unsigned int b);
long long quotient64(long long a, long long b);
long long remainder64(long long a, long long b);
unsigned long long uquotient64(unsigned long long a, unsigned long long b);
unsigned long long uremainder64(unsigned long long a, unsigned long long b);
unsigned int shift_left32(unsigned int value, int count);
unsigned int shift_right32(unsigned int value, int count);
int shift_signed32(int value, int count);
unsigned long long shift_left64(unsigned long long value, int count);
unsigned long long shift_right64(unsigned long long value, int count);
long long shift_signed64(long long value, int count);
int swap_quotient(int a, int b);
int third_divisor(int a, int b, int c);
int narrow_division(signed char a, short b);
unsigned long long divide_shift(unsigned long long a, unsigned long long b, int count);
long long arithmetic_pressure(long long a, long long b, long long c, long long d, long long e, long long f, long long g,
                              long long h, long long i, long long j, long long k, long long l, long long m, long long n,
                              long long p, long long q);

static int check_integer_arithmetic(void)
{
	static const long long signed_values[] =
		{LLONG_MIN, LLONG_MIN + 1, -4294967297LL, INT_MIN,      -101,     -7, -1, 0, 1, 2,
	     7,         101,           INT_MAX,       4294967297LL, LLONG_MAX};
	static const unsigned long long unsigned_values[] = {0,
	                                                     1,
	                                                     2,
	                                                     3,
	                                                     7,
	                                                     0x7fffffffu,
	                                                     0x80000000u,
	                                                     0xffffffffu,
	                                                     0x100000001ULL,
	                                                     0x7fffffffffffffffULL,
	                                                     0x8000000000000000ULL,
	                                                     ULLONG_MAX};
	int i;
	int j;
	int count;
	int cases = 0;
	for (i = 0; i < (int)(sizeof(signed_values) / sizeof(signed_values[0])); i += 1)
	{
		long long a = signed_values[i];
		int a32 = (int)a;
		for (j = 0; j < (int)(sizeof(signed_values) / sizeof(signed_values[0])); j += 1)
		{
			long long b = signed_values[j];
			int b32 = (int)b;
			/* Zero divisors and MIN/-1 are undefined C, not reference cases. */
			if (b != 0 && !(a == LLONG_MIN && b == -1))
			{
				if (quotient64(a, b) != a / b || remainder64(a, b) != a % b)
				{
					printf("FAIL signed64 %lld / %lld\n", a, b);
					return 1;
				}
				cases += 1;
			}
			if (b32 != 0 && !(a32 == INT_MIN && b32 == -1))
			{
				if (quotient32(a32, b32) != a32 / b32 || remainder32(a32, b32) != a32 % b32)
				{
					printf("FAIL signed32 %d / %d\n", a32, b32);
					return 2;
				}
				cases += 1;
			}
		}
		for (count = 0; count < 64; count += 1)
		{
			if (shift_signed64(a, count) != a >> count) return 3;
			if (count < 32 && shift_signed32(a32, count) != a32 >> count) return 4;
			cases += 1;
		}
	}
	for (i = 0; i < (int)(sizeof(unsigned_values) / sizeof(unsigned_values[0])); i += 1)
	{
		unsigned long long a = unsigned_values[i];
		unsigned int a32 = (unsigned int)a;
		for (j = 1; j < (int)(sizeof(unsigned_values) / sizeof(unsigned_values[0])); j += 1)
		{
			unsigned long long b = unsigned_values[j];
			unsigned int b32 = (unsigned int)b;
			if (uquotient64(a, b) != a / b || uremainder64(a, b) != a % b)
			{
				printf("FAIL unsigned64 %llu / %llu\n", a, b);
				return 5;
			}
			if (b32 != 0 && (uquotient32(a32, b32) != a32 / b32 || uremainder32(a32, b32) != a32 % b32))
			{
				printf("FAIL unsigned32 %u / %u\n", a32, b32);
				return 6;
			}
			for (count = 0; count < 64; count += 1)
			{
				if (divide_shift(a, b, count) != ((a / b << count) ^ (a % b >> count) ^ a ^ b)) return 7;
				cases += 1;
			}
		}
		for (count = 0; count < 64; count += 1)
		{
			if (shift_left64(a, count) != a << count || shift_right64(a, count) != a >> count) return 8;
			if (count < 32 && (shift_left32(a32, count) != a32 << count || shift_right32(a32, count) != a32 >> count))
				return 9;
			cases += 1;
		}
	}
	if (swap_quotient(-7, 101) != -14 || third_divisor(-101, 1234, 7) != 1220) return 10;
	if (narrow_division(-101, 7) != -17 || narrow_division(101, -7) != -11) return 11;
	if (arithmetic_pressure(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, -101, 7) != -7) return 12;
	printf("pass integer arithmetic against MSVC (%d input cases)\n", cases);
	return 0;
}

long long native_mix(long long a, long long b, long long c, long long d, long long e, long long f)
{
	if (((ULONG_PTR)_AddressOfReturnAddress() & 15) != 8) return -1000000;
	return a + b * 2 + c * 3 + d * 4 + e * 5 + f * 6;
}

int native_narrow(signed char a, unsigned short b, int c, long long d, signed char e, unsigned short f)
{
	return a == -101 && b == 60000 && c == -123456 && d == 0x123456789abcdefLL && e == -99 && f == 61000;
}

void native_store(int* p, int value)
{
	*p = value + 1;
}

int native_unwind_probe(void)
{
	CONTEXT context;
	DWORD64 image;
	DWORD64 establisher;
	PVOID handler;
	PRUNTIME_FUNCTION entry;
	/* MASM has no unwind metadata; still exercise each caller's ABI/value path. */
	if (!unwind_enabled) return 100;
	RtlCaptureContext(&context);
	entry = RtlLookupFunctionEntry(context.Rip, &image, NULL);
	if (entry == NULL) return -1;
	RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, context.Rip, entry, &context, &handler, &establisher, NULL);
	if (context.Rip != (DWORD64)_ReturnAddress()) return -2;
	entry = RtlLookupFunctionEntry(context.Rip, &image, NULL);
	if (entry == NULL || image + entry->BeginAddress != expected_unwind_function) return -3;
	RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, context.Rip, entry, &context, &handler, &establisher, NULL);
	if (context.Rsp != expected_unwind_rsp) return -4;
	return 100;
}

static unsigned int unwind_u32(const unsigned char* bytes)
{
	return (unsigned int)bytes[0] | ((unsigned int)bytes[1] << 8) | ((unsigned int)bytes[2] << 16) |
	       ((unsigned int)bytes[3] << 24);
}

static int check_unwind_buffer(DWORD64 function, DWORD64* stack, size_t stack_bytes)
{
	DWORD64 image;
	PRUNTIME_FUNCTION entry = RtlLookupFunctionEntry(function, &image, NULL);
	CONTEXT context;
	PVOID handler;
	DWORD64 establisher;
	unsigned char* info;
	unsigned int frame = 0;
	unsigned int xmm_saves = 0;
	int cursor;
	if (entry == NULL) return 1;
	info = (unsigned char*)(image + entry->UnwindData);
	memset(&context, 0, sizeof(context));
	memset(stack, 0, stack_bytes);
	if (info[0] != 1 || info[3] != 0) return 2;
	for (cursor = 0; cursor < info[2]; cursor += 1)
	{
		unsigned char* code = info + 4 + cursor * 2;
		int op = code[1] & 15;
		if (op == 1)
		{
			if ((code[1] >> 4) == 0)
			{
				frame = ((unsigned int)code[2] | ((unsigned int)code[3] << 8)) * 8;
				if (frame <= 128) return 11;
				cursor += 1;
			}
			else if ((code[1] >> 4) == 1)
			{
				frame = unwind_u32(code + 2);
				if (frame < 524288) return 12;
				cursor += 2;
			}
			else return 13;
		}
		else if (op == 2)
		{
			frame = (unsigned int)(code[1] >> 4) * 8 + 8;
		}
		else if (op == 4 || op == 5)
		{
			unsigned int offset = op == 5 ? unwind_u32(code + 2)
			                              : ((unsigned int)code[2] | ((unsigned int)code[3] << 8)) * 8;
			if (offset >= stack_bytes) return 3;
			stack[offset / 8] = 0x10000u + (code[1] >> 4);
			cursor += op == 5 ? 2 : 1;
		}
		else if (op == 8 || op == 9)
		{
			unsigned int offset = op == 9 ? unwind_u32(code + 2)
			                              : ((unsigned int)code[2] | ((unsigned int)code[3] << 8)) * 16;
			if (offset > stack_bytes - 16) return 8;
			xmm_saves |= 1u << (code[1] >> 4);
			stack[offset / 8] = 0x20000u + (code[1] >> 4);
			stack[offset / 8 + 1] = 0x30000u + (code[1] >> 4);
			cursor += op == 9 ? 2 : 1;
		}
		else if (op != 0 || code[1] != 0x50) return 4;
	}
	if (frame + 16 > stack_bytes) return 5;
	if (function == (DWORD64)probe_small && frame != 4080) return 14;
	if (function == (DWORD64)probe_page && frame != 4096) return 15;
	if (function == (DWORD64)probe_near && frame != 524272) return 16;
	if (function == (DWORD64)probe_far && frame != 524288) return 17;
	stack[frame / 8] = 0x12345678;
	stack[frame / 8 + 1] = 0x87654321;
	context.Rip = image + entry->BeginAddress + info[1];
	context.Rsp = (DWORD64)stack;
	RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, context.Rip, entry, &context, &handler, &establisher, NULL);
	if (context.Rip != 0x87654321 || context.Rbp != 0x12345678 || context.Rsp != (DWORD64)stack + frame + 16) return 6;
	for (cursor = 0; cursor < info[2]; cursor += 1)
	{
		unsigned char* code = info + 4 + cursor * 2;
		int op = code[1] & 15;
		if (op == 4 || op == 5)
		{
			DWORD64 restored = 0;
			int reg = code[1] >> 4;
			if (reg == 3) restored = context.Rbx;
			if (reg == 6) restored = context.Rsi;
			if (reg == 7) restored = context.Rdi;
			if (reg == 12) restored = context.R12;
			if (reg == 13) restored = context.R13;
			if (reg == 14) restored = context.R14;
			if (reg == 15) restored = context.R15;
			if (restored != 0x10000u + reg) return 7;
			cursor += op == 5 ? 2 : 1;
		}
		else if (op == 8 || op == 9)
		{
			int reg = code[1] >> 4;
			if (context.FltSave.XmmRegisters[reg].Low != 0x20000u + reg ||
			    context.FltSave.XmmRegisters[reg].High != 0x30000u + reg)
				return 9;
			cursor += op == 9 ? 2 : 1;
		}
		else if (op == 1) cursor += (code[1] >> 4) == 1 ? 2 : 1;
	}
	if (function == (DWORD64)fp_pressure && xmm_saves != 0xffc0u) return 10;
	if (frame >= 4096)
	{
		static const int before_allocation[] = {4, 9, 14};
		unsigned char* body = (unsigned char*)(image + entry->BeginAddress);
		if (body[0] != 0x55 || body[4] != 0xb8 || body[9] != 0xe8) return 19;
		for (cursor = 0; cursor < 3; cursor++)
		{
			memset(&context, 0, sizeof(context));
			context.Rsp = (DWORD64)stack + frame;
			context.Rip = image + entry->BeginAddress + before_allocation[cursor];
			RtlVirtualUnwind(UNW_FLAG_NHANDLER, image, context.Rip, entry, &context, &handler, &establisher, NULL);
			if (context.Rip != 0x87654321 || context.Rbp != 0x12345678 || context.Rsp != (DWORD64)stack + frame + 16)
				return 20;
		}
	}
	return 0;
}

static int check_unwind(DWORD64 function)
{
	size_t size = 1024 * 1024 + 16;
	DWORD64* stack;
	int result;
	if (!unwind_enabled) return 0;
	stack = (DWORD64*)malloc(size);
	if (stack == NULL) return 18;
	result = check_unwind_buffer(function, stack, size);
	free(stack);
	return result;
}

static DWORD WINAPI probe_worker(void* unused)
{
	CONTEXT context;
	(void)unused;
	RtlCaptureContext(&context);
	expected_unwind_rsp = context.Rsp;
	expected_unwind_function = (DWORD64)probe_mixed;
	if (probe_mixed(1, 2.5, 3.5f, 4, 5.5, 6.5f) != 123.0) return 1;
	if (probe_small(7) != 15 || probe_page(7) != 15 || probe_near(7) != 15 || probe_far(7) != 15) return 2;
	return 0;
}

static int check_memory_stack(void)
{
	unsigned char source[41];
	unsigned char target[41];
	HANDLE thread;
	DWORD exit_code;
	DWORD wait;
	int i;
	for (i = 0; i < 41; i++) source[i] = (unsigned char)(i * 7);
	memset(target, 0xa5, sizeof(target));
	native_copy((struct NativeBytes*)(target + 1), (struct NativeBytes*)(source + 2));
	if (memcmp(target + 1, source + 2, 37) != 0 || target[0] != 0xa5 || target[38] != 0xa5 || target[39] != 0xa5 ||
	    target[40] != 0xa5)
		return 1;
	native_copy((struct NativeBytes*)(target + 1), (struct NativeBytes*)(target + 1));
	if (memcmp(target + 1, source + 2, 37) != 0) return 2;
	if (native_partial(19) != 134 || native_partial(-7) != 108) return 3;
	if (check_unwind((DWORD64)probe_small) || check_unwind((DWORD64)probe_page) || check_unwind((DWORD64)probe_near) ||
	    check_unwind((DWORD64)probe_far) || check_unwind((DWORD64)probe_mixed))
		return 4;
	/* Touching the bottom first on a fresh, small-commit stack requires probing. */
	thread = CreateThread(NULL, 4096, probe_worker, NULL, 0, NULL);
	if (thread == NULL) return 5;
	wait = WaitForSingleObject(thread, 10000);
	if (wait != WAIT_OBJECT_0)
	{
		fprintf(stderr, "stack probe thread did not finish: %lu\n", wait);
		ExitProcess(1);
	}
	if (!GetExitCodeThread(thread, &exit_code))
	{
		CloseHandle(thread);
		return 6;
	}
	CloseHandle(thread);
	if (exit_code == 0) puts("pass aggregate copies, zero initialization and stack growth");
	return exit_code == 0 ? 0 : 7;
}

int main(int argc, char** argv)
{
	CONTEXT context;
	unsigned long long value = 0xfedcba9876543210ULL;
	signed char byte = -103;
	short word = -30001;
	unsigned char unsigned_byte = 201;
	unsigned short unsigned_word = 60000;
	int local[4] = {10, 20, 30, 40};
	if (argc == 2 && strcmp(argv[1], "--skip-unwind") == 0)
	{
		unwind_enabled = 0;
	}
	else if (argc != 1)
	{
		fprintf(stderr, "Usage: native-harness [--skip-unwind]\n");
		return 2;
	}
	if (add(20, 22) != 42 || callback(20, 22) != 42) return 1;
	if (size(3) != 50 || hidden != 1000) return 2;
	if (arithmetic(37, 11) != 26 * 13 + (37 & 11)) return 3;
	if (bits(value) != (~(value ^ (value >> 11)) << 3)) return 4;
	if (signed_shift(-123456) != -((123456LL + 127) >> 7) || negate(23) != -23) return 5;
	if (widen(-123) != -123 || zero_extend(0x80000000u) != 2147483648ULL) return 6;
	if (narrow(value) != (unsigned int)value) return 7;
	if (read_byte(&byte) != byte || read_word(&word) != word) return 8;
	if (read_index(local + 2, -1) != 20) return 9;
	store_index(local, 3, 71);
	store_constant(local, 1);
	if (local[3] != 71 || local[1] != 123) return 10;
	if (middle != values + 2 || *middle != 7) return 11;
	if (record.tag != 23 || record.pointer != values + 1 || *record.pointer != 5) return 12;
	if (many(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14) != 41) return 13;
	if (local_address(72) != 73) return 14;
	if (check_unwind((DWORD64)many) != 0) return 15;
	if (spill_store(local, 2, 200, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12) != 278 || local[2] != 200) return 16;
	if (read_unsigned_byte(&unsigned_byte) != 201) return 17;
	store_byte(&unsigned_byte, 240);
	store_word(&unsigned_word, 61000);
	if (unsigned_byte != 240 || unsigned_word != 61000) return 18;
	if (call_native(1) != 87 || call_native(-3) != -9) return 19;
	if (call_indirect(native_mix, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14) != 273) return 20;
	if (pressure_loop(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14) != 105 ||
	    pressure_loop(3, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14) != 441)
		return 21;
	if (!call_narrow(-101, 60000, -123456, 0x123456789abcdefLL, -99, 61000)) return 22;
	if (call_void(41) != 42) return 23;
	if (check_unwind((DWORD64)call_indirect) != 0 || check_unwind((DWORD64)pressure_loop) != 0) return 24;
	RtlCaptureContext(&context);
	expected_unwind_rsp = context.Rsp;
	expected_unwind_function = (DWORD64)unwind_caller;
	if (unwind_caller(37) != 137) return 25;
	{
		int result = check_integer_arithmetic();
		if (result != 0)
		{
			printf("FAIL integer arithmetic check %d\n", result);
			return 26;
		}
	}
	if (check_floating() != 0) return 27;
	if (check_unwind((DWORD64)fp_pressure) != 0) return 28;
	expected_unwind_function = (DWORD64)fp_unwind;
	if (fp_unwind(37.5) != 137.5) return 29;
	{
		int result = check_memory_stack();
		if (result != 0)
		{
			printf("FAIL memory/stack check %d\n", result);
			return 30;
		}
	}
	puts("native interoperability passed");
	return 0;
}
