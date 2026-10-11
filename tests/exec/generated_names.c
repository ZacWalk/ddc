/* Names that only collide with what ddc itself writes: globals called _TEXT and
   _DATA (the MASM backend's own segment names), and static locals of a function
   whose name is long enough that their generated symbols once lost the part
   that keeps them apart. */
int printf(const char *format, ...);

int _TEXT = 1;
static int _DATA[2] = {2, 3};

int count_calls_of_a_function_whose_name_is_long_enough_that_its_static_locals_once_overflowed_the_fixed_buffer_their_symbols_were_built_in(
    int which) {
    static int first_counter = 100;
    static int second_counter = 200;
    if (which) return ++second_counter;
    return ++first_counter;
}

int main(void) {
    int a = count_calls_of_a_function_whose_name_is_long_enough_that_its_static_locals_once_overflowed_the_fixed_buffer_their_symbols_were_built_in(0);
    int b = count_calls_of_a_function_whose_name_is_long_enough_that_its_static_locals_once_overflowed_the_fixed_buffer_their_symbols_were_built_in(1);
    int c = count_calls_of_a_function_whose_name_is_long_enough_that_its_static_locals_once_overflowed_the_fixed_buffer_their_symbols_were_built_in(0);
    printf("%d %d %d %d %d\n", _TEXT, _DATA[0] + _DATA[1], a, b, c);
    return _TEXT == 1 && a == 101 && b == 201 && c == 102 ? 0 : 1;
}
