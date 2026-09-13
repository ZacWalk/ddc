#include <link_api.h>

int shared_value = 10;
int *shared_pointer = &shared_value;
static int private_value = 7;
int size = 3;

int add(int value) {
    return value + size;
}

static int private_step(int value) {
    private_value += value;
    return private_value;
}

int *first_private_address(void) {
    return &private_value;
}

int first_step(int value) {
    int local = private_step(value);
    shared_value += value;
    return local + second_step(2) + *shared_pointer;
}
