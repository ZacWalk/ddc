long long native_mix(long long a, long long b, long long c, long long d,
                     long long e, long long f);
int native_narrow(signed char a, unsigned short b, int c, long long d,
                  signed char e, unsigned short f);
void native_store(int *p, int value);
int native_unwind_probe(void);

static long long helper(long long x) { return x * 3 - 7; }

long long call_native(long long x) {
    long long live = helper(x);
    return native_mix(x, x + 1, x + 2, x + 3, x + 4, x + 5) + live;
}

long long call_indirect(long long (*fn)(long long, long long, long long, long long,
                                       long long, long long),
                        long long a, long long b, long long c, long long d,
                        long long e, long long f, long long g, long long h,
                        long long i, long long j, long long k, long long l,
                        long long m, long long n) {
    long long first = fn(d, c, b, a, n, m);
    return first + a + b + c + d + e + f + g + h + i + j + k + l + m + n;
}

long long pressure_loop(int count, long long a, long long b, long long c, long long d,
                        long long e, long long f, long long g, long long h,
                        long long i, long long j, long long k, long long l,
                        long long m, long long n) {
    long long result = 0;
    while (count > 0) {
        result = result + native_mix(a, b, c, d, e, f);
        {
            long long old = a;
            a = b;
            b = c;
            c = d;
            d = e;
            e = f;
            f = g;
            g = h;
            h = i;
            i = j;
            j = k;
            k = l;
            l = m;
            m = n;
            n = old;
        }
        count = count - 1;
    }
    return result + a + b + c + d + e + f + g + h + i + j + k + l + m + n;
}

int call_narrow(signed char a, unsigned short b, int c, long long d,
                signed char e, unsigned short f) {
    return native_narrow(a, b, c, d, e, f);
}

int call_void(int value) {
    int local = 0;
    native_store(&local, value);
    return local;
}

long long unwind_caller(long long value) {
    return native_unwind_probe() + value;
}
