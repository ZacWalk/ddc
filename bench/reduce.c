/* Loop invariant heavy reduction: the inner expression depends only on values
   fixed before the loop, so a compiler that hoists well wins here. */
int printf(const char *format, ...);

int data[65536];

int reduce(int *values, int count, int scale, int bias) {
    int total = 0;
    int index;
    for (index = 0; index < count; index = index + 1) {
        int weight = scale * bias + scale * 8 - scale;
        total = total + values[index] * weight + (scale * bias);
    }
    return total;
}

int main(void) {
    int index;
    int round;
    long long checksum = 0;

    for (index = 0; index < 65536; index = index + 1) data[index] = (index * 31 + 7) % 251;

    for (round = 0; round < 1200; round = round + 1) {
        checksum = checksum + reduce(data, 65536, round % 7 + 1, round % 5 + 1);
    }

    printf("reduce checksum %lld\n", checksum);
    return 0;
}
