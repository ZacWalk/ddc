/* Division and remainder by constants, signed and unsigned, which the
   optimiser turns into multiplications: edge values and a stream of
   pseudo-random ones, folded into a checksum. */
int printf(const char *format, ...);

static unsigned int checksum = 2166136261u;
static unsigned int seed = 12345u;

static void mix(unsigned int value) { checksum = (checksum ^ value) * 16777619u; }

static unsigned int next(void) {
    seed = seed * 1103515245u + 12345u;
    return seed;
}

static const int edges[] = {0, 1, -1, 2, -2, 3, 6, 7, 9, 10, 99, 100, 101, -101, 1000, 32767, -32768, 65535, 65536,
                            1000000, -1000000, 2147483647, -2147483647 - 1, 2147483646, -2147483647, 123456789,
                            -987654321};

#define CHECK(d)                                                                     \
    static void check_##d(void) {                                                    \
        int index;                                                                   \
        for (index = 0; index < (int)(sizeof(edges) / sizeof(edges[0])); index += 1) { \
            int s = edges[index];                                                    \
            unsigned int u = (unsigned int)edges[index];                             \
            mix((unsigned int)(s / d)); mix((unsigned int)(s % d));                  \
            mix(u / d##u); mix(u % d##u);                                            \
        }                                                                            \
        for (index = 0; index < 20000; index += 1) {                                 \
            unsigned int u = next() ^ (next() << 16);                                \
            int s = (int)u;                                                          \
            mix((unsigned int)(s / d)); mix((unsigned int)(s % d));                  \
            mix(u / d##u); mix(u % d##u);                                            \
        }                                                                            \
    }

CHECK(2) CHECK(3) CHECK(5) CHECK(6) CHECK(7) CHECK(8) CHECK(9) CHECK(10) CHECK(11) CHECK(13) CHECK(25) CHECK(60)
CHECK(100) CHECK(101) CHECK(125) CHECK(641) CHECK(1000) CHECK(1024) CHECK(3600) CHECK(10007) CHECK(65537)
CHECK(1000003) CHECK(1073741824) CHECK(2147483647)

int main(void) {
    int sample = -1234567;
    unsigned int large = 4000000000u;
    check_2(); check_3(); check_5(); check_6(); check_7(); check_8(); check_9(); check_10(); check_11(); check_13();
    check_25(); check_60(); check_100(); check_101(); check_125(); check_641(); check_1000(); check_1024();
    check_3600(); check_10007(); check_65537(); check_1000003(); check_1073741824(); check_2147483647();
    printf("%d %d %d %d\n", sample / 7, sample % 7, sample / 8, sample % 8);
    printf("%u %u %u %u\n", large / 7u, large % 7u, large / 1000u, large % 1000u);
    printf("checksum %08x\n", checksum);
    return 0;
}
