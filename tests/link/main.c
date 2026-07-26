#include <link_api.h>

int (*reserved_call)(int) = add;
int *reserved_data = &size;

int main(void) {
    if (shared_value != 10 || shared_pointer != &shared_value) return 1;
    if (first_private_address() == second_private_address()) return 2;
    if (*first_private_address() != 7 || *second_private_address() != 30) return 3;
    if (first_step(5) != 59) return 4;
    if (shared_value != 15 || *shared_pointer != 15) return 5;
    if (*first_private_address() != 12 || *second_private_address() != 32) return 6;
    if (add(size) != 6 || reserved_call(*reserved_data) != 6) return 7;
    if (reserved_call != add || reserved_data != &size) return 8;
    return 0;
}
