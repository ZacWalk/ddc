/* The compiler intrinsics ddc has: each is an instruction, not a call. */
#ifndef _DDC_INTRIN_H
#define _DDC_INTRIN_H
#include <immintrin.h>

void __cpuid(int registers[4], int leaf);
void __cpuidex(int registers[4], int leaf, int subleaf);
void _ReadWriteBarrier(void);

long _InterlockedExchange(long volatile* target, long value);
long _InterlockedExchangeAdd(long volatile* target, long value);
long _InterlockedCompareExchange(long volatile* target, long value, long expected);
long long _InterlockedExchange64(long long volatile* target, long long value);
long long _InterlockedExchangeAdd64(long long volatile* target, long long value);
long long _InterlockedCompareExchange64(long long volatile* target, long long value, long long expected);
void* _InterlockedExchangePointer(void* volatile* target, void* value);
void* _InterlockedCompareExchangePointer(void* volatile* target, void* value, void* expected);

static inline long _InterlockedIncrement(long volatile* target)
{
	return _InterlockedExchangeAdd(target, 1) + 1;
}
static inline long _InterlockedDecrement(long volatile* target)
{
	return _InterlockedExchangeAdd(target, -1) - 1;
}
static inline long long _InterlockedIncrement64(long long volatile* target)
{
	return _InterlockedExchangeAdd64(target, 1) + 1;
}
static inline long long _InterlockedDecrement64(long long volatile* target)
{
	return _InterlockedExchangeAdd64(target, -1) - 1;
}
#endif
