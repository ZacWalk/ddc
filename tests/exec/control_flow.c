/* Control flow: loops, switch fallthrough, goto, break and continue. */
int classify(int value) {
    switch (value) {
    case 0:
        return 100;
    case 1:
    case 2:
        return 200;
    case 3: {
        int extra = value * 2;
        return 300 + extra;
    }
    default:
        return 900;
    }
}

int count_to(int limit) {
    int total = 0;
    int index = 0;
    for (;;) {
        if (index >= limit) break;
        index = index + 1;
        if (index % 3 == 0) continue;
        total = total + index;
    }
    return total;
}

int main(void) {
    int i;
    int total;

    if (classify(0) != 100) return 1;
    if (classify(1) != 200) return 2;
    if (classify(2) != 200) return 3;
    if (classify(3) != 306) return 4;
    if (classify(77) != 900) return 5;

    if (count_to(10) != 37) return 6;

    total = 0;
    i = 0;
    do {
        total = total + i;
        i = i + 1;
    } while (i < 5);
    if (total != 10) return 7;

    total = 0;
    i = 0;
loop:
    if (i < 4) {
        total = total + i * i;
        i = i + 1;
        goto loop;
    }
    if (total != 14) return 8;

    {
        /* Switch fallthrough accumulates through the cases. */
        int accumulator = 0;
        int selector = 1;
        switch (selector) {
        case 1:
            accumulator = accumulator + 1;
        case 2:
            accumulator = accumulator + 10;
            break;
        case 3:
            accumulator = accumulator + 100;
            break;
        }
        if (accumulator != 11) return 9;
    }

    {
        int outer;
        int inner;
        int found = 0;
        for (outer = 0; outer < 5; outer = outer + 1) {
            for (inner = 0; inner < 5; inner = inner + 1) {
                if (outer * inner == 6) {
                    found = outer * 10 + inner;
                    break;
                }
            }
            if (found != 0) break;
        }
        if (found != 23) return 10;
    }

    return 0;
}
