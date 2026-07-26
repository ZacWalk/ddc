int large(int a, int b, int c, int d, int e, int f) {
    volatile unsigned char bytes[600000];
    int i;
    bytes[0] = a;
    bytes[599999] = f;
    for (i = 4096; i < 599999; i += 4096) bytes[i] = i / 4096;
    return bytes[0] + bytes[599999] + bytes[4096] + b + c + d + e;
}

double mixed(int a, double b, float c, long long d, double e, float f) {
    volatile double values[1024];
    values[0] = b;
    values[1023] = e;
    return values[0] + values[1023] + a + c + d + f;
}

int zeroed(int value) {
    int values[4096] = {value};
    int i;
    for (i = 1; i < 4096; i++) if (values[i] != 0) return -1;
    return values[0];
}

int main(void) {
    if (large(1, 2, 3, 4, 5, 6) != 22) return 1;
    if (mixed(1, 2.5, 3.5f, 4, 5.5, 6.5f) != 23.0) return 2;
    if (zeroed(17) != 17) return 3;
    return 0;
}
