/* C23 constexpr, enumerations with a fixed underlying type, and unreachable(). */

int printf(const char *format, ...);

constexpr int limit = 8;
constexpr int doubled = limit * 2;
constexpr unsigned char narrow = 200;
constexpr long long wide_constant = 5000000000;

enum Colour : unsigned char { RED, GREEN, BLUE };
enum Wide : long long { SMALL = 1, HUGE = 5000000000 };
enum Signed : short { NEGATIVE = -300, POSITIVE = 300 };
enum Plain { PLAIN_A, PLAIN_B };

/* A constexpr object is usable wherever a constant expression is required. */
int sized_by_constant[limit];
static_assert(limit == 8, "constexpr in static_assert");
static_assert(doubled == 16);
static_assert(sizeof(enum Colour) == 1, "fixed underlying type sets the size");
static_assert(sizeof(enum Wide) == 8);
static_assert(sizeof(enum Signed) == 2);

static int classify(int value) {
    switch (value) {
    case 0: return 10;
    case limit: return 20;
    case doubled: return 30;
    default: unreachable();
    }
}

static long long widen(enum Wide value) { return (long long)value; }

int main(void) {
    constexpr int local = 4;
    int local_array[local];
    enum Colour colour = BLUE;
    enum Wide big = HUGE;
    enum Signed negative = NEGATIVE;

    local_array[0] = 1;
    local_array[local - 1] = 2;
    sized_by_constant[limit - 1] = 3;

    if (limit != 8 || doubled != 16 || local != 4) return 1;
    if (narrow != 200) return 2;
    if (wide_constant != 5000000000) return 3;

    if (sizeof(enum Colour) != 1) return 10;
    if (sizeof(enum Wide) != 8) return 11;
    if (sizeof(enum Signed) != 2) return 12;
    if (sizeof(enum Plain) != 4) return 13;

    if ((int)colour != 2) return 20;
    /* A wide enumeration constant must not be truncated to int. */
    if (widen(big) != 5000000000) return 21;
    if ((long long)HUGE != 5000000000) return 22;
    if ((int)negative != -300) return 23;
    if ((int)SMALL != 1) return 24;

    if (classify(0) != 10) return 30;
    if (classify(8) != 20) return 31;
    if (classify(16) != 30) return 32;

    if (sizeof(sized_by_constant) / sizeof(int) != 8) return 40;
    if (sizeof(local_array) / sizeof(int) != 4) return 41;

    printf("%d %d %d %d\n", limit, doubled, local, (int)narrow);
    printf("%llu %llu %llu %llu\n", (unsigned long long)sizeof(enum Colour),
           (unsigned long long)sizeof(enum Wide), (unsigned long long)sizeof(enum Signed),
           (unsigned long long)sizeof(enum Plain));
    printf("%d %lld %d\n", (int)colour, widen(big), (int)negative);
    printf("%d %d %d\n", classify(0), classify(8), classify(16));
    return 0;
}
