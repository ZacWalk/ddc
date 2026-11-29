/* What is particular to the DOS target: the INT builtins and the registers
   they leave in __cf, __bx, __cx and __dx, __seg, the memory-model and
   calling-convention keywords that are accepted and ignored, the predefined
   macros, and floating constants that fold to integers. */
#include "dostest.h"

#if !defined(__DOS__) || !defined(_M_I86) || !defined(__LIBDOS__) || !defined(__ddc__)
#error the DOS target's macros are missing
#endif
#if defined(_WIN32) || defined(_WIN64) || defined(__x86_64__)
#error a Windows macro is defined for DOS
#endif

#define FRACUNIT 65536L

static const long scaled = (long)(1.02 * FRACUNIT);
static volatile int four = 4;

static int __near __cdecl add_near(int _far* left, int __far* right)
{
	return *left + *right;
}

static __interrupt void _interrupt_ignored(void)
{
}

__attribute__((packed)) struct pair
{
	char tag;
	int value;
};

/* A function that keeps values in SI and DI across the INT calls, which must
   give them back. */
static int registers_survive(int seed)
{
	int a = seed + 1;
	int b = seed + 2;
	int c = seed + 3;
	int d = seed + 4;
	int e = seed + 5;
	__int21si(0x3000, 0, 0, 0, 0x5555);
	__int13si(0x0800, 0, 0, 0x80, 0x5555);
	__int13(0x0800, 0, 0, 0x80);
	__int10(0x0f00, 0, 0, 0);
	return a * 1 + b * 2 + c * 3 + d * 4 + e * 5;
}

int main(void)
{
	int version;
	int mode;
	int left = 40;
	int right = 2;
	long fraction = (long)(0.25 * FRACUNIT);

	version = __int21(0x3000, 0, 0, 0);
	CHECK((version & 0xff) >= 2);

	__int21(0x2a00, 0, 0, 0);
	CHECK(__cf == 0 && __cx >= 1980 && (__dx >> 8) >= 1 && (__dx >> 8) <= 12 && (__dx & 0xff) >= 1 &&
	      (__dx & 0xff) <= 31);

	/* A file that is not there sets the carry. */
	__int21(0x3d00, 0, 0, (int)"NOSUCH.$$$");
	CHECK(__cf != 0);

	__int21(0x6200, 0, 0, 0);
	CHECK(__bx == (int)__seg() && __seg() != 0);

	mode = __int10(0x0f00, 0, 0, 0);
	CHECK((mode >> 8 & 0xff) == 40 || (mode >> 8 & 0xff) == 80);

	CHECK(registers_survive(four) == 5 + 12 + 21 + 32 + 45);
	CHECK(add_near(&left, &right) == 42);
	_interrupt_ignored();
	CHECK(sizeof(struct pair) == 3);
	CHECK(scaled == 66846L && fraction == 16384L && (int)(2.5 * 4) == 10);
	return test_result();
}
