/* Global initialisers, statics and string data. */
int printf(const char *format, ...);

int counter = 5;
int table[6] = {1, 2, 3, 4, 5, 6};
char message[16] = "hi there";
const char *name = "ddc";
int *table_pointer = table;
int uninitialised;

struct Pair {
    int first;
    int second;
};

struct Pair pairs[3] = {{1, 2}, {3, 4}, {5, 6}};

struct Linked {
    int tag;
    int *first;
    int *second;
    char tail;
};

struct Linked linked[2] = {{23, table + 1, table + 2, 7},
                          {42, table + 3, table + 4, 9}};

int next_id(void) {
    static int id = 100;
    id = id + 1;
    return id;
}

int main(void) {
    int index;
    int total = 0;

    if (counter != 5) return 1;
    if (uninitialised != 0) return 2;

    for (index = 0; index < 6; index = index + 1) total = total + table[index];
    if (total != 21) return 3;

    if (message[0] != 'h' || message[7] != 'e' || message[8] != 0) return 4;
    if (name[0] != 'd' || name[2] != 'c') return 5;
    if (table_pointer[2] != 3) return 6;

    if (pairs[0].first != 1 || pairs[1].second != 4 || pairs[2].first != 5) return 7;
    if (linked[0].tag != 23 || linked[0].first != table + 1 ||
        linked[0].second != table + 2 || linked[0].tail != 7) return 14;
    if (linked[1].tag != 42 || linked[1].first != table + 3 ||
        linked[1].second != table + 4 || linked[1].tail != 9) return 15;
    if (*linked[0].first != 2 || *linked[0].second != 3 ||
        *linked[1].first != 4 || *linked[1].second != 5) return 16;

    if (next_id() != 101) return 8;
    if (next_id() != 102) return 9;
    if (next_id() != 103) return 10;

    {
        int local[4] = {9, 8, 7, 6};
        char text[6] = "abc";
        struct Pair pair = {11, 22};
        if (local[0] != 9 || local[3] != 6) return 11;
        if (text[0] != 'a' || text[3] != 0) return 12;
        if (pair.first != 11 || pair.second != 22) return 13;
    }

    printf("%s says %s\n", name, message);
    printf("total=%d id=%d\n", total, next_id());
    return 0;
}
