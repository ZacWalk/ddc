/* Output and checks for the DOS execution tests. ddc ships no library, so a
   test writes through DOS's character output itself. A test passes when it
   exits with 0; CHECK reports the line of each failure. */
#ifndef DOSTEST_H
#define DOSTEST_H

static int test_failures;

static void put_char(int c)
{
	__int21(0x0200, 0, 0, c & 0xff);
}

static void put_string(const char* text)
{
	while (*text != '\0')
	{
		put_char(*text);
		text += 1;
	}
}

static void put_unsigned(unsigned long long value)
{
	char digits[24];
	int count = 0;
	do
	{
		digits[count] = (char)('0' + (int)(value % 10));
		value /= 10;
		count += 1;
	} while (value != 0);
	while (count > 0)
	{
		count -= 1;
		put_char(digits[count]);
	}
}

static void put_signed(long long value)
{
	if (value < 0)
	{
		put_char('-');
		put_unsigned(0ull - (unsigned long long)value);
		return;
	}
	put_unsigned((unsigned long long)value);
}

static void put_hex(unsigned long long value, int digits)
{
	while (digits > 0)
	{
		digits -= 1;
		put_char("0123456789ABCDEF"[(int)(value >> (4 * digits)) & 15]);
	}
}

static void fail_at(int line)
{
	test_failures += 1;
	put_string("FAIL line ");
	put_signed(line);
	put_char('\n');
}

#define CHECK(condition) ((condition) ? (void)0 : fail_at(__LINE__))

static int test_result(void)
{
	if (test_failures == 0) put_string("ok\n");
	return test_failures;
}

#endif
