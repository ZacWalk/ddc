/* Designated initialisers, compound literals and _Generic. */

int printf(const char *format, ...);

struct Point {
    int x;
    int y;
    int z;
};

struct Nest {
    struct Point point;
    int tag;
};

/* Designators may appear out of order, may skip elements, and later ones
   override earlier ones. */
int sparse[8] = {[2] = 22, [5] = 55, [0] = 1};
int inferred_length[] = {[4] = 9};
int overridden[3] = {[0] = 1, [1] = 2, [0] = 10};
struct Point named = {.y = 20, .x = 10};
struct Point only_last = {.z = 30};
struct Nest chained = {.point.x = 1, .point.z = 3, .tag = 7};
int after_designator[5] = {1, 2, [4] = 44};
struct Point positional_after_named = {.x = 1, 2, 3};

/* File-scope compound literals have static storage duration. */
int *static_array = (int[]){7, 8, 9};
struct Point *static_point = &(struct Point){3, 4};

static int sum_point(const struct Point *point) { return point->x + point->y + point->z; }

static const char *classify_int(void) {
    int value = 0;
    return _Generic(value, int: "int", double: "double", default: "other");
}

int evaluations = 0;

static int bump(void) {
    evaluations += 1;
    return 0;
}

int main(void) {
    int index;
    int total = 0;

    struct Point local_named = {.y = 5, .x = 4};
    int local_sparse[4] = {[1] = 11, [3] = 33};
    struct Nest local_chained = {.point.y = 9, .tag = 2};

    struct Point literal = (struct Point){1, 2, 3};
    int direct_member = (struct Point){5, 6, 7}.y;
    int *literal_array = (int[]){10, 20, 30};
    int literal_designated = (struct Point){.z = 42}.z;

    char letter = 'a';
    double real = 1.5;
    float small = 2.5f;
    long long wide = 7;
    unsigned int unsigned_value = 8u;
    int *pointer = &index;
    const int qualified = 3;

    if (sparse[0] != 1 || sparse[2] != 22 || sparse[5] != 55) return 1;
    if (sparse[1] != 0 || sparse[7] != 0) return 2;
    if (sizeof(inferred_length) / sizeof(int) != 5) return 3;
    if (inferred_length[4] != 9 || inferred_length[0] != 0) return 4;
    if (overridden[0] != 10 || overridden[1] != 2) return 5;
    if (named.x != 10 || named.y != 20 || named.z != 0) return 6;
    if (only_last.z != 30 || only_last.x != 0) return 7;
    if (chained.point.x != 1 || chained.point.z != 3 || chained.tag != 7) return 8;
    if (chained.point.y != 0) return 9;
    if (after_designator[0] != 1 || after_designator[1] != 2) return 10;
    if (after_designator[4] != 44 || after_designator[2] != 0) return 11;
    if (positional_after_named.x != 1 || positional_after_named.y != 2) return 12;
    if (positional_after_named.z != 3) return 13;

    if (local_named.x != 4 || local_named.y != 5 || local_named.z != 0) return 20;
    if (local_sparse[1] != 11 || local_sparse[3] != 33) return 21;
    if (local_sparse[0] != 0 || local_sparse[2] != 0) return 22;
    if (local_chained.point.y != 9 || local_chained.tag != 2) return 23;

    if (literal.x != 1 || literal.y != 2 || literal.z != 3) return 30;
    if (direct_member != 6) return 31;
    if (literal_array[0] != 10 || literal_array[2] != 30) return 32;
    if (literal_designated != 42) return 33;
    if (sum_point(&(struct Point){20, 21, 22}) != 63) return 34;
    if (static_array[1] != 8 || static_point->y != 4) return 35;

    /* A compound literal is a fresh object each time it is evaluated. */
    for (index = 0; index < 3; index += 1) {
        int *fresh = (int[]){index, index * 2};
        total += fresh[0] + fresh[1];
    }
    if (total != 9) return 40;

    if (_Generic(index, int: 1, default: 0) != 1) return 50;
    if (_Generic(real, double: 1, default: 0) != 1) return 51;
    if (_Generic(small, float: 1, default: 0) != 1) return 52;
    if (_Generic(letter, char: 1, default: 0) != 1) return 53;
    if (_Generic(wide, long long: 1, default: 0) != 1) return 54;
    if (_Generic(unsigned_value, unsigned int: 1, default: 0) != 1) return 55;
    if (_Generic(pointer, int *: 1, default: 0) != 1) return 56;
    /* The controlling expression undergoes lvalue conversion, so const is
       dropped before the associations are matched. */
    if (_Generic(qualified, int: 1, default: 0) != 1) return 57;
    if (_Generic("text", char *: 1, default: 0) != 1) return 58;

    /* The controlling expression is never evaluated. */
    if (_Generic(bump(), int: 1, default: 0) != 1) return 60;
    if (evaluations != 0) return 61;

    printf("%d %d %d %d\n", sparse[2], inferred_length[4], named.x, chained.tag);
    printf("%d %d %d %d\n", literal.z, direct_member, literal_array[1], literal_designated);
    printf("%s %d\n", classify_int(), total);
    return 0;
}
