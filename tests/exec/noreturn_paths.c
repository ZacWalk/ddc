[[noreturn]] void exit(int code);
void exit(int code);

static int state;

[[noreturn]] static int fatal(void) {
    exit(90);
}

_Noreturn static void fatal_void(void) {
    exit(91);
}

static int ordinary(void) {
    return 17;
}

static int conditional(int value) {
    return value ? fatal() : 17;
}

static int other_conditional(int value) {
    return value ? 17 : fatal();
}

static int logical_and(int value) {
    return value && fatal();
}

static int logical_or(int value) {
    return value || fatal();
}

static int nested_expression(int value) {
    return 3 * (value ? fatal() : 7) + 2;
}

static int increment(int value) {
    return value + 1;
}

static int call_argument(int value) {
    return increment(value ? fatal() : 16);
}

static int reachable_label(int value) {
    if (value) goto done;
    fatal();
done:
    return 17;
}

static void void_alternative(int value) {
    value ? fatal_void() : (void)(state = 17);
}

static int pointer_semantics(int value) {
    int (*pointer)(void) = fatal;
    if (value) pointer = ordinary;
    return pointer();
}

static int typeof_semantics(void) {
    typeof(fatal) *pointer = ordinary;
    return pointer();
}

static int deferred_alternative(int value) {
    defer state += 3;
    if (value) fatal_void();
    return 17;
}

[[noreturn]] static int finish(void) {
    exit(state == 123 ? 0 : 92);
}

static void cleanup(void) {
    exit(93);
}

int main(void) {
    defer cleanup();
    if (conditional(0) != 17) exit(1);
    if (other_conditional(1) != 17) exit(2);
    if (logical_and(0) != 0) exit(3);
    if (logical_or(1) != 1) exit(4);
    if (nested_expression(0) != 23) exit(5);
    if (call_argument(0) != 17) exit(6);
    if (reachable_label(1) != 17) exit(7);
    void_alternative(0);
    if (state != 17) exit(8);
    if (pointer_semantics(1) != 17) exit(9);
    if (typeof_semantics() != 17) exit(10);
    if (sizeof(fatal()) != sizeof(int)) exit(11);
    if (deferred_alternative(0) != 17 || state != 20) exit(12);
    state = 123;
    return finish() * 0;
}
