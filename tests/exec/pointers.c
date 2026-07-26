/* Pointers, arrays and pointer arithmetic. */
int global_table[5];
int *global_pointer;

int sum(int *values, int count) {
    int total = 0;
    int index;
    for (index = 0; index < count; index = index + 1) {
        total = total + values[index];
    }
    return total;
}

void fill(int *values, int count, int start) {
    int index = 0;
    while (index < count) {
        *(values + index) = start + index;
        index = index + 1;
    }
}

int main(void) {
    int local[8];
    int i;

    fill(local, 8, 1);
    for (i = 0; i < 8; i = i + 1) {
        if (local[i] != i + 1) return 1;
    }
    if (sum(local, 8) != 36) return 2;

    {
        int *p = local;
        int *q = local + 5;
        if (q - p != 5) return 3;
        if (*q != 6) return 4;
        p = p + 2;
        if (*p != 3) return 5;
        p++;
        if (*p != 4) return 6;
        p--;
        if (*p != 3) return 7;
        if (p < q == 0) return 8;
        if (p == q) return 9;
    }

    fill(global_table, 5, 10);
    if (sum(global_table, 5) != 60) return 10;
    global_pointer = global_table;
    if (global_pointer[3] != 13) return 11;
    global_pointer[3] = 99;
    if (global_table[3] != 99) return 12;

    {
        int matrix[3][4];
        int row;
        int column;
        for (row = 0; row < 3; row = row + 1) {
            for (column = 0; column < 4; column = column + 1) {
                matrix[row][column] = row * 10 + column;
            }
        }
        if (matrix[2][3] != 23) return 13;
        if (matrix[0][0] != 0) return 14;
        if (matrix[1][2] != 12) return 15;
    }

    {
        int value = 42;
        int *pointer = &value;
        int **double_pointer = &pointer;
        if (**double_pointer != 42) return 16;
        **double_pointer = 7;
        if (value != 7) return 17;
    }

    {
        char bytes[4];
        bytes[0] = 'a';
        bytes[1] = 'b';
        bytes[2] = 'c';
        bytes[3] = 0;
        if (bytes[0] != 97) return 18;
        if (bytes[2] != 99) return 19;
    }

    return 0;
}
