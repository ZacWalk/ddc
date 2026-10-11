/* Functions that take variable arguments: in registers, on the stack, forwarded
   as a va_list, and structures among them. */

typedef char *va_list;
#define va_start(ap, last) ((void)((ap) = __args(last)))
#define va_arg(ap, type)                                                                                              \
	(*(type *)(sizeof(type) > 8 || (sizeof(type) & (sizeof(type) - 1)) ? *(void **)(((ap) += 8) - 8)                  \
	                                                                   : (void *)(((ap) += 8) - 8)))
#define va_end(ap) ((void)((ap) = 0))
#define va_copy(to, from) ((void)((to) = (from)))

int vsnprintf(char *buffer, unsigned long long size, const char *format, va_list arguments);
int printf(const char *format, ...);
int strcmp(const char *left, const char *right);

typedef struct { int a, b; } Pair;
typedef struct { long long a, b, c; } Wide;

static int sum(int count, ...)
{
	va_list ap;
	int total = 0;
	va_start(ap, count);
	while (count-- > 0) total += va_arg(ap, int);
	va_end(ap);
	return total;
}

int after_four(int a, int b, int c, int d, int e, ...)
{
	va_list ap;
	int first;
	va_start(ap, e);
	first = va_arg(ap, int);
	return a + b + c + d + e + first * 100 + va_arg(ap, int) * 1000;
}

double mixed(const char *kinds, ...)
{
	va_list ap, again;
	double total = 0;
	int pass;
	va_start(ap, kinds);
	va_copy(again, ap);
	for (pass = 0; pass < 2; pass += 1)
	{
		const char *kind;
		for (kind = kinds; *kind != 0; kind += 1)
		{
			if (*kind == 'i') total += va_arg(ap, int);
			if (*kind == 'd') total += va_arg(ap, double);
			if (*kind == 'l') total += (double)va_arg(ap, long long);
			if (*kind == 'p') total += va_arg(ap, Pair).b;
			if (*kind == 'w') total += (double)va_arg(ap, Wide).c;
		}
		ap = again;
	}
	return total;
}

Wide returned(int count, ...)
{
	Wide w = { 0 };
	va_list ap;
	va_start(ap, count);
	w.a = va_arg(ap, long long);
	w.b = count;
	w.c = va_arg(ap, int);
	return w;
}

int format(char *buffer, int size, const char *text, ...)
{
	va_list ap;
	int length;
	va_start(ap, text);
	length = vsnprintf(buffer, (unsigned long long)size, text, ap);
	va_end(ap);
	return length;
}

int nothing(int a, ...) { return a; }

int main(void)
{
	char text[64];
	Pair p = { 3, 4 };
	Wide w = { 5, 6, 7 };
	int (*indirect)(int, ...) = sum;
	if (sum(0) != 0 || sum(3, 1, 2, 3) != 6 || sum(7, 1, 2, 3, 4, 5, 6, 7) != 28) return 1;
	if (after_four(1, 2, 3, 4, 5, 6, 7) != 7615) return 2;
	if (mixed("idlpwid", 1, 0.5, 1LL << 33, p, w, 2, 0.25) != 2 * (1 + 0.5 + 8589934592.0 + 4 + 7 + 2 + 0.25)) return 3;
	w = returned(9, 1LL << 40, 8);
	if (w.a != 1LL << 40 || w.b != 9 || w.c != 8) return 4;
	if (format(text, 64, "%d %s %.2f %lld", 7, "seven", 7.25, 1LL << 40) != 26) return 5;
	if (strcmp(text, "7 seven 7.25 1099511627776") != 0) return 6;
	if (indirect(2, 20, 22) != 42 || nothing(5, 6, 7.0) != 5) return 7;
	printf("%s\n", text);
	return 0;
}
