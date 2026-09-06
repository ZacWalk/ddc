int printf(const char *format, ...);

static_assert((0 && (1 / 0)) == 0);
static_assert((1 || (1 / 0)) == 1);

int div_in_loop(int a, int d, int n) {
    int sum = 0;
    for (int i = 0; i < n; i++) {
        if (d != 0) sum += a / d;
    }
    return sum;
}

int div_cse_guarded(int a, int d, int c) {
    int sum = 0;
    if (d != 0) sum += a / d;
    if (c && d != 0) sum += a / d;
    return sum;
}

int mod_guarded(int a, int d) {
    int r = 0;
    if (d != 0 && !(a == (-2147483647 - 1) && d == -1)) r += a % d;
    if (d != 0 && !(a == (-2147483647 - 1) && d == -1)) r += a % d;
    return r;
}

double uninit_double(int c) {
    double x;
    if (c) x = 2.5;
    return c ? x : 0.0;
}

float uninit_float(int c) {
    float x;
    if (c) x = 1.25f;
    return c ? x : 0.0f;
}

struct Pair { int a, b; };

int test_agg_assign(int c) {
    struct Pair x = {10, 20}, y = {30, 40}, z = {0, 0}, w = {0, 0};
    z = (c ? x : y);
    w = (z = (c ? y : x));
    return w.a + w.b;
}

int test_case_range(int x) {
    switch (x) {
    case -3 ... -1: return 10;
    case 0: return 20;
    case 1 ... 5: return 30;
    default: return 40;
    }
}

int test_unsigned_range(unsigned int x) {
    switch (x) {
    case 10u ... 20u: return 1;
    case 40u ... 30u: return 99;
    default: return 2;
    }
}

int test_volatile(void) {
    volatile int x = 7;
    int *volatile p = (int *)&x;
    *p = 11;
    return x + *p;
}

int test_uac(void) {
    int a = _Generic(1 + 1L, long: 1, default: 0);
    int b = _Generic(1u + 1L, unsigned long: 2, default: 0);
    int c = _Generic(1u + 1LL, long long: 4, default: 0);
    return a + b + c;
}

int header_phi_loop(int *base, int n) {
    int i = 0;
    int sum = 0;
    while (i < (sum += base[i], n)) {
        i = i + 1;
    }
    return sum;
}

int main(void) {
    int arr[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    if (div_in_loop(10, 0, 5) != 0) return 1;
    if (div_in_loop(10, 2, 5) != 25) return 2;
    if (div_cse_guarded(10, 0, 1) != 0) return 3;
    if (div_cse_guarded(10, 2, 1) != 10) return 4;
    if (mod_guarded(-2147483647 - 1, -1) != 0) return 5;
    if (mod_guarded(17, 5) != 4) return 6;
    if (uninit_double(1) != 2.5 || uninit_double(0) != 0.0) return 7;
    if (uninit_float(1) != 1.25f || uninit_float(0) != 0.0f) return 8;
    if (test_agg_assign(1) != 70 || test_agg_assign(0) != 30) return 9;
    if (test_case_range(-4) != 40 || test_case_range(-3) != 10 || test_case_range(-2) != 10 ||
        test_case_range(-1) != 10 || test_case_range(0) != 20 || test_case_range(1) != 30 ||
        test_case_range(3) != 30 || test_case_range(5) != 30 || test_case_range(6) != 40) return 10;
    if (test_unsigned_range(9u) != 2 || test_unsigned_range(10u) != 1 || test_unsigned_range(15u) != 1 ||
        test_unsigned_range(20u) != 1 || test_unsigned_range(21u) != 2) return 11;
    if (test_volatile() != 22) return 12;
    if (test_uac() != 7) return 13;
    if (header_phi_loop(arr, 4) != 15) return 14;
    printf("ok\n");
    return 0;
}
