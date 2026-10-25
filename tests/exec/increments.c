/* Increment and decrement: a pointer moves by one element whatever the
   element size, and a _Bool is incremented in int and converted back, so it
   only ever holds 0 or 1. */

int printf(const char *format, ...);

struct wide {
    double value;
    char tag[12];
};

int main(void) {
    int ints[4] = {10, 20, 30, 40};
    double doubles[3] = {0.5, 1.5, 2.5};
    struct wide records[3] = {{1.0, "first"}, {2.0, "second"}, {3.0, "third"}};
    char text[] = "abc";
    int *ip = ints;
    double *dp = &doubles[2];
    struct wide *wp = records;
    char *cp = text;
    _Bool flag = 0;
    _Bool other = 1;
    int before;
    int after;

    if (*++ip != 20) return 1;
    if (*ip++ != 20 || *ip != 30) return 2;
    if (*--ip != 20) return 3;
    if (ip - ints != 1) return 4;
    if (*--dp != 1.5 || *dp-- != 1.5 || *dp != 0.5) return 5;
    if ((++wp)->value != 2.0 || (wp++)->value != 2.0 || wp->tag[0] != 't') return 6;
    if (*++cp != 'b' || *++cp != 'c') return 7;
    for (ip = ints; ip < ints + 4; ++ip) *ip += 1;
    if (ints[0] != 11 || ints[3] != 41) return 8;

    ++flag;
    ++flag;
    if (flag != 1) return 20;
    before = other++;
    if (before != 1 || other != 1) return 21;
    after = --flag;
    if (after != 0 || flag != 0) return 22;
    flag--;
    if (flag != 1) return 23;
    flag--;
    if (flag != 0) return 24;
    other = 0;
    other += 2;
    if (other != 1) return 25;

    printf("%d %d %.1f %s %d %d\n", ints[1], (int)(ip - ints), *dp, wp->tag, flag, other);
    return 0;
}
