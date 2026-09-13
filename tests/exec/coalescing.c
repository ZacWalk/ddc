int calls;
int data[14] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14};

int identity(int value) {
    calls = calls + 1;
    return value;
}

int integer_chain(int x, int y) {
    int t = x + y;
    t = t * 7;
    t = t ^ 85;
    t = t & 255;
    t = t | 2;
    return -t;
}

int live_left(int x, int y) {
    int t = x - y;
    return t + x;
}

int dying_right(int x, int y) {
    int t = x * y;
    return t - x;
}

int across_divide(int x, int y, int z) {
    int t = x + y;
    return t + z / y + z % y;
}

int across_shift(int x, int y, int z) {
    int t = y + z;
    return t + (x << (z & 7));
}

int across_call(int x, int y) {
    int t = x + y;
    return t + identity(y);
}

int shift_left_in_rcx(int amount, int value) { return value << amount; }

int late_spill(int x, int y, volatile int *p) {
    int t = x + y;
    int a = p[0];
    int b = p[1];
    int c = p[2];
    int d = p[3];
    int e = p[4];
    int f = p[5];
    int g = p[6];
    int h = p[7];
    int i = p[8];
    int j = p[9];
    int k = p[10];
    int l = p[11];
    int m = p[12];
    int n = p[13];
    int sum = a + b + c + d + e + f + g + h + i + j + k + l + m + n;
    return sum + t;
}

int phi_loop(int n) {
    int a = 1;
    int b = 2;
    int i;
    for (i = 0; i < n; i = i + 1) {
        int t = a + b;
        if ((i & 1) != 0) a = t - 1;
        else a = b + 3;
        b = t;
    }
    return a * 1000 + b;
}

double float_chain(double x, double y) {
    return -((x - y) / y);
}

float float_live_left(float x, float y) {
    float t = x - y;
    return t + x;
}

double float_across_call(double x, double y) {
    double t = x + y;
    int v = identity(5);
    return t * v;
}

int pressure(int x, int y, int n, int a, int b, int c, int d,
             int e, int f, int g, int h, int j, int k, int l) {
    int t = x + y;
    int i;
    int sum = 0;
    for (i = 0; i < n; i = i + 1) {
        sum = sum + a + b + c + d + e + f + g + h + j + k + l;
    }
    return sum + t;
}

unsigned long long width_changes(unsigned long long value) {
    unsigned int low = (unsigned int)value;
    low = low + 1u;
    return (unsigned long long)low;
}

int main(void) {
    int i;
    for (i = 1; i <= 8; i = i + 1) {
        if (integer_chain(i, 3) != -((((i + 3) * 7 ^ 85) & 255) | 2)) return 1;
        if (live_left(i, 3) != 2 * i - 3) return 2;
        if (dying_right(i, 3) != 2 * i) return 3;
        if (across_divide(i, 3, 25) != i + 12) return 4;
        if (across_shift(i, 3, 2) != 5 + i * 4) return 5;
        if (across_call(i, 3) != i + 6) return 6;
    }
    if (calls != 8) return 7;
    if (phi_loop(0) != 1002 || phi_loop(1) != 5003 ||
        phi_loop(2) != 7008 || phi_loop(4) != 25026) return 8;
    if (float_chain(18.0, 3.0) != -5.0) return 9;
    if (float_live_left(9.0, 2.0) != 16.0) return 10;
    if (float_across_call(2.5, 1.5) != 20.0 || calls != 9) return 11;
    if (pressure(10, 20, 3, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11) != 228) return 12;
    if (width_changes(0xABCDEF00FFFFFFFFULL) != 0) return 13;
    if (width_changes(0xABCDEF0080000000ULL) != 2147483649ULL) return 14;
    if (shift_left_in_rcx(3, 5) != 40) return 15;
    if (late_spill(10, 20, data) != 135) return 16;
    return 0;
}
