double fp_add(double a, double b) { return a + b; }
double fp_sub(double a, double b) { return a - b; }
double fp_mul(double a, double b) { return a * b; }
double fp_div(double a, double b) { return a / b; }
double fp_neg(double a) { return -a; }
float fp_addf(float a, float b) { return a + b; }
float fp_subf(float a, float b) { return a - b; }
float fp_mulf(float a, float b) { return a * b; }
float fp_divf(float a, float b) { return a / b; }
float fp_negf(float a) { return -a; }
int fp_cmp(double a, double b) {
    return (a == b) + 2 * (a != b) + 4 * (a < b) + 8 * (a <= b) + 16 * (a > b) + 32 * (a >= b);
}
int fp_cmpf(float a, float b) {
    return (a == b) + 2 * (a != b) + 4 * (a < b) + 8 * (a <= b) + 16 * (a > b) + 32 * (a >= b);
}
int fp_truth(double a) { if (a) return 1; return 0; }
_Bool fp_bool(double a) { return (_Bool)a; }
double fp_extend(float a) { return a; }
float fp_truncate(double a) { return (float)a; }
double fp_from_i32(int a) { return (double)a; }
double fp_from_u32(unsigned int a) { return (double)a; }
double fp_from_i64(long long a) { return (double)a; }
double fp_from_u64(unsigned long long a) { return (double)a; }
float fp_from_i32f(int a) { return (float)a; }
float fp_from_u32f(unsigned int a) { return (float)a; }
float fp_from_i64f(long long a) { return (float)a; }
float fp_from_u64f(unsigned long long a) { return (float)a; }
int fp_to_i32(double a) { return (int)a; }
unsigned int fp_to_u32(double a) { return (unsigned int)a; }
long long fp_to_i64(double a) { return (long long)a; }
unsigned long long fp_to_u64(double a) { return (unsigned long long)a; }
int fp_to_i32f(float a) { return (int)a; }
unsigned int fp_to_u32f(float a) { return (unsigned int)a; }
long long fp_to_i64f(float a) { return (long long)a; }
unsigned long long fp_to_u64f(float a) { return (unsigned long long)a; }
double fp_narrow(signed char a, unsigned short b) { return (double)a + (double)b; }

double native_fp(int a, double b, float c, long long d, double e, float f);
double native_variadic(int tag, ...);

double fp_call(int a, double b, float c, long long d, double e, float f) {
    return native_fp(a, b, c, d, e, f);
}
double fp_indirect(double (*fn)(int, double, float, long long, double, float), double x) {
    return fn(3, x, 2.5f, 7, x + 1.0, 0.5f);
}
double fp_variadic(double x, float y) { return native_variadic(4, x, 7, (double)y, x + y); }

double fp_pressure(int marker, double a, double b, double c, double d,
                   double e, double f, double g, double h, double i, double j,
                   double k, double l, double m, double n, double o, double p) {
    double result = native_fp(marker, a, 2.5f, 7, p, 0.5f);
    return a + b + c + d + e + f + g + h + i + j + k + l + m + n + o + p + result + marker;
}

double fp_memory(double *p, float *q, long long i) {
    p[i] = p[i + 1] * 2.0;
    q[i] = q[i + 1] + 0.5f;
    return p[i] + q[i];
}

int native_unwind_probe(void);
double fp_unwind(double value) { return value + native_unwind_probe(); }
