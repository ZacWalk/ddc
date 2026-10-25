static int second(int, int value);

static int second(int, int value) {
    return value;
}

static int stack_parameter(int, int, int, int, int, int value) {
    return value;
}

static double mixed_parameter(double, int, double value) {
    return value;
}

static int array_parameter(int [], int value) {
    return value;
}

static int callback_parameter(int (*)(int), int value) {
    return value;
}

static int identity(int value) {
    return value;
}

int main(void) {
    int values[2] = { 1, 2 };
    if (second(12, 42) != 42) return 1;
    if (stack_parameter(1, 2, 3, 4, 5, 67) != 67) return 2;
    if (mixed_parameter(1.25, 9, 3.5) != 3.5) return 3;
    if (array_parameter(values, 18) != 18) return 4;
    if (callback_parameter(identity, 27) != 27) return 5;
    return 0;
}
