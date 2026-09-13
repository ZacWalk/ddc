int printf(const char *format, ...);

double unsigned_double(unsigned long long x) { return (double)x; }
float unsigned_float(unsigned long long x) { return (float)x; }
unsigned long long double_unsigned(double x) { return (unsigned long long)x; }
unsigned int double_uint(double x) { return (unsigned int)x; }
double narrow_double(signed char x, unsigned short y) { return (double)x + (double)y; }
_Bool float_bool(double x) { return (_Bool)x; }

double rotate_fp(int n, double a, double b, double c) {
    while (n > 0) {
        double old = a;
        a = b;
        b = c;
        c = old;
        n--;
    }
    return a * 100.0 + b * 10.0 + c;
}

double identity_fp(double x) { return x; }
double spill_fp(double x, volatile double *p) {
    double result = x * 2.0;
    double a = p[0], b = p[1], c = p[2], d = p[3], e = p[4], f = p[5];
    double g = p[6], h = p[7], i = p[8], j = p[9], k = p[10], l = p[11];
    double m = p[12], n = p[13], o = p[14], q = p[15];
    double call = identity_fp(x);
    return a + b + c + d + e + f + g + h + i + j + k + l + m + n + o + q + result + call;
}

int unordered(double a, double b) {
    return (a == b) + 2 * (a != b) + 4 * (a < b) + 8 * (a <= b) + 16 * (a > b) + 32 * (a >= b);
}

int main(void) {
    double values[16];
    union Bits { unsigned long long u; double d; } value;
    int i;
    if (unsigned_double(0xffffffffffffffffULL) != 18446744073709551616.0) return 1;
    if (unsigned_float(0x8000000000000001ULL) != 9223372036854775808.0f) return 2;
    if (double_unsigned(18446744073709549568.0) != 0xfffffffffffff800ULL) return 3;
    if (double_uint(4294967295.0) != 0xffffffffu) return 4;
    if (narrow_double(-101, 60000) != 59899.0) return 5;
    if (rotate_fp(0, 1.0, 2.0, 3.0) != 123.0 || rotate_fp(2, 1.0, 2.0, 3.0) != 312.0) return 6;
    for (i = 0; i < 16; i++) values[i] = i + 1.0;
    if (spill_fp(2.5, values) != 143.5) return 7;
    value.u = 0x7ff8000000000042ULL;
    if (unordered(value.d, 1.0) != 2 || unordered(1.0, value.d) != 2) return 8;
    if (!float_bool(value.d) || !float_bool(0.5) || !float_bool(-0.5)) return 10;
    value.u = 0x8000000000000000ULL;
    if (unordered(value.d, 0.0) != 41) return 9;
    if (float_bool(value.d) || float_bool(0.0)) return 11;
    printf("float=%.2f unsigned=%.0f\n", spill_fp(2.5, values), unsigned_double(4294967295u));
    return 0;
}
