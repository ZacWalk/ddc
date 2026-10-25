struct NativeBytes { unsigned char data[37]; };
void native_copy(struct NativeBytes *dst, struct NativeBytes *src) { *dst = *src; }

int native_partial(int seed) {
    int values[4096] = {seed, 11};
    char text[33] = "hello";
    int i;
    for (i = 2; i < 4096; i++) if (values[i] != 0) return -1;
    for (i = 6; i < 33; i++) if (text[i] != 0) return -2;
    return values[0] + values[1] + text[0] + text[5];
}

int probe_small(int x) { volatile unsigned char a[4080]; a[0] = x; a[4079] = x + 1; return a[0] + a[4079]; }
int probe_page(int x) { volatile unsigned char a[4096]; a[0] = x; a[4095] = x + 1; return a[0] + a[4095]; }
int probe_near(int x) { volatile unsigned char a[524272]; a[0] = x; a[524271] = x + 1; return a[0] + a[524271]; }
int probe_far(int x) { volatile unsigned char a[524288]; a[0] = x; a[524287] = x + 1; return a[0] + a[524287]; }
int native_unwind_probe(void);

double probe_mixed(int a, double b, float c, long long d, double e, float f) {
    volatile double values[75000];
    values[0] = b;
    values[74999] = e;
    return values[0] + values[74999] + a + c + d + f + native_unwind_probe();
}
