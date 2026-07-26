#include <link_api.h>

static int private_value = 30;

static int private_step(int value) {
    private_value += value;
    return private_value;
}

int *second_private_address(void) {
    return &private_value;
}

int second_step(int value) {
    return private_step(value);
}
