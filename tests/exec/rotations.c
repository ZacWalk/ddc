/* Rotations by constants become one rol; near misses must stay two shifts and
   an or. Helpers are inlined, so their counts become constants first. */
int printf(const char *format, ...);

unsigned int rotl32(unsigned int value, int amount) { return (value << amount) | (value >> (32 - amount)); }
unsigned long long rotl64(unsigned long long value, int amount) { return (value << amount) | (value >> (64 - amount)); }

unsigned int seed = 0x9e3779b9u;
unsigned long long wide_seed = 0x9e3779b97f4a7c15ull;

int main(void) {
    unsigned int x = seed;
    unsigned int y = 0x12345678u;
    unsigned long long w = wide_seed;
    int signed_value = -1234567;
    int amount;
    unsigned int folded = 0;

    printf("%08x %08x %08x\n", (x << 1) | (x >> 31), (x << 7) | (x >> 25), (x << 31) | (x >> 1));
    printf("%08x %08x\n", (x >> 25) | (x << 7), (x >> 16) | (x << 16));
    printf("%08x %08x\n", rotl32(x, 13), rotl32(y, 5));
    printf("%016llx %016llx\n", (w << 13) | (w >> 51), rotl64(w, 63));
    /* Not rotations: the counts miss the width, the values differ, or the
       right shift is arithmetic. */
    printf("%08x %08x\n", (x << 3) | (x >> 30), (x << 3) | (y >> 29));
    printf("%08x\n", ((unsigned int)signed_value << 3) | (unsigned int)(signed_value >> 29));
    /* A variable count stays two shifts. */
    for (amount = 1; amount < 32; amount += 5) folded ^= rotl32(x + (unsigned int)amount, amount);
    printf("%08x\n", folded);
    return 0;
}
