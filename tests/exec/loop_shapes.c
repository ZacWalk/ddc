/* Loop shapes the backend lays out with one branch per iteration, branches
   on comparisons it evaluates in place, and sums it reassociates. */
int printf(const char *format, ...);

int data[100];
signed char bytes[40];

static long long fibonacci(int count) {
    long long previous = 0;
    long long current = 1;
    while (count > 0) {
        long long next = previous + current;
        previous = current;
        current = next;
        count -= 1;
    }
    return previous;
}

static int swaps(int rounds) {
    int a = 1;
    int b = 2;
    int c = 3;
    int index;
    for (index = 0; index < rounds; index += 1) {
        int t = a;
        a = b;
        b = c;
        c = t + index;
    }
    return a * 100 + b * 10 + c;
}

static int constant_left(int limit) {
    int count = 0;
    int index = 0;
    while (50 > index) {
        if (7 <= index && 40u >= (unsigned int)index) count += index;
        index += 3;
        if (index > limit) break;
    }
    return count;
}

static long long wide(long long start) {
    long long value = start;
    int steps = 0;
    while (value > -5000000000LL && value != 17) {
        value -= 1234567891LL;
        steps += 1;
    }
    return value * 1000 + steps;
}

static int byte_loop(void) {
    int total = 0;
    int index;
    for (index = 0; index < 40; index += 1) bytes[index] = (signed char)(index * 7 - 120);
    for (index = 0; bytes[index] < 100 && index < 39; index += 1) {
        if (bytes[index] < 0) continue;
        total += bytes[index];
    }
    return total * 100 + index;
}

static int pointer_walk(const int *begin, const int *end) {
    int total = 0;
    const int *cursor;
    for (cursor = begin; cursor != end; cursor += 1) total += *cursor;
    return total;
}

static int nested_exit(int size) {
    int found = -1;
    int row;
    int column = 0;
    for (row = 0; row < size; row += 1) {
        for (column = 0; column < size; column += 1) {
            if (row * column == 42) {
                found = row * 100 + column;
                break;
            }
        }
        if (found >= 0) break;
    }
    return found * 1000 + row * 10 + column;
}

static unsigned int reduction(int count, unsigned int scale, unsigned int bias) {
    unsigned int total = 7;
    int index;
    for (index = 0; index < count; index += 1) total = total + (unsigned int)data[index] * scale + bias - index;
    return total;
}

static int do_while(int value) {
    int steps = 0;
    do {
        value = value % 2 ? value * 3 + 1 : value / 2;
        steps += 1;
    } while (value != 1);
    return steps;
}

int main(void) {
    int index;
    for (index = 0; index < 100; index += 1) data[index] = (index * 37 + 11) % 101 - 50;
    printf("%lld %lld %lld\n", fibonacci(0), fibonacci(1), fibonacci(90));
    printf("%d %d %d\n", swaps(0), swaps(1), swaps(10));
    printf("%d %d\n", constant_left(100), constant_left(10));
    printf("%lld %lld\n", wide(17), wide(9000000000LL));
    printf("%d\n", byte_loop());
    printf("%d %d\n", pointer_walk(data, data + 100), pointer_walk(data + 5, data + 5));
    printf("%d %d\n", nested_exit(10), nested_exit(5));
    printf("%u %u\n", reduction(100, 3u, 5u), reduction(0, 3u, 5u));
    printf("%d %d\n", do_while(27), do_while(1));
    return 0;
}
