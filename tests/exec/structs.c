/* Structs, unions, enums, typedefs and nested member access. */
typedef struct Point Point;

struct Point {
    int x;
    int y;
};

struct Line {
    Point start;
    Point end;
    char label;
};

union Bits {
    unsigned int word;
    unsigned char bytes[4];
};

enum Colour { Red, Green = 10, Blue };

struct Point origin = {3, 4};

int length_squared(struct Point *p) { return p->x * p->x + p->y * p->y; }

int main(void) {
    struct Line line;
    union Bits bits;
    struct Point copy;

    if (origin.x != 3 || origin.y != 4) return 1;
    if (length_squared(&origin) != 25) return 2;

    line.start.x = 1;
    line.start.y = 2;
    line.end.x = 4;
    line.end.y = 6;
    line.label = 'L';
    if (line.end.x - line.start.x != 3) return 3;
    if (line.label != 76) return 4;

    copy = line.start;
    if (copy.x != 1 || copy.y != 2) return 5;
    copy.x = 50;
    if (line.start.x != 1) return 6;

    bits.word = 0x04030201u;
    if (bits.bytes[0] != 1) return 7;
    if (bits.bytes[3] != 4) return 8;
    bits.bytes[1] = 0xFF;
    if (bits.word != 0x0403FF01u) return 9;

    if (Red != 0) return 10;
    if (Green != 10) return 11;
    if (Blue != 11) return 12;

    {
        Point points[3];
        int index;
        for (index = 0; index < 3; index = index + 1) {
            points[index].x = index;
            points[index].y = index * index;
        }
        if (points[2].y != 4) return 13;
        if (length_squared(&points[2]) != 20) return 14;
    }

    {
        struct Point *pointer = &line.end;
        pointer->x = pointer->x + 10;
        if (line.end.x != 14) return 15;
    }

    if (sizeof(struct Point) != 8) return 16;
    if (sizeof(struct Line) != 20) return 17;
    if (sizeof(union Bits) != 4) return 18;

    return 0;
}
