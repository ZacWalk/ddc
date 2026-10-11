/* Register pressure: more live values than registers, in loops and across
   calls, bytes where only some registers have byte halves, and phi copies
   that rotate values around a loop. */
#include "dostest.h"

static volatile unsigned seed = 3;

static unsigned identity(unsigned value)
{
	return value;
}

static unsigned long many_longs(unsigned n)
{
	unsigned long a = n;
	unsigned long b = n * 2UL;
	unsigned long c = n * 3UL;
	unsigned long d = n * 4UL;
	unsigned long e = n * 5UL;
	unsigned long f = 100000UL;
	int i;
	for (i = 0; i < 10; i++)
	{
		a += b;
		b += c;
		c += d;
		d += e;
		e += f;
		f -= a;
	}
	return a ^ b ^ c ^ d ^ e ^ f;
}

static unsigned many_ints(unsigned s)
{
	unsigned v0 = s;
	unsigned v1 = s + 1;
	unsigned v2 = s + 2;
	unsigned v3 = s + 3;
	unsigned v4 = s + 4;
	unsigned v5 = s + 5;
	unsigned v6 = s + 6;
	unsigned v7 = s + 7;
	unsigned v8 = s + 8;
	unsigned v9 = s + 9;
	int i;
	for (i = 0; i < 5; i++)
	{
		v0 += v9;
		v1 += v0;
		v2 ^= v1;
		v3 += v2;
		v4 -= v3;
		v5 += v4 << 1;
		v6 ^= v5 >> 2;
		v7 += v6;
		v8 *= v7 | 1;
		v9 += v8;
	}
	return v0 ^ v1 ^ v2 ^ v3 ^ v4 ^ v5 ^ v6 ^ v7 ^ v8 ^ v9;
}

static unsigned across_calls(unsigned x)
{
	unsigned a = identity(x);
	unsigned b = identity(x + 1);
	unsigned c = identity(x + 2);
	unsigned d = identity(x + 3);
	unsigned e = identity(x + 4);
	return a + identity(b) * 2 + c * 3 + identity(d) * 4 + e * 5;
}

static unsigned long across_calls_long(unsigned x)
{
	unsigned long a = identity(x) * 65536UL;
	unsigned long b = identity(x + 1) + 70000UL;
	unsigned long c = a + b;
	return a + identity(1) + b * 2 + c * identity(3);
}

static int rotate(int n)
{
	int a = 1;
	int b = 2;
	int c = 3;
	while (n-- > 0)
	{
		int t = a;
		a = b;
		b = c;
		c = t;
	}
	return a * 100 + b * 10 + c;
}

static unsigned long rotate_long(int n)
{
	unsigned long a = 0x11111111UL;
	unsigned long b = 0x22222222UL;
	while (n-- > 0)
	{
		unsigned long t = a;
		a = b;
		b = t + 1;
	}
	return a - b;
}

static unsigned char bytes_live(unsigned char a, unsigned char b, unsigned char c, unsigned char d, unsigned char e)
{
	unsigned char i;
	for (i = 0; i < 20; i++)
	{
		a += b;
		b ^= c;
		c -= d;
		d += e;
		e = (unsigned char)(e * 3);
	}
	return (unsigned char)(a ^ b ^ c ^ d ^ e);
}

static int signed_bytes(signed char a, signed char b, signed char c, signed char d)
{
	int count = 0;
	int i;
	for (i = 0; i < 8; i++)
	{
		if (a < b) count += 1;
		if (c > d) count += 10;
		a = (signed char)(a + 37);
		b = (signed char)(b - 11);
		c = (signed char)(c >> 1);
		d = (signed char)(d * 5);
	}
	return count;
}

static char store_bytes(char* out, int count)
{
	char first = 'a';
	char second = 'B';
	char third = '0';
	int i;
	for (i = 0; i < count; i++)
	{
		out[3 * i] = first;
		out[3 * i + 1] = second;
		out[3 * i + 2] = third;
		first++;
		second++;
		third++;
	}
	out[3 * count] = '\0';
	return (char)(first + second + third);
}

/* A value that could take over an operand's register, but finds no second
   register for its high word, leaves the operand's register alone. */
static volatile unsigned long gl1 = 0x11112222UL;
static volatile unsigned long gl2 = 0x33334444UL;
static volatile unsigned long gl3 = 0x01010101UL;
static volatile unsigned long gl4 = 0x00020003UL;
static volatile unsigned long gl5;
static volatile unsigned long gl6;
static volatile unsigned long gl7;
static volatile unsigned long gl8;
static volatile int shifted;
static volatile int divided;
static volatile int number = 0x1234;
static volatile int amount = 5;

static int crowded_longs(void)
{
	int v1 = (int)identity(1);
	int v2 = (int)identity(2);
	int value = number;
	unsigned long a = gl1 + gl2;
	unsigned long c;
	gl7 = a ^ gl3;
	c = a - gl4;
	if (value != 0) value = value << amount;
	shifted = value;
	gl5 = c;
	gl6 = c + gl1;
	gl8 = c ^ gl2;
	divided = number / amount;
	return v1 - v2;
}

int main(void)
{
	char text[40];
	CHECK(crowded_longs() == -1);
	CHECK(gl5 == 0x44426663UL);
	CHECK(gl6 == 0x55538885UL);
	CHECK(gl8 == 0x77712227UL);
	CHECK(many_longs(seed) == 0xfc2eaa03UL);
	CHECK(many_ints(seed) == 0x91e8U);
	CHECK(across_calls(seed) == 3 + 8 + 15 + 24 + 35);
	CHECK(across_calls_long(seed) == 0x115745UL);
	CHECK(rotate((int)seed * 3 + 1) == 231);
	CHECK(rotate_long((int)seed) == 0x11111110UL);
	CHECK(bytes_live((unsigned char)seed, 200, 17, 99, 250) == 0x01);
	CHECK(signed_bytes((signed char)seed, -100, 120, -3) == 65);
	CHECK(store_bytes(text, (int)seed) == (char)('d' + 'E' + '3'));
	CHECK(text[0] == 'a' && text[4] == 'C' && text[8] == '2' && text[9] == '\0');
	return test_result();
}
