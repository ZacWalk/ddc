extern int external_value;
int name = 11;
static int hidden = 17;
int values[4] = {3, 5, 7, 9};
int *middle = values + 2;

int add(int a, int b) { return a + b; }
int (*callback)(int, int) = add;

struct Record {
    int tag;
    int *pointer;
};
struct Record record = {23, values + 1};

int size(int x) { return x + name + hidden + external_value; }
long long arithmetic(long long a, long long b) { return (a - b) * 13 + (a & b); }
unsigned long long bits(unsigned long long a) { return ~(a ^ (a >> 11)) << 3; }
long long signed_shift(long long a) { return a >> 7; }
int negate(int a) { return -a; }
long long widen(int a) { return a; }
unsigned long long zero_extend(unsigned int a) { return a; }
unsigned long long narrow(unsigned long long a) { return (unsigned int)a; }
int read_byte(signed char *p) { return *p; }
int read_word(short *p) { return *p; }
int read_index(int *p, long long i) { return p[i]; }
void store_index(int *p, long long i, int v) { p[i] = v; }
void store_constant(int *p, long long i) { p[i] = 123; }
long long many(long long a, long long b, long long c, long long d,
               long long e, long long f, long long g, long long h,
               long long i, long long j, long long k, long long l,
               long long m, long long n) {
    return (a ^ b) + (c ^ d) + (e ^ f) + (g ^ h) + (i ^ j) + (k ^ l) + (m ^ n);
}
int local_address(int x) { int local[2]; local[0] = x; local[1] = x + 1; return local[1]; }
int spill_store(int *p, long long i, int v,
                long long a, long long b, long long c, long long d,
                long long e, long long f, long long g, long long h,
                long long j, long long k, long long l, long long m) {
    long long total = a + b + c + d + e + f + g + h + j + k + l + m;
    p[i] = v;
    return p[i] + total;
}
unsigned int read_unsigned_byte(unsigned char *p) { return *p; }
void store_byte(unsigned char *p, unsigned char v) { *p = v; }
void store_word(unsigned short *p, unsigned short v) { *p = v; }
