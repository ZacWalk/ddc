/* What a program relies on in the supplied headers that the compiler cannot check for them: structures laid out as
   the Windows SDK lays them out, #pragma pack, setjmp, and dbghelp.h linking its own library. */
#include <windows.h>
#include <dbghelp.h>
#include <setjmp.h>
#include <stddef.h>
#include <stdio.h>

_Static_assert(sizeof(CONTEXT) == 1232 && offsetof(CONTEXT, Rip) == 248, "CONTEXT");
_Static_assert(sizeof(EXCEPTION_RECORD) == 152, "EXCEPTION_RECORD");
_Static_assert(sizeof(STACKFRAME64) == 264, "STACKFRAME64");
_Static_assert(sizeof(MINIDUMP_EXCEPTION_INFORMATION) == 16, "packed to 4 bytes");
_Static_assert(offsetof(MINIDUMP_EXCEPTION_INFORMATION, ExceptionPointers) == 4, "packed to 4 bytes");
_Static_assert(sizeof(jmp_buf) == 256, "jmp_buf");

#pragma pack(push, 1)
typedef struct
{
	char tag;
	int value;
	double real;
} Packed;
#pragma pack(pop)
typedef struct
{
	char tag;
	int value;
	double real;
} Natural;
_Static_assert(sizeof(Packed) == 13 && offsetof(Packed, real) == 5, "pack(1)");
_Static_assert(sizeof(Natural) == 16, "pack(pop)");

static jmp_buf environment;

static void leave(int depth)
{
	if (depth == 0) longjmp(environment, 7);
	leave(depth - 1);
}

static int jumps(void)
{
	volatile int visits = 0;
	int value = setjmp(environment);
	visits += 1;
	if (value == 0) leave(3);
	return value * 10 + visits;
}

int main(void)
{
	Packed packed = {1, -2, 2.5};
	LARGE_INTEGER frequency;
	DWORD options = SymSetOptions(SYMOPT_UNDNAME);
	if (SymGetOptions() != SYMOPT_UNDNAME) return 1;
	SymSetOptions(options);
	if (jumps() != 72) return 2;
	if (packed.tag != 1 || packed.value != -2 || packed.real != 2.5) return 3;
	if (!QueryPerformanceFrequency(&frequency) || frequency.QuadPart <= 0) return 4;
	return 0;
}
