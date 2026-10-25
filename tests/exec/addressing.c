int values[64];
double doubles[16];
float floats[16];
short shorts[16];
char bytes[16];

struct Pair {
    int first;
    int second;
};

int read_index(int *p, int i) { return p[i]; }
int read_unsigned(int *p, unsigned int i) { return p[i * 4u]; }
long long arithmetic(long long a, long long b) { return a + b * 8 + 17; }
unsigned long long wrapped(unsigned int x) { return x * 4u; }

int shared(int *p, long long i) {
    int *q = p + i;
    *q = 45;
    return q[1] + *q + (q == p + i);
}

int across_call(int *p, int i) {
    int *q = p + i;
    int result = read_index(p, i + 1);
    return *q + result;
}

int pressure(int *p, long long i, int v,
             long long a, long long b, long long c, long long d,
             long long e, long long f, long long g, long long h,
             long long j, long long k, long long l, long long m) {
    long long total = a + b + c + d + e + f + g + h + j + k + l + m;
    p[i] = v;
    p[i + 1] = v + 1;
    return p[i] + p[i + 1] + total;
}

int main(void) {
    int local[32];
    struct Pair pairs[8];
    int i;
    int sum = 0;
    int *p;
    for (i = 0; i < 64; i = i + 1) values[i] = i * 3;
    for (i = 0; i < 32; i = i + 1) local[i] = i + 11;
    for (i = 0; i < 16; i = i + 1) {
        doubles[i] = i + 0.5;
        floats[i] = i + 0.25;
        shorts[i] = i + 5;
        bytes[i] = i + 1;
    }
    for (i = 0; i < 8; i = i + 1) {
        pairs[i].first = i * 2;
        pairs[i].second = i * 3;
    }
    for (i = 0; i < 32; i = i + 1) sum = sum + local[i];
    if (sum != 848) return 1;
    if (read_index(values + 10, -3) != 21) return 2;
    if (read_unsigned(values, 1073741825u) != 12) return 3;
    if (wrapped(1073741825u) != 4) return 4;
    if (arithmetic(19, 7) != 92) return 5;
    if (shared(values, 4) != 61) return 6;
    if (across_call(values, 4) != 60) return 7;
    if (pressure(values, 20, 100, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12) != 279) return 8;
    if (values[20] != 100 || values[21] != 101) return 9;
    for (i = 0; i < 16; i = i + 1) {
        if (doubles[i] != i + 0.5) return 10;
        if (floats[i] != i + 0.25) return 11;
        if (shorts[i] != i + 5 || bytes[i] != i + 1) return 12;
    }
    for (i = 0; i < 8; i = i + 1) {
        if (pairs[i].first != i * 2 || pairs[i].second != i * 3) return 13;
    }
    p = local;
    for (i = 0; i < 8; i = i + 1) {
        if ((i & 1) != 0) p = local + i;
        else p = local + i + 1;
        if (*p != ((i & 1) != 0 ? i + 11 : i + 12)) return 14;
    }
    return 0;
}
