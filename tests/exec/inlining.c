/* Calls to small functions of the unit are inlined: results through one or
   several returns, void callees, locals whose address is taken, loops,
   nested calls, and the calls that must stay calls. */
int printf(const char *format, ...);

int counter = 0;

static int square(int x) { return x * x; }

static int clamp(int value, int low, int high) {
    if (value < low) return low;
    if (value > high) return high;
    return value;
}

static void bump(int amount) { counter += amount; }

static void store_twice(int *target, int value) {
    *target = value;
    *target += value;
}

static int through_local(int value) {
    int local = value;
    store_twice(&local, 3);
    return local + value;
}

static long long sum_to(int limit) {
    long long total = 0;
    int index;
    for (index = 1; index <= limit; index += 1) total += index;
    return total;
}

static unsigned char low_byte(unsigned char byte, short delta) { return (unsigned char)(byte + delta); }

static int nested(int value) { return square(clamp(value, -5, 5)) + 1; }

static int factorial(int value) { return value <= 1 ? 1 : value * factorial(value - 1); }

static double halve(double value) { return value / 2.0; }

static int pick(int which, int first, int second) {
    int result = second;
    if (which) result = first;
    return result;
}

int main(void) {
    int (*indirect)(int) = square;
    int index;
    long long total = 0;
    for (index = -8; index <= 8; index += 1) {
        total += clamp(index * 3, -10, 10) + nested(index) + pick(index & 1, index, -index);
        bump(index);
    }
    printf("%lld %d\n", total, counter);
    printf("%d %d %d\n", square(12), through_local(4), indirect(9));
    printf("%lld %lld\n", sum_to(10), sum_to(0));
    printf("%u %u\n", (unsigned int)low_byte(250, 10), (unsigned int)low_byte(5, -10));
    printf("%d %d\n", factorial(10), factorial(1));
    printf("%.3f\n", halve(7.0) + halve(-1.5));
    return 0;
}
