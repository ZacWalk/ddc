/* -1 as a signed divisor traps on INT_MIN, however it is written, so the
   optimiser keeps each division below the test that guards it. */
int quotient(int x)
{
	if (x == -2147483647 - 1) return 0;
	return x / (int)4294967295u;
}

int remainder_of(int x)
{
	if (x == -2147483647 - 1) return 0;
	return x % (int)4294967295u;
}

int literal_quotient(int x)
{
	if (x == -2147483647 - 1) return 0;
	return x / -1;
}

long long wide_quotient(long long x)
{
	if (x == -9223372036854775807ll - 1) return 0;
	return x / (long long)18446744073709551615ull;
}

int main(void)
{
	if (quotient(7) != -7) return 1;
	if (quotient(-2147483647) != 2147483647) return 2;
	if (quotient(-2147483647 - 1) != 0) return 3;
	if (remainder_of(7) != 0) return 4;
	if (remainder_of(-2147483647 - 1) != 0) return 5;
	if (literal_quotient(-5) != 5) return 6;
	if (literal_quotient(-2147483647 - 1) != 0) return 7;
	if (wide_quotient(9) != -9) return 8;
	if (wide_quotient(-9223372036854775807ll - 1) != 0) return 9;
	return 0;
}
