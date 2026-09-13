/* Variable shift counts stress the fixed cl register, which the allocator has
   to work around. Rotations exercise both directions at once. */
int printf(const char *format, ...);

unsigned int rotate_left(unsigned int value, int amount) {
    return (value << amount) | (value >> ((32 - amount) & 31));
}

unsigned int rotate_right(unsigned int value, int amount) {
    return (value >> amount) | (value << ((32 - amount) & 31));
}

unsigned int mix(unsigned int value) {
    value = value ^ (value >> 16);
    value = value * 2246822519u;
    value = value ^ (value >> 13);
    value = value * 3266489917u;
    value = value ^ (value >> 16);
    return value;
}

int main(void) {
    unsigned int value = 123456789u;
    int shift;

    if (rotate_left(value, 7) != 2917567107u) return 1;
    if (rotate_right(rotate_left(value, 7), 7) != value) return 2;
    if (mix(value) != 1082375581u) return 3;

    for (shift = 1; shift < 32; shift = shift + 1) {
        if (rotate_right(rotate_left(value, shift), shift) != value) return 4;
        if ((value << shift) >> shift != (value & (4294967295u >> shift))) return 5;
    }

    {
        int signed_value = -1000;
        int index;
        for (index = 0; index < 10; index = index + 1) {
            if ((signed_value >> index) != (-1000 >> index)) return 6;
        }
    }

    {
        long long wide = 0x0123456789ABCDEFLL;
        int index;
        for (index = 0; index < 64; index = index + 4) {
            unsigned long long expected = (unsigned long long)0x0123456789ABCDEFULL >> index;
            if ((unsigned long long)wide >> index != expected) return 7;
        }
    }

    {
        /* The shift amount and the destination competing for cl. */
        unsigned int accumulator = 1u;
        int step;
        for (step = 0; step < 16; step = step + 1) {
            accumulator = (accumulator << (step & 7)) | (accumulator >> ((32 - (step & 7)) & 31));
            accumulator = accumulator + 1u;
        }
        if (accumulator == 0u) return 8;
        printf("accumulator %u\n", accumulator);
    }

    return 0;
}
