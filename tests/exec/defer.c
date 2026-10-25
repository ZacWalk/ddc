/* N3199 'defer'. Built with -fdefer at both optimisation levels; the two runs
   are compared, which is what catches ordering differences. */

int printf(const char *format, ...);

int order[64];
int order_count = 0;

static void mark(int value) {
    if (order_count < 64) {
        order[order_count] = value;
        order_count += 1;
    }
}

static void reset(void) { order_count = 0; }

static void show(const char *label) {
    int index;
    printf("%s:", label);
    for (index = 0; index < order_count; index += 1) printf(" %d", order[index]);
    printf("\n");
}

/* Deferred statements run in reverse registration order. */
static void reverse_order(void) {
    defer mark(1);
    defer mark(2);
    defer mark(3);
}

/* An inner scope's defers run before the enclosing scope's. */
static void nested_scopes(void) {
    defer mark(1);
    {
        defer mark(2);
        {
            defer mark(3);
        }
        mark(90);
    }
    mark(91);
}

/* Every return path runs the defers that were registered before it. */
static int early_return(int which) {
    defer mark(10);
    if (which == 1) {
        defer mark(11);
        return 1;
    }
    defer mark(12);
    return 2;
}

/* break and continue run the loop body's defers. */
static void loop_break(void) {
    int index;
    for (index = 0; index < 5; index += 1) {
        defer mark(20 + index);
        if (index == 2) break;
    }
}

static void loop_continue(void) {
    int index;
    for (index = 0; index < 3; index += 1) {
        defer mark(30 + index);
        if (index == 1) continue;
        mark(index);
    }
}

/* A deferred statement reads its variables when it runs, not when it is
   registered, so this records 41, 42, 43 rather than 40, 41, 42. */
static void while_loop(void) {
    int index = 0;
    while (index < 3) {
        defer mark(40 + index);
        index += 1;
    }
}
static void switch_break(void) {
    int value = 2;
    switch (value) {
    case 2: {
        defer mark(50);
        mark(51);
        break;
    }
    default: mark(99); break;
    }
}

/* The returned value is evaluated before the deferred statements run. */
static int value_is_captured_first(void) {
    int value = 5;
    defer value = 99;
    return value;
}

static int pointer_target_is_not_captured(void) {
    int storage = 5;
    int *pointer = &storage;
    defer storage = 42;
    return *pointer;
}

/* A defer body may contain its own loop with its own break. */
static void loop_inside_defer(void) {
    defer {
        int index;
        for (index = 0; index < 4; index += 1) {
            if (index == 2) break;
            mark(60 + index);
        }
    }
    mark(59);
}

int main(void) {
    reset(); reverse_order(); show("reverse");
    reset(); nested_scopes(); show("nested");
    reset(); early_return(1); show("early1");
    reset(); early_return(0); show("early0");
    reset(); loop_break(); show("break");
    reset(); loop_continue(); show("continue");
    reset(); while_loop(); show("while");
    reset(); switch_break(); show("switch");
    reset(); loop_inside_defer(); show("innerloop");

    printf("captured %d\n", value_is_captured_first());
    printf("indirect %d\n", pointer_target_is_not_captured());

    if (value_is_captured_first() != 5) return 1;
    if (early_return(1) != 1) return 2;
    if (early_return(0) != 2) return 3;
    return 0;
}
