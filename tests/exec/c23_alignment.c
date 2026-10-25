/* alignas on objects and members, C23 6.7.5. The alignment is a property of the
   declaration, so sizeof must not change with it. */
int printf(const char *format, ...);

alignas(16) int over_aligned_global;
alignas(double) int type_form_global;
alignas(8) char small_global;
int plain_global;

struct Padded {
    char first;
    alignas(8) int aligned_member;
};

union Overlaid {
    char bytes[4];
    alignas(16) int wide;
};

/* An aligned record object declared twice: the alignment survives, and the
   second declaration is not a conflicting one. */
struct Padded declared_twice;
alignas(16) struct Padded declared_twice;

static int aligned_to(const void *pointer, unsigned long long alignment) {
    return ((unsigned long long)pointer % alignment) == 0;
}

int main(void) {
    alignas(16) int over_aligned_local;
    alignas(16) char buffer[20];
    _Alignas(8) short c11_spelling;
    struct Padded padded;
    union Overlaid overlaid;
    int plain_local;

    if (!aligned_to(&over_aligned_global, 16)) return 1;
    if (!aligned_to(&type_form_global, 8)) return 2;
    if (!aligned_to(&small_global, 8)) return 3;
    if (!aligned_to(&over_aligned_local, 16)) return 4;
    if (!aligned_to(&buffer[0], 16)) return 5;
    if (!aligned_to(&c11_spelling, 8)) return 6;

    /* alignas does not change the type, so the size is untouched. */
    if (sizeof(over_aligned_global) != sizeof(plain_global)) return 7;
    if (sizeof(over_aligned_local) != sizeof(plain_local)) return 8;
    if (sizeof(buffer) != 20) return 9;

    /* A member's alignment moves it, and widens the struct that holds it. */
    if (alignof(struct Padded) != 8) return 10;
    if (sizeof(struct Padded) != 16) return 11;
    if ((char *)&padded.aligned_member - (char *)&padded != 8) return 12;
    if (!aligned_to(&padded.aligned_member, 8)) return 13;

    if (alignof(union Overlaid) != 16) return 14;
    if (sizeof(union Overlaid) != 16) return 15;
    if (!aligned_to(&overlaid.wide, 16)) return 16;
    if (!aligned_to(&declared_twice, 16)) return 19;

    /* alignas(0) is required to have no effect. */
    {
        alignas(0) int untouched;
        if (alignof(int) != 4) return 17;
        if (sizeof(untouched) != 4) return 18;
    }

    printf("alignment %d %d %d\n", (int)alignof(struct Padded), (int)sizeof(struct Padded),
           (int)sizeof(union Overlaid));
    return 0;
}
