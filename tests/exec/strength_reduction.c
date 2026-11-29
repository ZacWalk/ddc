/* Array addresses in counted loops become pointers that step: neighbours
   share one pointer, strides and steps scale it, and enclosing loops' counters
   start it. Indices whose 32-bit arithmetic might wrap keep their arithmetic. */
int printf(const char *format, ...);

int values[300];
long long wide[64];
signed char small[64];
struct Pair { int key; short weight; };
struct Pair pairs[50];
int grid[20][30];

static int neighbours(int count) {
    int total = 0;
    int index;
    for (index = 1; index < count - 1; index += 1) total += values[index - 1] - 2 * values[index] + values[index + 1];
    return total;
}

static long long strides(void) {
    long long total = 0;
    int index;
    for (index = 0; index < 64; index += 1) wide[index] = (long long)index * 1000000007LL;
    for (index = 0; index < 64; index += 3) total += wide[index];
    for (index = 0; index <= 60; index += 4) total -= small[index] + small[index + 3];
    return total;
}

static int records(void) {
    int total = 0;
    int index;
    for (index = 0; index < 50; index += 1) {
        pairs[index].key = index * 7;
        pairs[index].weight = (short)(index - 25);
    }
    for (index = 0; index < 50; index += 1) total += pairs[index].key * pairs[index].weight;
    return total;
}

static int matrix(void) {
    int total = 0;
    int row;
    int column;
    for (row = 0; row < 20; row += 1)
        for (column = 0; column < 30; column += 1) grid[row][column] = row * 31 + column;
    for (column = 0; column < 30; column += 1)
        for (row = 0; row < 20; row += 1) total += grid[row][column] * (row + 1);
    return total;
}

static int offsets(int *base, int first, int last) {
    int total = 0;
    int index;
    for (index = first; index < last; index += 1) total += base[index] ^ base[index + 5];
    for (index = -3; index < 3; index += 1) total += base[index + 10];
    return total;
}

static int writes(int count) {
    int index;
    for (index = 0; index < count; index += 1) values[index] = values[index + 1] + index;
    return values[0] + values[count - 1] + values[count];
}

static int large_indices(void) {
    /* index * 300000 leaves 32 bits long before the loop ends, so the index
       arithmetic stays as written: only its low bits address. */
    int total = 0;
    int index;
    for (index = 0; index < 20000; index += 1) total += values[((unsigned int)index * 300000u) & 255u];
    return total;
}

static int after_loop(int count) {
    int index;
    int *last = values;
    for (index = 0; index < count; index += 1) {
        last = &values[index * 2];
        if (*last > 100) break;
    }
    return (int)(last - values) * 1000 + index;
}

int main(void) {
    int index;
    for (index = 0; index < 300; index += 1) values[index] = (index * 37 + 11) % 97 - 40;
    for (index = 0; index < 64; index += 1) small[index] = (signed char)(index * 5 - 100);
    printf("%d %d\n", neighbours(300), neighbours(2));
    printf("%lld\n", strides());
    printf("%d %d\n", records(), matrix());
    printf("%d %d\n", offsets(values, 0, 200), offsets(values + 20, 5, 5));
    printf("%d\n", writes(250));
    printf("%d %d\n", large_indices(), after_loop(150));
    return 0;
}
