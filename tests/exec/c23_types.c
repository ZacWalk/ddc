/* C23 typeof, typeof_unqual, auto type inference, nullptr and attributes. */

int printf(const char *format, ...);

int numbers[4] = {10, 20, 30, 40};
const int locked = 9;

typeof(int) plain_int = 7;
typeof(numbers) copied_array = {1, 2, 3, 4};
typeof(locked) still_const = 3;
typeof_unqual(locked) writable = 4;

[[maybe_unused]] static int unused_helper(void) { return 1; }
[[deprecated]] int deprecated_global = 5;

struct Point {
    int x;
    int y;
};

static int sum_pair(const struct Point *point) { return point->x + point->y; }

int main(void) {
    auto small = 5;
    auto real = 2.5;
    auto decayed = numbers;
    auto letter = 'A';
    auto unsigned_value = 7u;
    auto wide = 123456789012345ll;

    typeof(small) same_kind = 11;
    typeof(&small) address = &small;
    typeof(numbers[0]) element = 12;

    int *null_pointer = nullptr;
    int *real_pointer = &small;
    [[maybe_unused]] int ignored = 0;
    struct Point point;

    point.x = 3;
    point.y = 4;

    /* typeof does not decay an array, but auto does. */
    if (sizeof(copied_array) != 16) return 1;
    if (sizeof(decayed) != sizeof(int *)) return 2;
    if (sizeof(small) != 4) return 3;
    if (sizeof(real) != 8) return 4;
    if (sizeof(wide) != 8) return 5;
    if (sizeof(unsigned_value) != 4) return 6;

    if (small != 5) return 10;
    if (real < 2.4 || real > 2.6) return 11;
    if (decayed[2] != 30) return 12;
    if (letter != 'A') return 13;
    if (same_kind != 11) return 14;
    if (*address != 5) return 15;
    if (element != 12) return 16;

    /* typeof_unqual drops the const, so this assignment is allowed. */
    writable = 40;
    if (writable != 40) return 20;
    if (still_const != 3) return 21;
    if (plain_int != 7) return 22;
    if (copied_array[3] != 4) return 23;

    if (null_pointer != nullptr) return 30;
    if (null_pointer) return 31;
    if (real_pointer == nullptr) return 32;
    if (!real_pointer) return 33;
    null_pointer = real_pointer;
    if (null_pointer == nullptr) return 34;
    null_pointer = nullptr;
    if (null_pointer != nullptr) return 35;

    if (sum_pair(&point) != 7) return 40;

    printf("%d %.1f %d %d %d\n", small, real, decayed[2], (int)letter, same_kind);
    printf("%llu %llu %llu\n", (unsigned long long)sizeof(copied_array),
           (unsigned long long)sizeof(decayed), (unsigned long long)sizeof(wide));
    printf("%d %d %d\n", null_pointer == nullptr, real_pointer != nullptr, writable);
    return 0;
}
