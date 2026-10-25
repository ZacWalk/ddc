/* Bit mixing and hashing: shifts, xors, multiplies and rotations.
   The kind of code where algebraic rewriting and strength reduction pay off. */
int printf(const char *format, ...);

unsigned int mix(unsigned int value) {
    value = value ^ (value >> 16);
    value = value * 2246822519u;
    value = value ^ (value >> 13);
    value = value * 3266489917u;
    value = value ^ (value >> 16);
    return value;
}

unsigned int rotate_left(unsigned int value, int amount) {
    return (value << amount) | (value >> (32 - amount));
}

int main(void) {
    unsigned int accumulator = 2166136261u;
    unsigned int index;
    int round;

    for (round = 0; round < 1500; round = round + 1) {
        for (index = 0; index < 20000u; index = index + 1u) {
            unsigned int value = index * 8u + 3u;
            value = value * 4u - value;
            value = mix(value ^ accumulator);
            value = rotate_left(value, 7);
            accumulator = accumulator ^ (value + accumulator * 16u - accumulator);
        }
    }

    printf("hash %u\n", accumulator);
    return 0;
}
