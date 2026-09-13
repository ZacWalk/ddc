/* Preprocessor: macros, conditionals, includes, stringify and paste. */

/* An include guard must make the second inclusion a no-op. */
#include "include/helper.h"
#include "include/helper.h"
/* A header whose last line is a #define must still be usable afterwards. */
#include "include/tail_define.h"

int printf(const char *format, ...);

int helper_double(int value) { return value * 2; }
int tail_helper(int value) { return value + 1; }

#define GREETING "hello"
#define LIMIT 10
#define SQUARE(x) ((x) * (x))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define CONCAT(a, b) a##b
#define STR(x) #x
#define XSTR(x) STR(x)
#define EMPTY
#define SUM3(a, b, c) ((a) + (b) + (c))
#define APPLY(f, v) f(v)

/* Self-reference must terminate rather than expand forever. */
#define SELF SELF_DONE
#define SELF_DONE 5
#define WRAP(x) SQUARE(x)

int CONCAT(my, var) = 42;
int CONCAT(counter, 1) = 7;

#define VERSION 3

int main(void) {
    int squared = SQUARE(3);
    int biggest = MAX(4, 7);
    int nested = WRAP(4);
    int summed = SUM3(1, 2, 3);
    int applied = APPLY(helper_double, 8);
    int self = SELF;
    int guarded = 0;
    int deep = 0;
    EMPTY

    if (squared != 9) return 1;
    if (biggest != 7) return 2;
    if (nested != 16) return 3;
    if (summed != 6) return 4;
    if (applied != 16) return 5;
    if (self != 5) return 6;
    if (myvar != 42 || counter1 != 7) return 7;
    if (HELPER_VALUE != 77) return 8;
    if (HELPER_ADD(2, 3) != 5) return 9;
    if (helper_double(5) != 10) return 10;
    if (TAIL_VALUE != 91) return 11;
    if (TAIL_ADD(2, 3) != 5) return 12;
    if (tail_helper(4) != 5) return 13;

#if VERSION == 1
    guarded = 10;
#elif VERSION == 2
    guarded = 20;
#elif VERSION == 3
    guarded = 30;
#else
    guarded = 40;
#endif
    if (guarded != 30) return 20;

#if VERSION > 1
#  if VERSION > 2
    deep = 2;
#  else
    deep = 1;
#  endif
#else
    deep = 0;
#endif
    if (deep != 2) return 21;

#ifdef GREETING
    if (0) return 30;
#else
    return 31;
#endif

#ifndef NOT_DEFINED_ANYWHERE
    if (0) return 32;
#else
    return 33;
#endif

#if defined(GREETING) && !defined(NOT_DEFINED_ANYWHERE)
    if (0) return 34;
#else
    return 35;
#endif

#if __STDC__ != 1
    return 40;
#endif
#if __STDC_VERSION__ < 201112L
    return 41;
#endif

    /* # stringifies the argument without expanding it; an extra level of
       indirection expands first. */
    if (STR(LIMIT)[0] != 'L') return 50;
    if (XSTR(LIMIT)[0] != '1') return 51;

    /* # reproduces what was written: the escape stays an escape, and an
       encoding prefix survives. */
    if (STR("a\nb")[2] != '\\') return 52;
    if (STR("a\nb")[3] != 'n') return 53;
    if (STR(u"hi")[0] != 'u' || STR(u"hi")[1] != '"') return 54;
    if (STR(u8'A')[0] != 'u' || STR(u8'A')[1] != '8') return 55;
    /* A literal that reaches # through another macro keeps its own spelling. */
    if (XSTR(GREETING)[0] != '"' || XSTR(GREETING)[1] != 'h') return 56;

#undef LIMIT
#ifdef LIMIT
    return 60;
#endif

    printf("%s %d %d %d\n", GREETING, squared, biggest, nested);
    printf("%d %d %d\n", summed, applied, self);
    printf("%s %s\n", STR(1 + 2), XSTR(VERSION));
    printf("%d %d %d\n", myvar, guarded, deep);
    return 0;
}
