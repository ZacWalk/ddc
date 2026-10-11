/* Integer constants take the first type of their list that holds the value
   (C23 6.4.4.1), with long 32 bits wide; an enumeration with a fixed unsigned
   underlying type keeps its signedness; and _Generic distinguishes types by
   their qualifiers at every level. */

int printf(const char *format, ...);

enum : unsigned char { BYTE_HIGH = 250, BYTE_NEXT };
enum Word : unsigned int { WORD_MAX = 0xFFFFFFFF };
enum Small : signed char { SMALL_NEGATIVE = -100 };

#define KIND(x) _Generic((x), char *: 1, const char *: 2, int *: 3, const int *: 4, default: 0)

int main(void) {
    int minus_one = -1;
    enum Word word = WORD_MAX;
    long long widened = word;
    unsigned char byte = BYTE_HIGH;
    char text[] = "t";
    const int constant = 1;
    int plain = 2;

    /* Octal, hexadecimal and binary constants may be unsigned int. */
    if (sizeof(0x80000000) != 4 || sizeof(0xFFFFFFFF) != 4 || sizeof(037777777777) != 4) return 1;
    if (sizeof(0b10000000000000000000000000000000) != 4 || sizeof(0x100000000) != 8) return 2;
    if (!(minus_one == 0xFFFFFFFF) || minus_one < 0x80000000) return 3;
    if (~0xFFFFFFFF != 0 || -0x80000000 != 0x80000000) return 4;
    /* A decimal constant is never unsigned without a suffix. */
    if (sizeof(2147483648) != 8 || sizeof(4294967295) != 8) return 5;
    if (minus_one == 4294967295 || !(minus_one < 2147483648)) return 6;
    /* long is 32 bits, so a larger L constant becomes long long or unsigned long. */
    if (sizeof(3000000000L) != 8 || 3000000000L != 3000000000LL) return 7;
    if (sizeof(0x80000000L) != 4 || 0x80000000L != 2147483648LL) return 8;
    if (sizeof(5000000000UL) != 8 || 5000000000UL != 5000000000ULL) return 9;
    if (sizeof(0xFFFFFFFFFFFFFFFF) != 8 || !(0xFFFFFFFFFFFFFFFF > 0)) return 10;

    if (BYTE_HIGH != 250 || BYTE_NEXT != 251 || byte != BYTE_HIGH) return 20;
    if (!(WORD_MAX > 0) || !(word > 0) || widened != 4294967295LL) return 21;
    if (SMALL_NEGATIVE != -100 || sizeof(BYTE_HIGH) != 1) return 22;

    if (KIND(text) != 1 || KIND((const char *)text) != 2) return 30;
    if (KIND(&plain) != 3 || KIND(&constant) != 4 || KIND(plain) != 0) return 31;

    printf("%u %d %d %lld %d %d\n", 0xFFFFFFFF, BYTE_HIGH, (int)sizeof(3000000000L), widened,
           KIND((const char *)text), KIND(&constant));
    return 0;
}
