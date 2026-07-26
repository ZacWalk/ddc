/* Recursion, function pointers, many arguments and library calls. */
int printf(const char *format, ...);
int strlen_ddc(const char *text);

int factorial(int n) { return n <= 1 ? 1 : n * factorial(n - 1); }

int fibonacci(int n) {
    if (n < 2) return n;
    return fibonacci(n - 1) + fibonacci(n - 2);
}

int add(int a, int b) { return a + b; }
int multiply(int a, int b) { return a * b; }

int apply(int (*operation)(int, int), int a, int b) { return operation(a, b); }

int many(int a, int b, int c, int d, int e, int f, int g, int h) {
    return a + b * 2 + c * 3 + d * 4 + e * 5 + f * 6 + g * 7 + h * 8;
}

int strlen_ddc(const char *text) {
    int length = 0;
    while (text[length] != 0) length = length + 1;
    return length;
}

int main(void) {
    if (factorial(6) != 720) return 1;
    if (fibonacci(15) != 610) return 2;
    if (apply(add, 3, 4) != 7) return 3;
    if (apply(multiply, 3, 4) != 12) return 4;
    if (many(1, 2, 3, 4, 5, 6, 7, 8) != 204) return 5;

    {
        int (*table[2])(int, int);
        table[0] = add;
        table[1] = multiply;
        if (table[0](10, 20) != 30) return 6;
        if (table[1](10, 20) != 200) return 7;
    }

    if (strlen_ddc("hello") != 5) return 8;
    if (strlen_ddc("") != 0) return 9;

    printf("factorial(6)=%d\n", factorial(6));
    printf("fib(15)=%d\n", fibonacci(15));
    printf("text=%s len=%d\n", "abcdef", strlen_ddc("abcdef"));
    return 0;
}
