/* Minimal end to end check: arithmetic, locals and control flow. */
int square(int x) { return x * x; }

int main(void) {
    int total = 0;
    int i;
    for (i = 1; i <= 10; i = i + 1) {
        total = total + square(i);
    }
    if (total != 385) return 1;
    if (square(7) != 49) return 2;
    return 0;
}
