struct Bytes { unsigned char data[37]; };
struct Record { int tag; double value; char text[9]; };
union Value { int number; double real; };

void copy_bytes(struct Bytes *dst, struct Bytes *src) { *dst = *src; }

long long copy_cycle(long long a, long long b, long long c, long long d, long long e,
                     long long f, struct Bytes *dst, struct Bytes *src) {
    long long total = a + b + c + d + e + f;
    *dst = *src;
    return total;
}

long long copy_live(long long a, long long b, long long c, long long d, long long e,
                    struct Bytes *src, struct Bytes *dst, long long f, long long g,
                    long long h, long long i, long long j, long long k, long long l) {
    *dst = *src;
    return a + b + c + d + e + f + g + h + i + j + k + l + dst->data[36] + src->data[0];
}

int partial(int seed) {
    int values[1000] = {seed, 7};
    struct Record record = {seed};
    char text[64] = "hi";
    int i;
    for (i = 2; i < 1000; i++) if (values[i] != 0) return 1;
    for (i = 3; i < 64; i++) if (text[i] != 0) return 2;
    if (text[0] != 'h' || text[1] != 'i' || text[2] != 0) return 3;
    if (record.tag != seed || record.value != 0.0 || record.text[8] != 0) return 4;
    return values[0] != seed || values[1] != 7;
}

int main(void) {
    struct Bytes a;
    struct Bytes b;
    int i;
    for (i = 0; i < 37; i++) a.data[i] = i * 5 + 1;
    copy_bytes(&b, &a);
    for (i = 0; i < 37; i++) if (b.data[i] != a.data[i]) return 1;
    copy_bytes(&b, &b);
    if (b.data[0] != 1 || b.data[36] != 181) return 2;
    b.data[0] = 0;
    b.data[36] = 0;
    if (copy_cycle(1, 2, 3, 4, 5, 6, &b, &a) != 21) return 7;
    for (i = 0; i < 37; i++) if (b.data[i] != a.data[i]) return 8;
    if (copy_live(1, 2, 3, 4, 5, &a, &b, 6, 7, 8, 9, 10, 11, 12) != 260) return 3;
    if (partial(13) || partial(-7)) return 4;
    {
        struct Record source = {3, 1.25, "abc"};
        struct Record copy = source;
        union Value original;
        union Value duplicate;
        original.real = 2.5;
        duplicate = original;
        if (copy.tag != 3 || copy.value != 1.25 || copy.text[2] != 'c' || copy.text[8] != 0) return 5;
        if (duplicate.real != 2.5) return 6;
    }
    return 0;
}
