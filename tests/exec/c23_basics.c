/* C23 language features: bool/true/false, static_assert, alignof, binary
   literals, digit separators, empty initializers and a trailing label. */

int printf(const char *format, ...);

static_assert(sizeof(int) == 4, "int is 32-bit on this target");
static_assert(alignof(double) == 8);
static_assert(1);

struct Pair {
    int first;
    int second;
};

int zero_table[4] = {};
struct Pair zero_pair = {};
double zero_real = {};

static int count_bits(unsigned int value) {
    int total = 0;
    while (value != 0) {
        total += (int)(value & 1u);
        value >>= 1;
    }
    return total;
}

int main(void) {
    bool yes = true;
    bool no = false;
    int million = 1'000'000;
    int grouped_hex = 0x00'FF'00'FF;
    int binary = 0b1010'1010;
    int wide_binary = 0b1111'0000'1111'0000;
    double real = 1'234.567'8;
    float small = 1'0.5f;
    int scalar = {};
    struct Pair local = {};
    int local_table[3] = {};
    unsigned long long align = alignof(struct Pair);

    if (!yes) return 1;
    if (no) return 2;
    if (yes == no) return 3;
    if (sizeof(bool) != 1) return 4;

    if (million != 1000000) return 10;
    if (grouped_hex != 16711935) return 11;
    if (binary != 170) return 12;
    if (wide_binary != 61680) return 13;
    if (count_bits((unsigned int)binary) != 4) return 14;

    if (real < 1234.567 || real > 1234.568) return 20;
    if (small < 10.4f || small > 10.6f) return 21;

    if (scalar != 0) return 30;
    if (local.first != 0 || local.second != 0) return 31;
    if (local_table[0] != 0 || local_table[2] != 0) return 32;
    if (zero_table[0] != 0 || zero_table[3] != 0) return 33;
    if (zero_pair.first != 0 || zero_pair.second != 0) return 34;
    if (zero_real != 0.0) return 35;

    if (align != 4) return 40;

    printf("%d %d %d %d %d\n", million, binary, wide_binary, grouped_hex, (int)align);
    printf("%d %d %d\n", (int)yes, (int)no, scalar);

    goto finished;
finished:
}
