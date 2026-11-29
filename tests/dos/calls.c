/* Calls: arguments of every width, results in AX, DX:AX and wider, function
   pointers in variables, tables and structures, and variadic functions that
   walk their arguments the way libdos's <stdarg.h> does. */
#include "dostest.h"

typedef char* va_list;
#define va_start(ap, last) ((ap) = __args(last))
#define va_arg(ap, type) (*(type*)(((ap) += sizeof(type)) - sizeof(type)))
#define va_end(ap) ((void)0)

typedef int (*binary_fn)(int, int);

struct operation
{
	char symbol;
	binary_fn apply;
};

static volatile int three = 3;

static int add(int a, int b) { return a + b; }
static int subtract(int a, int b) { return a - b; }
static int multiply(int a, int b) { return a * b; }

static const struct operation operations[] = {{'+', add}, {'-', subtract}, {'*', multiply}};

static binary_fn pick(char symbol)
{
	int i;
	for (i = 0; i < 3; i++)
		if (operations[i].symbol == symbol) return operations[i].apply;
	return 0;
}

static int fold(binary_fn function, const int* values, int count)
{
	int total = values[0];
	int i;
	for (i = 1; i < count; i++) total = function(total, values[i]);
	return total;
}

static long mixed(char c, int i, long l, unsigned char u, long long ll, short s)
{
	return c + i + l + u + (long)(ll >> 32) + s;
}

static long long wide(long long a, long long b)
{
	return a * 3 - b;
}

static unsigned long pair(unsigned high, unsigned low)
{
	return ((unsigned long)high << 16) | low;
}

static char narrow(int value)
{
	return (char)(value + 1);
}

static int sum(int count, ...)
{
	va_list ap;
	int total = 0;
	va_start(ap, count);
	while (count-- > 0) total += va_arg(ap, int);
	va_end(ap);
	return total;
}

/* A small formatter: %d, %u, %x, %ld, %lu, %s and %c into a buffer. */
static int format(char* out, const char* text, ...)
{
	va_list ap;
	char* start = out;
	va_start(ap, text);
	for (; *text; text++)
	{
		int is_long = 0;
		unsigned long value;
		int base = 10;
		char digits[12];
		int count = 0;
		if (*text != '%')
		{
			*out++ = *text;
			continue;
		}
		text++;
		if (*text == 'l')
		{
			is_long = 1;
			text++;
		}
		if (*text == 's')
		{
			const char* s = va_arg(ap, const char*);
			while (*s) *out++ = *s++;
			continue;
		}
		if (*text == 'c')
		{
			*out++ = (char)va_arg(ap, int);
			continue;
		}
		if (*text == 'd')
		{
			long signed_value = is_long ? va_arg(ap, long) : va_arg(ap, int);
			if (signed_value < 0)
			{
				*out++ = '-';
				signed_value = -signed_value;
			}
			value = (unsigned long)signed_value;
		}
		else
		{
			value = is_long ? va_arg(ap, unsigned long) : va_arg(ap, unsigned);
			if (*text == 'x') base = 16;
		}
		do
		{
			digits[count++] = "0123456789abcdef"[(int)(value % base)];
			value /= base;
		} while (value);
		while (count) *out++ = digits[--count];
	}
	*out = '\0';
	va_end(ap);
	return (int)(out - start);
}

static int compare_text(const char* left, const char* right)
{
	while (*left && *left == *right)
	{
		left++;
		right++;
	}
	return *left - *right;
}

static int apply_twice(int (*function)(int), int value)
{
	return function(function(value));
}

static int square(int value) { return value * value; }

int main(void)
{
	static const int values[] = {2, 3, 4, 5};
	char text[80];
	binary_fn chosen;
	int (*table[3])(int, int);
	int i;

	CHECK(pick('+')(three, 4) == 7 && pick('-')(three, 4) == -1 && pick('*')(three, 4) == 12 && pick('/') == 0);
	CHECK(fold(add, values, 4) == 14 && fold(multiply, values, 4) == 120 && fold(subtract, values, three) == -5);
	chosen = multiply;
	CHECK((*chosen)(6, 7) == 42 && chosen == multiply && chosen != add);
	table[0] = add;
	table[1] = subtract;
	table[2] = multiply;
	for (i = 0; i < 3; i++) CHECK(table[i](10, three) == operations[i].apply(10, 3));

	CHECK(mixed(-1, 1000, 100000L, 200, 0x500000000LL, -5) == -1 + 1000 + 100000L + 200 + 5 - 5);
	CHECK(wide(0x100000000LL, 1) == 0x2ffffffffLL);
	CHECK(pair(0x1234, 0xabcd) == 0x1234abcdUL);
	CHECK(narrow(127) == -128 && narrow(three) == 4);
	CHECK(apply_twice(square, three) == 81);

	CHECK(sum(0) == 0 && sum(1, 5) == 5 && sum(4, 1, 2, 3, 4) == 10 && sum(3, -1, -2, three) == 0);
	CHECK(format(text, "a%db", 42) == 4 && compare_text(text, "a42b") == 0);
	format(text, "%d|%u|%x|%ld|%lu|%s|%c", -12, 40000U, 0xbeefU, -100000L, 3000000000UL, "str", 'Z');
	CHECK(compare_text(text, "-12|40000|beef|-100000|3000000000|str|Z") == 0);
	format(text, "%lx/%d", 0xdeadbeefUL, three);
	CHECK(compare_text(text, "deadbeef/3") == 0);
	return test_result();
}
