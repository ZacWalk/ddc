/* Brace elision fills a nested aggregate from the enclosing list, and C11
   anonymous structs and unions are members whose own members are reached
   directly, in expressions, initialisers and designators. */

int printf(const char *format, ...);

struct point { int x, y; };
struct rect { struct point tl, br; const char *name; };
struct named { char name[8]; int count; };
struct variant {
    int kind;
    union { int whole; float real; };
    struct { short low, high; };
};
struct layered { int a; union { struct { int b, c; }; long long both; }; };

struct rect global_rect = {1, 2, 5, 8, "global"};
int grid[2][3] = {1, 2, 3, 4, 5, 6};
int partial[3][2] = {1, 2, 3};
struct named people[] = {"ann", 30, "bob", 41};
struct variant global_variant = {7, 3, 4, 5};
struct variant designated_variant = {.real = 0.5f, .high = -2, .kind = 9};
int *variant_member = &global_variant.whole;

int main(void) {
    struct rect local = {1, 2, 5, 8, "local"};
    struct point corner = {10, 20};
    struct rect mixed = {corner, {30, 40}, "mixed"};
    struct rect after_designator = {.br = 5, 6, "d"};
    int matrix[2][3] = {1, 2, 3, 4, 5, 6};
    int rows[][2] = {1, 2, 3};
    char letters[2][3] = {'x', 'y', 'z', 'q'};
    struct variant value = {1, 2, 3, 4};
    struct variant *pointer = &value;
    struct layered layers = {1, 2, 3};

    if (sizeof(struct variant) != 12 || sizeof(struct layered) != 16) return 1;
    if (local.br.y != 8 || global_rect.tl.y != 2 || local.name[0] != 'l') return 2;
    if (mixed.tl.x != 10 || mixed.br.y != 40) return 3;
    if (after_designator.tl.x != 0 || after_designator.br.x != 5 ||
        after_designator.br.y != 6 || after_designator.name[0] != 'd') return 4;
    if (matrix[1][0] != 4 || grid[1][2] != 6 || partial[1][0] != 3 || partial[2][1] != 0) return 5;
    if (sizeof rows != 4 * sizeof(int) || rows[1][0] != 3 || rows[1][1] != 0) return 6;
    if (letters[1][0] != 'q' || letters[1][1] != 0) return 7;
    if (sizeof people != 2 * sizeof(struct named) || people[1].count != 41) return 8;
    if (value.whole != 2 || value.low != 3 || value.high != 4) return 9;
    value.real = 1.5f;
    pointer->low = 77;
    if (value.real != 1.5f || value.low != 77 || value.high != 4) return 10;
    if (global_variant.high != 5 || *variant_member != 3) return 11;
    if (designated_variant.kind != 9 || designated_variant.real != 0.5f ||
        designated_variant.low != 0 || designated_variant.high != -2) return 12;
    if (layers.b != 2 || layers.c != 3) return 13;
    layers.both = 0;
    layers.c = 1;
    if (layers.both != 4294967296LL) return 14;
    printf("%d %d %s %s %d %d %.1f %lld\n", local.br.x, matrix[1][2], people[0].name,
           global_rect.name, value.kind, pointer->low, value.real, layers.both);
    return 0;
}
