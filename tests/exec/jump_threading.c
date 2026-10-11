#include <stdio.h>

/* Conditions whose parts decide the branch: && and || nested and negated,
   constants returned by inlined functions, and values that outlive the test. */

static int trace_count;

static int seen(int value)
{
	trace_count += 1;
	return value;
}

static int is_vowel(int c)
{
	return c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u';
}

static int classify(int c)
{
	if (c < 0) return -1;
	if (c >= '0' && c <= '9') return 0;
	if (is_vowel(c)) return 2;
	return c >= 'a' && c <= 'z';
}

static int nested(int a, int b, int c, int d)
{
	int result = 0;
	if ((a && b) || (c && d)) result += 1;
	if (!(a || b) && !(c && !d)) result += 2;
	if ((a || (b && c)) && (d || !a)) result += 4;
	if ((a ? b : c) || d) result += 8;
	return result;
}

/* The test's value is also used after it. */
static int kept(int a, int b)
{
	int both = a > 2 && b > 2;
	int total = both * 100;
	if (both) total += a;
	else total -= b;
	return total + both;
}

/* The blocks the test leads to start with phis of their own. */
static int merged(int a, int b, int c)
{
	int x = a;
	if (a > 0 || (b > 0 && seen(c) > 0)) x += b;
	return x * 10 + c;
}

static int classes(const char* text)
{
	int sum = 0;
	while (*text != 0 && *text != '!')
	{
		int kind = classify(*text);
		if (kind == 2 || kind == 0) sum += 3;
		else if (kind != -1 && *text != ' ') sum += 1;
		text += 1;
	}
	return sum;
}

static int find(const int* data, int count, int wanted)
{
	int index = 0;
	int found = 0;
	do
	{
		if (data[index] == wanted || (data[index] < 0 && wanted < 0)) found = 1;
		else index += 1;
	} while (!found && index < count);
	return found ? index : -1;
}

static int flagged(int count)
{
	int running = 1;
	int steps = 0;
	while (running)
	{
		steps += count;
		if (steps > 20 || (steps & 7) == 5) running = 0;
	}
	return steps;
}

/* Constants narrower than an int, on both sides of zero. */
static int narrow(int a)
{
	unsigned int all = a > 3 ? 0xffffffffu : 7u;
	signed char low = a > 5 ? -1 : 1;
	unsigned char high = a > 7 ? 255 : 0;
	int result = 0;
	if (all == 0xffffffffu) result += 1;
	if (low == -1) result += 2;
	if (high != 255) result += 4;
	return result;
}

static int switched(int a)
{
	int kind;
	switch (a)
	{
	case 1: kind = 0; break;
	case 2: kind = 5; break;
	case 3: kind = a; break;
	default: kind = 5; break;
	}
	if (kind == 5) return 50 + a;
	return kind ? 60 : 70;
}

int main(void)
{
	static const int data[5] = {4, 9, -3, 7, 1};
	int bits;
	int a;
	for (bits = 0; bits < 16; bits += 1) printf("%d ", nested(bits & 1, bits & 2, bits & 4, bits & 8));
	printf("\n%d %d %d %d\n", kept(3, 3), kept(3, 1), kept(1, 9), kept(9, 9));
	for (a = -1; a < 2; a += 1) printf("%d %d %d ", merged(a, 1, 1), merged(a, 1, -1), merged(a, -1, 5));
	printf("%d\n", trace_count);
	printf("%d %d\n", classes("hello 42 worlds! not this"), classes(""));
	printf("%d %d %d %d\n", find(data, 5, 9), find(data, 5, -8), find(data, 5, 1), find(data, 5, 2));
	printf("%d %d %d\n", flagged(1), flagged(3), flagged(8));
	for (a = 2; a < 9; a += 1) printf("%d ", narrow(a));
	for (a = 0; a < 5; a += 1) printf("%d ", switched(a));
	printf("\n");
	return 0;
}
