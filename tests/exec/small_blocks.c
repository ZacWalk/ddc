#include <stdio.h>
#include <string.h>

/* Structures of every small size, copied and cleared, with the bytes on each
   side watched; and memcpy and memset calls that become the same moves. */

#define SIZED(n)                                                                   \
	typedef struct                                                                 \
	{                                                                              \
		unsigned char bytes[n];                                                    \
	} S##n;                                                                        \
	typedef struct                                                                 \
	{                                                                              \
		unsigned char before[8];                                                   \
		S##n value;                                                                \
		unsigned char after[8];                                                    \
	} Guarded##n;                                                                  \
	static void copy##n(S##n* to, const S##n* from)                                \
	{                                                                              \
		*to = *from;                                                               \
	}                                                                              \
	static int test##n(int seed)                                                   \
	{                                                                              \
		Guarded##n a, b;                                                           \
		S##n cleared = {0};                                                        \
		unsigned char target[n + 2];                                               \
		int bad = 0;                                                               \
		int i;                                                                     \
		for (i = 0; i < (int)sizeof a; i += 1) ((unsigned char*)&a)[i] = (unsigned char)(seed + i * 7); \
		for (i = 0; i < (int)sizeof b; i += 1) ((unsigned char*)&b)[i] = 0xa5;     \
		for (i = 0; i < n + 2; i += 1) target[i] = 0x5a;                           \
		copy##n(&b.value, &a.value);                                               \
		copy##n(&b.value, &b.value);                                               \
		for (i = 0; i < 8; i += 1) bad += b.before[i] != 0xa5 || b.after[i] != 0xa5; \
		for (i = 0; i < n; i += 1) bad += b.value.bytes[i] != (unsigned char)(seed + (i + 8) * 7); \
		for (i = 0; i < n; i += 1) bad += cleared.bytes[i] != 0;                   \
		bad += memcpy(target + 1, a.value.bytes, n) != target + 1;                 \
		for (i = 0; i < n; i += 1) bad += target[i + 1] != a.value.bytes[i];       \
		bad += target[0] != 0x5a || target[n + 1] != 0x5a;                         \
		bad += memset(target + 1, 0, n) != target + 1;                             \
		for (i = 0; i < n; i += 1) bad += target[i + 1] != 0;                      \
		bad += target[0] != 0x5a || target[n + 1] != 0x5a;                         \
		memset(target + 1, 3, n);                                                  \
		for (i = 0; i < n; i += 1) bad += target[i + 1] != 3;                      \
		return bad;                                                                \
	}

SIZED(1) SIZED(2) SIZED(3) SIZED(4) SIZED(5) SIZED(6) SIZED(7) SIZED(8) SIZED(9) SIZED(11) SIZED(12)
SIZED(15) SIZED(16) SIZED(17) SIZED(20) SIZED(23) SIZED(24) SIZED(25) SIZED(31) SIZED(32) SIZED(33)
SIZED(63) SIZED(100) SIZED(127) SIZED(128) SIZED(129) SIZED(200)

typedef struct
{
	long long a, b, c;
} Triple;

/* Enough values live across the copies that their addresses are spilled. */
static long long pressure(Triple* t, const Triple* u, long long a, long long b)
{
	long long c = a * 3, d = b * 5, e = a ^ b, f = a + b, g = a - b, h = c * d, i = e + f, j = g * h, k = i ^ j;
	Triple* p = t + (a & 1);
	const Triple* q = u + (b & 1);
	long long l = c - k, m = d + l, n = e * m;
	*p = *q;
	memset(t + 2, 0, sizeof *t);
	*p = *(q + 1);
	return a + b * 2 + c * 3 + d * 5 + e * 7 + f * 11 + g * 13 + h + i + j + k + l + m + n + p->a + q->b + t[2].c;
}

int main(void)
{
	int bad = 0;
	int seed;
	Triple t[4];
	Triple u[4];
	int i;
	for (seed = 0; seed < 5; seed += 1)
	{
#define RUN(n)                                         \
	if (test##n(seed))                                 \
	{                                                  \
		printf("size %d is wrong, seed %d\n", n, seed); \
		bad += 1;                                      \
	}
		RUN(1) RUN(2) RUN(3) RUN(4) RUN(5) RUN(6) RUN(7) RUN(8) RUN(9) RUN(11) RUN(12) RUN(15) RUN(16)
		RUN(17) RUN(20) RUN(23) RUN(24) RUN(25) RUN(31) RUN(32) RUN(33) RUN(63) RUN(100) RUN(127)
		RUN(128) RUN(129) RUN(200)
	}
	printf("bad %d\n", bad);
	for (i = 0; i < 4; i += 1)
	{
		t[i].a = t[i].b = t[i].c = -i;
		u[i].a = i * 10 + 1;
		u[i].b = i * 10 + 2;
		u[i].c = i * 10 + 3;
	}
	printf("%lld\n", pressure(t, u, 5, 8));
	for (i = 0; i < 4; i += 1) printf("%lld %lld %lld\n", t[i].a, t[i].b, t[i].c);
	return 0;
}
