/* N3199 lexical jump constraints are checked by the unit tests. These cases
   exercise the accepted control-flow edges at both optimisation levels. */
static int events[128];
static int event_count;

static void mark(int value) {
    if (event_count < 128) events[event_count++] = value;
}

static int expect(const int *values, int count) {
    int index;
    if (event_count != count) return 0;
    for (index = 0; index < count; index++) {
        if (events[index] != values[index]) return 0;
    }
    event_count = 0;
    return 1;
}

static void forward_out(void) {
    defer mark(1);
    {
        defer mark(2);
        {
            defer mark(3);
            goto done;
        }
    }
done:
    mark(4);
}

static void sibling_scopes(void) {
    defer mark(9);
    {
        defer mark(1);
        goto sibling;
    }
    {
sibling:
        defer mark(2);
    }
}

static void skipped_scope(void) {
    defer mark(1);
    goto done;
    {
        defer mark(99);
    }
done:
    mark(2);
}

static void entered_scope(void) {
    int count = 0;
    goto enter;
    {
        {
enter:
            defer mark(1);
            count++;
            {
                defer mark(2);
                goto outside;
            }
        }
    }
outside:
    if (count < 2) goto enter;
}

static int backward_to_early_return(void) {
    int again = 0;
top:
    if (again) return 7;
    defer mark(1);
    again = 1;
    goto top;
}

static void repeated_registration(void) {
    int count = 0;
top:
    defer mark(1);
    defer mark(2);
    count++;
    if (count < 3) goto top;
}

static void repeated_later_registration(void) {
    int count = 0;
    defer mark(1);
top:
    defer mark(2);
    count++;
    if (count < 3) goto top;
}

static void not_registered(void) {
    defer mark(1);
    return;
    defer mark(99);
}

static void replayed_labels(int path) {
    defer mark(9);
    defer {
        int count = 0;
        goto test;
again:
        count++;
        mark(10 + count);
test:
        if (count < 2) goto again;
        {
            defer mark(3);
            goto done;
        }
done:
        mark(4);
    }
    if (path == 0) return;
    if (path == 1) return;
}

static void nested_deferred_labels(int path) {
    defer {
        defer {
            goto inner;
            mark(99);
inner:
            mark(3);
        }
        goto outer;
        mark(99);
outer:
        mark(2);
    }
    if (path) return;
}

static void nested_control(void) {
    int index;
    defer mark(9);
    for (index = 0; index < 3; index++) {
        defer {
            int inner;
            for (inner = 0; inner < 3; inner++) {
                if (inner == 0) continue;
                mark(10 + index);
                break;
            }
        }
        if (index == 0) continue;
        if (index == 1) break;
        mark(99);
    }
    for (index = 0; index < 3; index++) {
        defer mark(20 + index);
        goto done;
    }
done:
    mark(3);
}

static void implicit_secondary_scopes(void) {
    int count;
    if (1) defer mark(1);
    mark(2);
    if (0) defer mark(99);
    else defer mark(3);
    for (count = 0; count < 2; count++) defer mark(4 + count);
    count = 0;
    while (count++ < 2) defer mark(5 + count);
    count = 0;
    do defer mark(8 + count); while (++count < 2);
    defer defer mark(11);
    mark(10);
}

static int nested_defer_example(void) {
    int result = 0;
    {
        defer {
            defer result *= 4;
            result *= 2;
            defer result += 3;
        }
        defer result += 1;
    }
    return result;
}

static void switch_and_labels(int path) {
    switch (path) {
    case 0: {
        defer mark(1);
        goto outside;
    }
    default: {
        defer mark(2);
        break;
    }
    }
outside:
    switch (1) {
    case 1:
        defer mark(3);
        break;
    }
}

static void switch_inside_defer(int path) {
    defer {
        switch (path) {
        case 0:
            goto outside;
        default:
            mark(1);
            break;
        }
outside:
        switch (1) {
        case 1:
            defer mark(2);
            break;
        }
    }
    if (path) return;
}

static void switch_to_nested_scope(void) {
    switch (1) {
        if (0) {
        case 1:
            defer mark(1);
            goto done;
        }
    }
done:
    mark(2);
}

static void backward_to_break(void) {
    int count = 0;
    while (1) {
top:
        if (count) break;
        defer mark(1);
        count++;
        goto top;
    }
    mark(2);
}

static void backward_to_continue(void) {
    int count;
    for (count = 0; count < 2; count++) {
        int registered = 0;
top:
        if (registered) continue;
        defer mark(1 + count);
        registered = 1;
        goto top;
    }
}

static void backward_to_scope_exit(void) {
    int registered = 0;
    {
top:
        if (registered) goto done;
        defer mark(1);
        registered = 1;
        goto top;
    }
done:
    mark(2);
}

static int captured_before_cleanup(void) {
    int result = 7;
    defer {
        goto change;
change:
        result = 99;
        mark(result);
    }
    return result;
}

int main(void) {
    int forward[] = {3, 2, 4, 1};
    int siblings[] = {1, 2, 9};
    int skipped[] = {2, 1};
    int entered[] = {2, 1, 2, 1};
    int one[] = {1};
    int reverse[] = {2, 1};
    int replay[] = {11, 12, 3, 4, 9};
    int nested[] = {2, 3};
    int controls[] = {10, 11, 20, 3, 9};
    int implicit[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
    int switch_zero[] = {1, 3};
    int switch_other[] = {2, 3};
    int two[] = {2};
    int one_two[] = {1, 2};
    int ninety_nine[] = {99};
    int path;

    forward_out();
    if (!expect(forward, 4)) return 1;
    sibling_scopes();
    if (!expect(siblings, 3)) return 2;
    skipped_scope();
    if (!expect(skipped, 2)) return 3;
    entered_scope();
    if (!expect(entered, 4)) return 4;
    if (backward_to_early_return() != 7 || !expect(one, 1)) return 5;
    repeated_registration();
    if (!expect(reverse, 2)) return 6;
    repeated_later_registration();
    if (!expect(reverse, 2)) return 7;
    not_registered();
    if (!expect(one, 1)) return 8;
    for (path = 0; path < 3; path++) {
        replayed_labels(path);
        if (!expect(replay, 5)) return 9;
    }
    for (path = 0; path < 2; path++) {
        nested_deferred_labels(path);
        if (!expect(nested, 2)) return 10;
    }
    nested_control();
    if (!expect(controls, 5)) return 11;
    implicit_secondary_scopes();
    if (!expect(implicit, 11)) return 12;
    if (nested_defer_example() != 20) return 13;
    switch_and_labels(0);
    if (!expect(switch_zero, 2)) return 14;
    switch_and_labels(1);
    if (!expect(switch_other, 2)) return 15;
    switch_inside_defer(0);
    if (!expect(two, 1)) return 16;
    switch_inside_defer(1);
    if (!expect(one_two, 2)) return 17;
    switch_to_nested_scope();
    if (!expect(one_two, 2)) return 18;
    backward_to_break();
    if (!expect(one_two, 2)) return 19;
    if (captured_before_cleanup() != 7 || !expect(ninety_nine, 1)) return 20;
    backward_to_continue();
    if (!expect(one_two, 2)) return 21;
    backward_to_scope_exit();
    if (!expect(one_two, 2)) return 22;
    return 0;
}
