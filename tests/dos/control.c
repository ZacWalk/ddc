/* Control flow: loops, switches dense and sparse, goto, recursion, short
   circuits and conditional expressions. */
#include "dostest.h"

static volatile int seven = 7;
static volatile int minus = -3;
static volatile long big = 100000L;
static int trace[16];
static int traced;

static int note(int value)
{
	if (traced < 16) trace[traced] = value;
	traced += 1;
	return value;
}

static int fib(int n)
{
	return n < 2 ? n : fib(n - 1) + fib(n - 2);
}

static long factorial(int n)
{
	if (n <= 1) return 1;
	return n * factorial(n - 1);
}

static unsigned ackermann(unsigned m, unsigned n)
{
	if (m == 0) return n + 1;
	if (n == 0) return ackermann(m - 1, 1);
	return ackermann(m - 1, ackermann(m, n - 1));
}

static int is_odd(int n);

static int is_even(int n)
{
	return n == 0 ? 1 : is_odd(n - 1);
}

static int is_odd(int n)
{
	return n == 0 ? 0 : is_even(n - 1);
}

static int dense(int value)
{
	switch (value)
	{
	case 0: return 10;
	case 1: return 11;
	case 2:
	case 3: return 23;
	case 4: return 14;
	case 5: return 15;
	case 6: return 16;
	case 7: return 17;
	default: return -1;
	}
}

static long sparse(long value)
{
	switch (value)
	{
	case -100000L: return 1;
	case -1: return 2;
	case 0: return 3;
	case 1000: return 4;
	case 65536L: return 5;
	case 100000L: return 6;
	default: return 0;
	}
}

static int fall_through(int value)
{
	int total = 0;
	switch (value)
	{
	case 1: total += 1;
	case 2: total += 2;
	case 3:
		total += 3;
		break;
	case 4: total += 4;
	default: total += 100;
	}
	return total;
}

static int byte_switch(unsigned char value)
{
	switch (value)
	{
	case 'a': return 1;
	case 'z': return 26;
	case 200: return 200;
	case 255: return 255;
	}
	return 0;
}

static int nested(int a, int b)
{
	switch (a)
	{
	case 1:
		switch (b)
		{
		case 1: return 11;
		case 2: return 12;
		}
		return 10;
	case 2: return 20;
	}
	return 0;
}

static int loops(int limit)
{
	int total = 0;
	int i;
	int j;
	for (i = 0; i < limit; i++)
	{
		if (i == 3) continue;
		if (i == 8) break;
		total += i;
	}
	i = 0;
	while (i < limit) i += 3;
	total += i * 100;
	j = 0;
	do
	{
		j++;
	} while (j < 5);
	total += j * 1000;
	for (i = 0; i < 4; i++)
		for (j = 0; j < 4; j++)
		{
			if (j > i) break;
			total += 100;
		}
	return total;
}

static int with_goto(int n)
{
	int count = 0;
again:
	count += 1;
	if (--n > 0) goto again;
	return count;
}

static unsigned count_down(unsigned n)
{
	unsigned steps = 0;
	while (n--) steps++;
	return steps;
}

static long long sum_squares(int n)
{
	long long total = 0;
	int i;
	for (i = 1; i <= n; i++) total += (long long)i * i;
	return total;
}

int main(void)
{
	int i;
	CHECK(fib(seven * 3) == 10946);
	CHECK(factorial(12) == 479001600L);
	CHECK(ackermann(2, 3) == 9);
	CHECK(ackermann(3, 3) == 61);
	CHECK(is_even(seven * 10) && is_odd(seven * 11));
	for (i = -1; i <= 8; i++)
	{
		static const int expected[] = {-1, 10, 11, 23, 23, 14, 15, 16, 17, -1};
		CHECK(dense(i) == expected[i + 1]);
	}
	CHECK(sparse(-big) == 1 && sparse(minus / 3) == 2 && sparse(0) == 3);
	CHECK(sparse(1000) == 4 && sparse(65536L) == 5 && sparse(big) == 6 && sparse(big + 1) == 0);
	CHECK(fall_through(1) == 6 && fall_through(2) == 5 && fall_through(3) == 3);
	CHECK(fall_through(4) == 104 && fall_through(9) == 100);
	CHECK(byte_switch('a') == 1 && byte_switch('z') == 26 && byte_switch(200) == 200);
	CHECK(byte_switch(255) == 255 && byte_switch(1) == 0);
	CHECK(nested(1, 1) == 11 && nested(1, 2) == 12 && nested(1, 3) == 10 && nested(2, 0) == 20);
	CHECK(nested(5, 5) == 0);
	CHECK(loops(seven + 3) == 25 + 1200 + 5000 + 1000);
	CHECK(with_goto(seven) == 7);
	CHECK(count_down(1000) == 1000);
	CHECK(sum_squares(100) == 338350);

	traced = 0;
	CHECK((note(1) && note(0) && note(2)) == 0);
	CHECK((note(0) || note(3) || note(4)) == 1);
	CHECK(traced == 4 && trace[0] == 1 && trace[1] == 0 && trace[2] == 0 && trace[3] == 3);
	CHECK((seven > 5 ? note(5) : note(6)) == 5 && trace[4] == 5);
	CHECK((note(7), note(8)) == 8 && traced == 7);
	CHECK((minus < 0) + (minus > 0) * 2 + (seven >= 7) * 4 + (seven != 7) * 8 == 5);
	CHECK((big > 65535L ? big : -big) == 100000L);
	return test_result();
}
