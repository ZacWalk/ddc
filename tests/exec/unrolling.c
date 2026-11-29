/* Counted loops with constant trip counts run several iterations per test:
   multiples of eight, four and two, odd counts that stay rolled, counters the
   body reads, inclusive and offset bounds, larger steps, phis that swap,
   calls, stores read back by the next iteration, volatile accesses, sums that
   wrap and loops whose body branches. */
int printf(const char *format, ...);

int a[64];
int b[64];
int c[64];
unsigned char bytes[64];
volatile int sink;
int calls;

static int counted(int value) {
    calls += 1;
    return value * 3 + calls;
}

static int (*volatile through)(int) = counted;

static int trip_counts(void) {
    int total = 0;
    int i;
    for (i = 0; i < 64; i++) total += i * 3;
    for (i = 0; i < 12; i++) total += i ^ 5;
    for (i = 0; i < 6; i++) total = total * 3 + i;
    for (i = 0; i < 7; i++) total -= i * i;
    return total;
}

static int bounds(void) {
    int total = 0;
    int i;
    for (i = 0; i <= 15; i++) total += i * i;
    for (i = 3; i < 19; i++) total += i;
    for (i = -8; i < 8; i++) total = total * 2 + i;
    for (i = 0; i < 64; i += 4) total += i;
    for (i = 5; i <= 77; i += 9) total ^= i << 3;
    return total;
}

static long long fibonacci(void) {
    long long first = 0;
    long long second = 1;
    long long index;
    for (index = 0; index < 32; index++) {
        long long next = first + second;
        first = second;
        second = next;
    }
    return first;
}

static int arrays(void) {
    int total = 0;
    int i;
    for (i = 0; i < 64; i++) {
        a[i] = i * 7 - 100;
        b[i] = 64 - i;
    }
    for (i = 0; i < 64; i++) c[i] = a[i] * b[i] + c[i];
    for (i = 1; i < 33; i++) a[i] = a[i - 1] + b[i];
    for (i = 0; i < 64; i++) total += c[i] - a[i];
    return total;
}

static int effects(void) {
    int total = 0;
    int i;
    for (i = 0; i < 8; i++) total += through(i);
    for (i = 0; i < 16; i++) sink = i;
    for (i = 0; i < 16; i++) total += sink;
    return total + calls;
}

static unsigned wrapping(void) {
    unsigned sum = 0;
    unsigned char small = 250;
    int i;
    for (i = 0; i < 8; i++) sum = sum + 0x7fffffffu;
    for (i = 0; i < 16; i++) small = (unsigned char)(small + 3);
    for (i = 0; i < 64; i++) bytes[i] = (unsigned char)(i * 37);
    for (i = 0; i < 64; i++) sum += bytes[i];
    return sum ^ small;
}

static int branching(void) {
    int total = 0;
    int i;
    int j;
    for (i = 0; i < 16; i++) {
        if (i & 1) total += i;
        else total -= 2;
    }
    for (i = 0; i < 64; i++) {
        if (i * i > 300) break;
        total += i;
    }
    for (i = 0; i < 10; i++)
        for (j = 0; j < 8; j++) total += i * j;
    return total;
}

static int after_the_loop(void) {
    int i;
    int last = 0;
    for (i = 0; i < 24; i++) last = i * 2;
    return i * 100 + last;
}

int main(void) {
    printf("%d %d\n", trip_counts(), bounds());
    printf("%lld\n", fibonacci());
    printf("%d %d\n", arrays(), effects());
    printf("%u\n", wrapping());
    printf("%d %d\n", branching(), after_the_loop());
    return 0;
}
