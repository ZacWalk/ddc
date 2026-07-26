/* Static initialisers are evaluated at compile time: floating constant
   expressions keep their fractions and signs, conversions follow C, and the
   address of an array element or member is an address constant. */

int printf(const char *format, ...);

struct pair {
    int first;
    int items[3];
};

int primes[] = {2, 3, 5, 7, 11, 13};
struct pair pairs[2] = {{1, {2, 3, 4}}, {5, {6, 7, 8}}};
int *third = &primes[2];
int *last = &primes[5];
int *member_element = &pairs[1].items[2];
const char *tail = &"hello"[3];

double third_part = 1.0 / 3.0;
double negative = -2.25;
double negative_int = -7;
float float_sum = 0.1f + 0.2f;
float rounded = 16777217;
double unsigned_max = 18446744073709551615ULL;
double nested = (2.0 * 3.5 - 1.25) / -0.5;
double selected = 1 ? 0.5 : 2.5;
double list[3] = {-1.5, 2.0 / 8.0, -(1.0 / 4.0)};
int truncated = 1.5 + 1.5;
int truncated_negative = -2.75;
_Bool from_half = 0.5;
_Bool from_two = 2;
int compared = 0.5 < 0.7;
int negated = !0.5;
long long large = 9e18;
unsigned long long larger = 1.5e19;
int sized[(int)(2.5 * 2)];
_Static_assert(0.5 < 0.7, "floating comparison");
_Static_assert((int)(2.5 * 2) == 5, "cast of a floating product");

static double scaled(void) {
    static double factor = -0.125;
    static float half = 1.0f / 2.0f;
    factor *= 2;
    return factor + half;
}

int main(void) {
    double first_call;
    double second_call;
    if (*third != 5 || *last != 13 || *member_element != 8 || tail[0] != 'l') return 1;
    if (third_part < 0.333 || third_part > 0.334 || negative != -2.25 || negative_int != -7.0) return 2;
    if (float_sum != 0.1f + 0.2f || rounded != 16777216.0f) return 3;
    if (unsigned_max != 18446744073709551615.0 || nested != -11.5 || selected != 0.5) return 4;
    if (list[0] != -1.5 || list[1] != 0.25 || list[2] != -0.25) return 5;
    if (truncated != 3 || truncated_negative != -2 || from_half != 1 || from_two != 1) return 6;
    if (compared != 1 || negated != 0 || large != 9000000000000000000LL) return 7;
    if (larger != 15000000000000000000ULL || sizeof sized != 5 * sizeof(int)) return 8;
    first_call = scaled();
    second_call = scaled();
    if (first_call != 0.25 || second_call != 0.0) return 9;
    printf("%.17g %g %g %.9g %.1f %g %g %d %d\n", third_part, negative, list[2], float_sum,
           rounded, nested, first_call, truncated, from_two);
    return 0;
}
