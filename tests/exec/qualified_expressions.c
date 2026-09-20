#ifdef __DOS__
#include "dostest.h"
#endif

static int value;
static int* pointer = &value;
static void* opaque = &value;
static const int* read_only = &value;
static int array[2];

static_assert(_Generic(1 ? pointer : opaque, void*: 1, default: 0));
static_assert(_Generic(1 ? opaque : pointer, void*: 1, default: 0));
static_assert(_Generic(1 ? opaque : read_only, const void*: 1, default: 0));
static_assert(_Generic(1 ? pointer : read_only, const int*: 1, default: 0));
static_assert(_Generic(1 ? (void*)(1 - 1) : pointer, int*: 1, default: 0));
static_assert(_Generic(1 ? pointer : nullptr, int*: 1, default: 0));
static_assert(_Generic(1 ? 0 : pointer, int*: 1, default: 0));
static_assert(_Generic(1 ? &array : opaque, void*: 1, default: 0));

static volatile int signed_input = -8;
static volatile unsigned unsigned_input = ~0u;
static volatile unsigned count = 2;

int main(void)
{
	int s = signed_input;
	unsigned u = unsigned_input;
	short narrow = (short)s;
	s >>= count;
	u >>= count;
	narrow >>= count;
#ifdef __DOS__
	CHECK(s == -2);
	CHECK(u == (~0u / 4));
	CHECK(narrow == -2);
	return test_result();
#else
	return s != -2 || u != (~0u / 4) || narrow != -2;
#endif
}
