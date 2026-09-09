/* Dense integer kernel: repeated 64x64 matrix multiply.
   Exercises loop nests, address arithmetic and register pressure. */
int printf(const char *format, ...);

int a[4096];
int b[4096];
int c[4096];

int main(void) {
    int repeat;
    int i;
    int j;
    int k;
    long long checksum = 0;

    for (i = 0; i < 4096; i = i + 1) {
        a[i] = (i * 7 + 3) % 101;
        b[i] = (i * 13 + 5) % 97;
    }

    for (repeat = 0; repeat < 400; repeat = repeat + 1) {
        for (i = 0; i < 64; i = i + 1) {
            for (j = 0; j < 64; j = j + 1) {
                int total = 0;
                for (k = 0; k < 64; k = k + 1) {
                    total = total + a[i * 64 + k] * b[k * 64 + j];
                }
                c[i * 64 + j] = total;
            }
        }
        checksum = checksum + c[repeat % 4096];
    }

    for (i = 0; i < 4096; i = i + 1) checksum = checksum + c[i];
    printf("matmul checksum %lld\n", checksum);
    return 0;
}
