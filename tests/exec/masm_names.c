/* C identifiers that are also MASM reserved words — x87 and general-purpose
   mnemonics, register names and operators — must still assemble and keep
   their C linkage on the MASM backend. */
int printf(const char *format, ...);
double fabs(double x);

int ax = 7;
static int cl[2] = {3, 4};
static int str(int x) { return x * 2; }
int mod(int a, int b) { return a % b; }
static double fsin(double x) { return -x; }
int (*bswap)(int, int) = mod;
double (*math)(double) = fabs;

int main(void) {
    double magnitude = fabs(-2.5);
    int ok = magnitude == 2.5 && math(-1.0) == 1.0 && ax == 7 && cl[1] == 4 &&
             str(ax) == 14 && mod(17, 5) == 2 && bswap(9, 4) == 1 && fsin(1.5) == -1.5;
    printf("%.1f %d %d %d %d %d %.1f\n", magnitude, ax, cl[0] + cl[1], str(21), mod(10, 4),
           bswap(11, 4), fsin(0.5));
    return ok ? 0 : 1;
}
