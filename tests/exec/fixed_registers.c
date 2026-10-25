/* Division and shifts compete for RAX/RDX/RCX while other values stay live. */
int printf(const char *format, ...);

int quotient(int a, int b) { return a / b; }
int remainder(int a, int b) { return a % b; }
int divisor_first(int a, int b) { return b / a; }
int divide_live(int a, int b, int c) { return a / c + b + a % c; }
unsigned int count_first(int count, unsigned int value) { return value << count; }
unsigned int same_operands(unsigned int value) { return value << value; }
unsigned int shift_live(unsigned int a, unsigned int b, unsigned int c) {
    return (a << (c & 31)) + b + c;
}

long long spill_arithmetic(long long a, long long b, long long c, long long d,
                           long long e, long long f, long long g, long long h,
                           long long i, long long j, long long k, long long l,
                           long long m, long long n, long long p, long long q) {
    long long x = p / q;
    long long y = p % q;
    long long z = p >> (q & 63);
    return a + b + c + d + e + f + g + h + i + j + k + l + m + n + p + q + x + y + z;
}

int loop_division(int count) {
    int total = 0;
    int i;
    for (i = -count; i <= count; i = i + 1) {
        int q = quotient(i, 7);
        int r = remainder(i, 7);
        if (q * 7 + r != i) return -1;
        total = total + r * r;
    }
    return total;
}

int main(void) {
    if (divisor_first(-7, 101) != -14 || divide_live(-101, 1000, 7) != 983) return 1;
    if (count_first(3, 5) != 40u || count_first(31, 1) != 0x80000000u) return 2;
    if (same_operands(3) != 24u || same_operands(0) != 0u) return 3;
    if (shift_live(5, 100, 3) != 143u) return 4;
    if (spill_arithmetic(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, -101, 7) != -7) return 5;
    if (spill_arithmetic(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 101, 7) != 230) return 6;
    if (loop_division(6) != 182) return 7;
    printf("division=%d shifts=%u\n", loop_division(6), shift_live(5, 100, 3));
    return 0;
}
