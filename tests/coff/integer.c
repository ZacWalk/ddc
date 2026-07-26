int quotient32(int a, int b) { return a / b; }
int remainder32(int a, int b) { return a % b; }
unsigned int uquotient32(unsigned int a, unsigned int b) { return a / b; }
unsigned int uremainder32(unsigned int a, unsigned int b) { return a % b; }
long long quotient64(long long a, long long b) { return a / b; }
long long remainder64(long long a, long long b) { return a % b; }
unsigned long long uquotient64(unsigned long long a, unsigned long long b) { return a / b; }
unsigned long long uremainder64(unsigned long long a, unsigned long long b) { return a % b; }
unsigned int shift_left32(unsigned int value, int count) { return value << count; }
unsigned int shift_right32(unsigned int value, int count) { return value >> count; }
int shift_signed32(int value, int count) { return value >> count; }
unsigned long long shift_left64(unsigned long long value, int count) { return value << count; }
unsigned long long shift_right64(unsigned long long value, int count) { return value >> count; }
long long shift_signed64(long long value, int count) { return value >> count; }

int swap_quotient(int a, int b) { return b / a; }
int third_divisor(int a, int b, int c) { return a / c + b; }
int narrow_division(signed char a, short b) { return a / b + a % b; }
unsigned long long divide_shift(unsigned long long a, unsigned long long b, int count) {
    unsigned long long q = a / b;
    unsigned long long r = a % b;
    return (q << count) ^ (r >> count) ^ a ^ b;
}

long long arithmetic_pressure(long long a, long long b, long long c, long long d,
                              long long e, long long f, long long g, long long h,
                              long long i, long long j, long long k, long long l,
                              long long m, long long n, long long p, long long q) {
    long long x = p / q;
    long long y = p % q;
    long long z = p >> (q & 63);
    return a + b + c + d + e + f + g + h + i + j + k + l + m + n + p + q + x + y + z;
}
