unsigned long long multiply_wrap(unsigned long long x)
{
	return (x * 9223372036854775807ull) * 9223372036854775807ull;
}

unsigned long long shift_sign_bit(unsigned long long x)
{
	return x << 63;
}

unsigned long long add_wrap(unsigned long long x)
{
	return (x + 9223372036854775807ull) + 1ull;
}

unsigned long long subtract_min(unsigned long long x)
{
	return x - 9223372036854775808ull;
}

unsigned long long factor_up(unsigned long long x)
{
	return x * 9223372036854775807ull + x;
}

unsigned long long factor_down(unsigned long long x)
{
	return x * 9223372036854775808ull - x;
}

unsigned long long remainder_sign_bit(unsigned long long x)
{
	return x % 9223372036854775808ull;
}

unsigned long long shift_past_width(unsigned long long x)
{
	return (x << 63) << 1;
}

unsigned int multiply_wrap32(unsigned int x)
{
	return (x * 2147483647u) * 2147483647u;
}

unsigned int shift_sign_bit32(unsigned int x)
{
	return x << 31;
}

int main(void)
{
	if (multiply_wrap(7ull) != 7ull) return 1;
	if (shift_sign_bit(3ull) != 9223372036854775808ull) return 2;
	if (add_wrap(5ull) != 9223372036854775813ull) return 3;
	if (subtract_min(5ull) != 9223372036854775813ull) return 4;
	if (factor_up(3ull) != 9223372036854775808ull) return 5;
	if (factor_down(3ull) != 9223372036854775805ull) return 6;
	if (multiply_wrap32(7u) != 7u) return 7;
	if (shift_sign_bit32(3u) != 2147483648u) return 8;
	if (remainder_sign_bit(9223372036854775813ull) != 5ull) return 9;
	if (shift_past_width(3ull) != 0ull) return 10;
	return 0;
}
