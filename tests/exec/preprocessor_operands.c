/* What a preprocessing token may be before it is C, and operands of # and ##. */

int printf(const char *format, ...);
int strcmp(const char *left, const char *right);

#if 0
@ ` $ '\q' "\xzz" don't L'ab'
#endif
#define UNUSED @ '\q'

#define STR(...) #__VA_ARGS__
#define WIDE(x) L ## #x
#define KEYWORDS(int, if) int + if
#define CALL(f, ...) f(__VA_ARGS__ __VA_OPT__(,) 1)
#define JOIN(x, ...) x ## __VA_OPT__(a ## b)
#define LEFT(x, ...) __VA_OPT__(q) ## x
#define TEXT(...) #__VA_OPT__(<__VA_ARGS__>)
#define COUNT(...) (0 __VA_OPT__(+ sizeof(STR(__VA_ARGS__))))
#define NOTHING
#define HEADER "include/helper.h"
#include HEADER

#define FIRST(a, ...) a
#define SECOND(a, b, ...) b
#define NESTED(f, ...) __VA_OPT__(FIRST(__VA_ARGS__) + SECOND(__VA_ARGS__))

/* Only what is used needs a definition when linking. */
int never_defined(int value);
extern int never_defined_object;
struct opaque;
extern struct opaque never_complete;

static int sum(int a, int b) { return a + b; }

static const float largest = 3.402823466e+38F;

int main(void)
{
	int xab = 11;
	int qx = 12;
	int x = 13;
	const unsigned short *wide = WIDE(hi);

	if (strcmp(STR(@ ` $a), "@ ` $a") != 0) return 1;
	if (wide[0] != 'h' || wide[1] != 'i' || wide[2] != 0) return 2;
	if (KEYWORDS(3, 4) != 7) return 3;
	if (CALL(sum, 5) != 6) return 4;
	if (JOIN(x, 1) != 11 || JOIN(x) != 13) return 5;
	if (LEFT(x, 1) != 12 || LEFT(x) != 13) return 6;
	if (strcmp(TEXT(a b), "<a b>") != 0 || strcmp(TEXT(), "") != 0) return 7;
	if (COUNT() != 0 || COUNT(NOTHING) != 0 || COUNT(ab) != 3) return 8;
	if (HELPER_VALUE != 77) return 9;
	if (NESTED(0, 20, 22) != 42) return 10;
	if (!(largest > 3.4e38F)) return 11;
	return 0;
}
