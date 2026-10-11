/* Every supported vector intrinsic of up to 256 bits, with twelve other vectors live across it, against what MSVC
   prints. A 512-bit intrinsic is compared with two 256-bit ones, on a processor that has AVX-512. */
#include <intrin.h>
#include <stdio.h>
#include <string.h>

static __m512i storage[8];
static unsigned char* bytes;

static void show(const char* name, const void* value, int size)
{
	const unsigned char* data = value;
	int index;
	printf("%s ", name);
	for (index = 0; index < size; index += 1) printf("%02x", data[index]);
	printf("\n");
}

/* A read of live values: they must survive the intrinsic and the call after it. */
#define LIVE(T, load) \
	T a = load(bytes + 34), b = load(bytes + 51), c = load(bytes + 68), l0 = load(bytes + 1), l1 = load(bytes + 2), \
	  l2 = load(bytes + 3), l3 = load(bytes + 5), l4 = load(bytes + 7), l5 = load(bytes + 11), l6 = load(bytes + 13), \
	  l7 = load(bytes + 17), l8 = load(bytes + 19), l9 = load(bytes + 23), l10 = load(bytes + 29), l11 = load(bytes + 31)
#define MIX(add) add(add(add(add(l0, l1), add(l2, l3)), add(add(l4, l5), add(l6, l7))), add(add(l8, l9), add(l10, l11)))

#define LOAD128(at) _mm_loadu_si128((const __m128i*)(at))
#define LOAD256(at) _mm256_loadu_si256((const __m256i*)(at))
#define LOAD512(at) _mm512_loadu_si512(at)

#define TEST(name, R, V, load, add, expression) \
	static void test_##name(void) \
	{ \
		LIVE(V, load); \
		R result = expression; \
		V rest; \
		show(#name, &result, sizeof(result)); \
		rest = add(add(MIX(add), a), add(b, c)); \
		if (memcmp(&rest, V##_rest, sizeof(rest)) != 0) printf("%s lost a live value\n", #name); \
	}

static unsigned char __m128i_rest[16];
static unsigned char __m256i_rest[32];

#define TEST128(name, R, expression) TEST(name, R, __m128i, LOAD128, _mm_add_epi8, expression)
#define TEST256(name, R, expression) TEST(name, R, __m256i, LOAD256, _mm256_add_epi8, expression)

TEST128(mm_setzero_si128, __m128i, _mm_setzero_si128())
TEST128(mm_load_si128, __m128i, _mm_load_si128((const __m128i*)(bytes + 64)))
TEST128(mm_loadu_si128, __m128i, _mm_loadu_si128((const __m128i*)(bytes + 64)))
TEST128(mm_add_epi8, __m128i, _mm_add_epi8(a, b))
TEST128(mm_add_epi16, __m128i, _mm_add_epi16(a, b))
TEST128(mm_add_epi32, __m128i, _mm_add_epi32(a, b))
TEST128(mm_add_epi64, __m128i, _mm_add_epi64(a, b))
TEST128(mm_sub_epi8, __m128i, _mm_sub_epi8(a, b))
TEST128(mm_sub_epi16, __m128i, _mm_sub_epi16(a, b))
TEST128(mm_sub_epi32, __m128i, _mm_sub_epi32(a, b))
TEST128(mm_sub_epi64, __m128i, _mm_sub_epi64(a, b))
TEST128(mm_mullo_epi16, __m128i, _mm_mullo_epi16(a, b))
TEST128(mm_mul_epu32, __m128i, _mm_mul_epu32(a, b))
TEST128(mm_sad_epu8, __m128i, _mm_sad_epu8(a, b))
TEST128(mm_min_epu8, __m128i, _mm_min_epu8(a, b))
TEST128(mm_max_epu8, __m128i, _mm_max_epu8(a, b))
TEST128(mm_min_epi16, __m128i, _mm_min_epi16(a, b))
TEST128(mm_max_epi16, __m128i, _mm_max_epi16(a, b))
TEST128(mm_unpacklo_epi8, __m128i, _mm_unpacklo_epi8(a, b))
TEST128(mm_unpacklo_epi16, __m128i, _mm_unpacklo_epi16(a, b))
TEST128(mm_unpacklo_epi32, __m128i, _mm_unpacklo_epi32(a, b))
TEST128(mm_unpacklo_epi64, __m128i, _mm_unpacklo_epi64(a, b))
TEST128(mm_unpackhi_epi8, __m128i, _mm_unpackhi_epi8(a, b))
TEST128(mm_unpackhi_epi16, __m128i, _mm_unpackhi_epi16(a, b))
TEST128(mm_unpackhi_epi32, __m128i, _mm_unpackhi_epi32(a, b))
TEST128(mm_unpackhi_epi64, __m128i, _mm_unpackhi_epi64(a, b))
TEST128(mm_mullo_epi32, __m128i, _mm_mullo_epi32(a, b))
TEST128(mm_min_epi32, __m128i, _mm_min_epi32(a, b))
TEST128(mm_max_epi32, __m128i, _mm_max_epi32(a, b))
TEST128(mm_min_epu32, __m128i, _mm_min_epu32(a, b))
TEST128(mm_max_epu32, __m128i, _mm_max_epu32(a, b))
TEST128(mm_shuffle_epi8, __m128i, _mm_shuffle_epi8(a, b))
TEST128(mm_and_si128, __m128i, _mm_and_si128(a, b))
TEST128(mm_andnot_si128, __m128i, _mm_andnot_si128(a, b))
TEST128(mm_or_si128, __m128i, _mm_or_si128(a, b))
TEST128(mm_xor_si128, __m128i, _mm_xor_si128(a, b))
TEST128(mm_cmpeq_epi8, __m128i, _mm_cmpeq_epi8(a, b))
TEST128(mm_cmpeq_epi16, __m128i, _mm_cmpeq_epi16(a, b))
TEST128(mm_cmpeq_epi32, __m128i, _mm_cmpeq_epi32(a, b))
TEST128(mm_cmpgt_epi8, __m128i, _mm_cmpgt_epi8(a, b))
TEST128(mm_cmpgt_epi16, __m128i, _mm_cmpgt_epi16(a, b))
TEST128(mm_cmpgt_epi32, __m128i, _mm_cmpgt_epi32(a, b))
TEST128(mm_movemask_epi8, int, _mm_movemask_epi8(a))
TEST128(mm_shuffle_epi32, __m128i, _mm_shuffle_epi32(a, 0x4e))
TEST128(mm_set1_epi32, __m128i, _mm_set1_epi32(*(const int*)(bytes + 9)))
TEST128(mm_set1_epi64x, __m128i, _mm_set1_epi64x(*(const long long*)(bytes + 9)))
TEST256(mm256_setzero_si256, __m256i, _mm256_setzero_si256())
TEST256(mm256_load_si256, __m256i, _mm256_load_si256((const __m256i*)(bytes + 64)))
TEST256(mm256_loadu_si256, __m256i, _mm256_loadu_si256((const __m256i*)(bytes + 64)))
TEST256(mm256_add_epi8, __m256i, _mm256_add_epi8(a, b))
TEST256(mm256_add_epi16, __m256i, _mm256_add_epi16(a, b))
TEST256(mm256_add_epi32, __m256i, _mm256_add_epi32(a, b))
TEST256(mm256_add_epi64, __m256i, _mm256_add_epi64(a, b))
TEST256(mm256_sub_epi8, __m256i, _mm256_sub_epi8(a, b))
TEST256(mm256_sub_epi16, __m256i, _mm256_sub_epi16(a, b))
TEST256(mm256_sub_epi32, __m256i, _mm256_sub_epi32(a, b))
TEST256(mm256_sub_epi64, __m256i, _mm256_sub_epi64(a, b))
TEST256(mm256_mullo_epi16, __m256i, _mm256_mullo_epi16(a, b))
TEST256(mm256_mul_epu32, __m256i, _mm256_mul_epu32(a, b))
TEST256(mm256_sad_epu8, __m256i, _mm256_sad_epu8(a, b))
TEST256(mm256_min_epu8, __m256i, _mm256_min_epu8(a, b))
TEST256(mm256_max_epu8, __m256i, _mm256_max_epu8(a, b))
TEST256(mm256_min_epi16, __m256i, _mm256_min_epi16(a, b))
TEST256(mm256_max_epi16, __m256i, _mm256_max_epi16(a, b))
TEST256(mm256_unpacklo_epi8, __m256i, _mm256_unpacklo_epi8(a, b))
TEST256(mm256_unpacklo_epi16, __m256i, _mm256_unpacklo_epi16(a, b))
TEST256(mm256_unpacklo_epi32, __m256i, _mm256_unpacklo_epi32(a, b))
TEST256(mm256_unpacklo_epi64, __m256i, _mm256_unpacklo_epi64(a, b))
TEST256(mm256_unpackhi_epi8, __m256i, _mm256_unpackhi_epi8(a, b))
TEST256(mm256_unpackhi_epi16, __m256i, _mm256_unpackhi_epi16(a, b))
TEST256(mm256_unpackhi_epi32, __m256i, _mm256_unpackhi_epi32(a, b))
TEST256(mm256_unpackhi_epi64, __m256i, _mm256_unpackhi_epi64(a, b))
TEST256(mm256_mullo_epi32, __m256i, _mm256_mullo_epi32(a, b))
TEST256(mm256_min_epi32, __m256i, _mm256_min_epi32(a, b))
TEST256(mm256_max_epi32, __m256i, _mm256_max_epi32(a, b))
TEST256(mm256_min_epu32, __m256i, _mm256_min_epu32(a, b))
TEST256(mm256_max_epu32, __m256i, _mm256_max_epu32(a, b))
TEST256(mm256_shuffle_epi8, __m256i, _mm256_shuffle_epi8(a, b))
TEST256(mm256_and_si256, __m256i, _mm256_and_si256(a, b))
TEST256(mm256_andnot_si256, __m256i, _mm256_andnot_si256(a, b))
TEST256(mm256_or_si256, __m256i, _mm256_or_si256(a, b))
TEST256(mm256_xor_si256, __m256i, _mm256_xor_si256(a, b))
TEST256(mm256_cmpeq_epi8, __m256i, _mm256_cmpeq_epi8(a, b))
TEST256(mm256_cmpeq_epi16, __m256i, _mm256_cmpeq_epi16(a, b))
TEST256(mm256_cmpeq_epi32, __m256i, _mm256_cmpeq_epi32(a, b))
TEST256(mm256_cmpgt_epi8, __m256i, _mm256_cmpgt_epi8(a, b))
TEST256(mm256_cmpgt_epi16, __m256i, _mm256_cmpgt_epi16(a, b))
TEST256(mm256_cmpgt_epi32, __m256i, _mm256_cmpgt_epi32(a, b))
TEST256(mm256_movemask_epi8, int, _mm256_movemask_epi8(a))
TEST256(mm256_shuffle_epi32, __m256i, _mm256_shuffle_epi32(a, 0x4e))
TEST256(mm256_set1_epi32, __m256i, _mm256_set1_epi32(*(const int*)(bytes + 9)))
TEST256(mm256_set1_epi64x, __m256i, _mm256_set1_epi64x(*(const long long*)(bytes + 9)))
TEST128(mm_cvtsi32_si128, __m128i, _mm_cvtsi32_si128(*(const int*)(bytes + 9)))
TEST128(mm_cvtsi64_si128, __m128i, _mm_cvtsi64_si128(*(const long long*)(bytes + 9)))
TEST128(mm_cvtsi128_si32, int, _mm_cvtsi128_si32(a))
TEST128(mm_cvtsi128_si64, long long, _mm_cvtsi128_si64(a))
TEST256(mm256_blendv_epi8, __m256i, _mm256_blendv_epi8(a, b, c))
TEST256(mm256_permutevar8x32_epi32, __m256i, _mm256_permutevar8x32_epi32(a, b))
TEST256(mm256_extracti128_si256, __m128i, _mm256_extracti128_si256(a, 1))
TEST256(mm256_castsi256_si128, __m128i, _mm256_castsi256_si128(a))

#define WIDE(name, expression, half) \
	static void wide_##name(void) \
	{ \
		LIVE(__m512i, LOAD512); \
		__m512i result = expression; \
		__m512i rest = _mm512_xor_si512(MIX(_mm512_add_epi8), MIX(_mm512_add_epi8)); \
		unsigned char expected[64]; \
		int part; \
		for (part = 0; part < 2; part += 1) \
		{ \
			__m256i x = LOAD256(bytes + 34 + part * 32), y = LOAD256(bytes + 51 + part * 32), z; \
			z = half; \
			memcpy(expected + part * 32, &z, 32); \
		} \
		(void)c; \
		if (memcmp(&result, expected, 64) != 0) printf("%s differs\n", #name); \
		result = _mm512_setzero_si512(); \
		if (memcmp(&rest, &result, 64) != 0) printf("%s lost a live value\n", #name); \
	}

WIDE(mm512_add_epi8, _mm512_add_epi8(a, b), _mm256_add_epi8(x, y))
WIDE(mm512_add_epi16, _mm512_add_epi16(a, b), _mm256_add_epi16(x, y))
WIDE(mm512_add_epi32, _mm512_add_epi32(a, b), _mm256_add_epi32(x, y))
WIDE(mm512_add_epi64, _mm512_add_epi64(a, b), _mm256_add_epi64(x, y))
WIDE(mm512_sub_epi8, _mm512_sub_epi8(a, b), _mm256_sub_epi8(x, y))
WIDE(mm512_sub_epi16, _mm512_sub_epi16(a, b), _mm256_sub_epi16(x, y))
WIDE(mm512_sub_epi32, _mm512_sub_epi32(a, b), _mm256_sub_epi32(x, y))
WIDE(mm512_sub_epi64, _mm512_sub_epi64(a, b), _mm256_sub_epi64(x, y))
WIDE(mm512_mullo_epi16, _mm512_mullo_epi16(a, b), _mm256_mullo_epi16(x, y))
WIDE(mm512_mul_epu32, _mm512_mul_epu32(a, b), _mm256_mul_epu32(x, y))
WIDE(mm512_sad_epu8, _mm512_sad_epu8(a, b), _mm256_sad_epu8(x, y))
WIDE(mm512_min_epu8, _mm512_min_epu8(a, b), _mm256_min_epu8(x, y))
WIDE(mm512_max_epu8, _mm512_max_epu8(a, b), _mm256_max_epu8(x, y))
WIDE(mm512_min_epi16, _mm512_min_epi16(a, b), _mm256_min_epi16(x, y))
WIDE(mm512_max_epi16, _mm512_max_epi16(a, b), _mm256_max_epi16(x, y))
WIDE(mm512_unpacklo_epi8, _mm512_unpacklo_epi8(a, b), _mm256_unpacklo_epi8(x, y))
WIDE(mm512_unpacklo_epi16, _mm512_unpacklo_epi16(a, b), _mm256_unpacklo_epi16(x, y))
WIDE(mm512_unpacklo_epi32, _mm512_unpacklo_epi32(a, b), _mm256_unpacklo_epi32(x, y))
WIDE(mm512_unpacklo_epi64, _mm512_unpacklo_epi64(a, b), _mm256_unpacklo_epi64(x, y))
WIDE(mm512_unpackhi_epi8, _mm512_unpackhi_epi8(a, b), _mm256_unpackhi_epi8(x, y))
WIDE(mm512_unpackhi_epi16, _mm512_unpackhi_epi16(a, b), _mm256_unpackhi_epi16(x, y))
WIDE(mm512_unpackhi_epi32, _mm512_unpackhi_epi32(a, b), _mm256_unpackhi_epi32(x, y))
WIDE(mm512_unpackhi_epi64, _mm512_unpackhi_epi64(a, b), _mm256_unpackhi_epi64(x, y))
WIDE(mm512_mullo_epi32, _mm512_mullo_epi32(a, b), _mm256_mullo_epi32(x, y))
WIDE(mm512_min_epi32, _mm512_min_epi32(a, b), _mm256_min_epi32(x, y))
WIDE(mm512_max_epi32, _mm512_max_epi32(a, b), _mm256_max_epi32(x, y))
WIDE(mm512_min_epu32, _mm512_min_epu32(a, b), _mm256_min_epu32(x, y))
WIDE(mm512_max_epu32, _mm512_max_epu32(a, b), _mm256_max_epu32(x, y))
WIDE(mm512_shuffle_epi8, _mm512_shuffle_epi8(a, b), _mm256_shuffle_epi8(x, y))
WIDE(mm512_and_si512, _mm512_and_si512(a, b), _mm256_and_si256(x, y))
WIDE(mm512_andnot_si512, _mm512_andnot_si512(a, b), _mm256_andnot_si256(x, y))
WIDE(mm512_or_si512, _mm512_or_si512(a, b), _mm256_or_si256(x, y))
WIDE(mm512_xor_si512, _mm512_xor_si512(a, b), _mm256_xor_si256(x, y))
WIDE(mm512_shuffle_epi32, _mm512_shuffle_epi32(a, 0x4e), _mm256_shuffle_epi32(x, 0x4e))
WIDE(mm512_set1_epi32, _mm512_set1_epi32(*(const int*)(bytes + 9)), ((void)x, (void)y, _mm256_set1_epi32(*(const int*)(bytes + 9))))
WIDE(mm512_set1_epi64, _mm512_set1_epi64(*(const long long*)(bytes + 9)), ((void)x, (void)y, _mm256_set1_epi64x(*(const long long*)(bytes + 9))))

static void wide_parts(void)
{
	__m512i a = LOAD512(bytes + 34), aligned = _mm512_load_si512(bytes + 64), permuted;
	__m256i high = _mm512_extracti64x4_epi64(a, 1), low = _mm512_castsi512_si256(a);
	__m128i lowest = _mm512_castsi512_si128(a);
	int lanes[16], expected[16], index;
	unsigned long long sum = 0;
	if (memcmp(&aligned, bytes + 64, 64) != 0) printf("mm512_load_si512 differs\n");
	if (memcmp(&high, bytes + 66, 32) != 0) printf("mm512_extracti64x4_epi64 differs\n");
	if (memcmp(&low, bytes + 34, 32) != 0) printf("mm512_castsi512_si256 differs\n");
	if (memcmp(&lowest, bytes + 34, 16) != 0) printf("mm512_castsi512_si128 differs\n");
	permuted = _mm512_permutexvar_epi32(LOAD512(bytes + 51), a);
	memcpy(lanes, &permuted, 64);
	for (index = 0; index < 16; index += 1)
	{
		int lane;
		memcpy(&lane, bytes + 51 + index * 4, 4);
		memcpy(&expected[index], bytes + 34 + (lane & 15) * 4, 4);
	}
	if (memcmp(lanes, expected, 64) != 0) printf("mm512_permutexvar_epi32 differs\n");
	for (index = 0; index < 8; index += 1)
	{
		unsigned long long part;
		memcpy(&part, bytes + 34 + index * 8, 8);
		sum += part;
	}
	if ((unsigned long long)_mm512_reduce_add_epi64(a) != sum) printf("mm512_reduce_add_epi64 differs\n");
}

static __m256i choose(__m256i first, __m256i second, int which)
{
	__m256i result;
	if (which) result = _mm256_min_epu32(first, second);
	else result = _mm256_max_epu32(first, second);
	return result;
}

static __m256i stored;

static void test_values_across_calls(void)
{
	__m256i first = choose(LOAD256(bytes + 34), LOAD256(bytes + 51), 1);
	__m256i second = choose(LOAD256(bytes + 34), LOAD256(bytes + 51), 0);
	int index;
	show("smaller", &first, 32);
	show("larger", &second, 32);
	for (index = 0; index < 3; index += 1)
	{
		first = _mm256_add_epi32(first, second);
		if (index == 1) printf("between\n");
	}
	stored = first;
	show("stored", &stored, 32);
	printf("alignment %d %d\n", (int)((unsigned long long)&stored % 32), (int)((unsigned long long)storage % 64));
}

static void test_scalars(void)
{
	long value = 5;
	long long value64 = 1ll << 40;
	void* pointer = &value;
	void* old;
	printf("crc32 %x %x %llx\n", _mm_crc32_u8(1, 200), _mm_crc32_u32(1, 0x12345678),
	       _mm_crc32_u64(1, 0x123456789abcdefll));
	printf("compare exchange %d", (int)_InterlockedCompareExchange(&value, 9, 5));
	printf(" %d", (int)_InterlockedCompareExchange(&value, 1, 5));
	printf(" %d\n", (int)value);
	printf("exchange add %d", (int)_InterlockedExchangeAdd(&value, 3));
	printf(" %d\n", (int)value);
	printf("increment %d", (int)_InterlockedIncrement(&value));
	printf(" decrement %d", (int)_InterlockedDecrement(&value));
	printf(" exchange %d", (int)_InterlockedExchange(&value, -4));
	printf(" %d\n", (int)value);
	printf("64-bit %lld", _InterlockedExchangeAdd64(&value64, 7));
	printf(" %lld", _InterlockedIncrement64(&value64));
	printf(" %lld", _InterlockedDecrement64(&value64));
	printf(" %lld", _InterlockedCompareExchange64(&value64, 3, (1ll << 40) + 7));
	printf(" %lld", _InterlockedExchange64(&value64, -1));
	printf(" %lld\n", value64);
	old = _InterlockedExchangePointer(&pointer, &value64);
	printf("pointer %d", old == &value && pointer == &value64);
	old = _InterlockedCompareExchangePointer(&pointer, NULL, &value64);
	printf(" %d\n", old == &value64 && pointer == NULL);
	_ReadWriteBarrier();
}

int main(void)
{
	int registers[4];
	int avx512;
	int index;
	bytes = (unsigned char*)storage;
	for (index = 0; index < 512; index += 1) bytes[index] = (unsigned char)(index * 73 + (index >> 3) * 5 + 11);
	for (index = 0; index < 32; index += 1)
	{
		static const int offsets[15] = {34, 51, 68, 1, 2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31};
		int which;
		for (which = 0; which < 15; which += 1) __m256i_rest[index] += bytes[index + offsets[which]];
		if (index < 16) __m128i_rest[index] = __m256i_rest[index];
	}
	test_scalars();
	__cpuid(registers, 1);
	if ((registers[2] >> 27 & 1) == 0 || (_xgetbv(0) & 6) != 6) return 0;
	__cpuidex(registers, 7, 0);
	if ((registers[1] >> 5 & 1) == 0) return 0;
	avx512 = (registers[1] >> 16 & 1) && (registers[1] >> 30 & 1) && (_xgetbv(0) & 0xe6) == 0xe6;
	test_mm_setzero_si128();
	test_mm_load_si128();
	test_mm_loadu_si128();
	test_mm_add_epi8();
	test_mm_add_epi16();
	test_mm_add_epi32();
	test_mm_add_epi64();
	test_mm_sub_epi8();
	test_mm_sub_epi16();
	test_mm_sub_epi32();
	test_mm_sub_epi64();
	test_mm_mullo_epi16();
	test_mm_mul_epu32();
	test_mm_sad_epu8();
	test_mm_min_epu8();
	test_mm_max_epu8();
	test_mm_min_epi16();
	test_mm_max_epi16();
	test_mm_unpacklo_epi8();
	test_mm_unpacklo_epi16();
	test_mm_unpacklo_epi32();
	test_mm_unpacklo_epi64();
	test_mm_unpackhi_epi8();
	test_mm_unpackhi_epi16();
	test_mm_unpackhi_epi32();
	test_mm_unpackhi_epi64();
	test_mm_mullo_epi32();
	test_mm_min_epi32();
	test_mm_max_epi32();
	test_mm_min_epu32();
	test_mm_max_epu32();
	test_mm_shuffle_epi8();
	test_mm_and_si128();
	test_mm_andnot_si128();
	test_mm_or_si128();
	test_mm_xor_si128();
	test_mm_cmpeq_epi8();
	test_mm_cmpeq_epi16();
	test_mm_cmpeq_epi32();
	test_mm_cmpgt_epi8();
	test_mm_cmpgt_epi16();
	test_mm_cmpgt_epi32();
	test_mm_movemask_epi8();
	test_mm_shuffle_epi32();
	test_mm_set1_epi32();
	test_mm_set1_epi64x();
	test_mm256_setzero_si256();
	test_mm256_load_si256();
	test_mm256_loadu_si256();
	test_mm256_add_epi8();
	test_mm256_add_epi16();
	test_mm256_add_epi32();
	test_mm256_add_epi64();
	test_mm256_sub_epi8();
	test_mm256_sub_epi16();
	test_mm256_sub_epi32();
	test_mm256_sub_epi64();
	test_mm256_mullo_epi16();
	test_mm256_mul_epu32();
	test_mm256_sad_epu8();
	test_mm256_min_epu8();
	test_mm256_max_epu8();
	test_mm256_min_epi16();
	test_mm256_max_epi16();
	test_mm256_unpacklo_epi8();
	test_mm256_unpacklo_epi16();
	test_mm256_unpacklo_epi32();
	test_mm256_unpacklo_epi64();
	test_mm256_unpackhi_epi8();
	test_mm256_unpackhi_epi16();
	test_mm256_unpackhi_epi32();
	test_mm256_unpackhi_epi64();
	test_mm256_mullo_epi32();
	test_mm256_min_epi32();
	test_mm256_max_epi32();
	test_mm256_min_epu32();
	test_mm256_max_epu32();
	test_mm256_shuffle_epi8();
	test_mm256_and_si256();
	test_mm256_andnot_si256();
	test_mm256_or_si256();
	test_mm256_xor_si256();
	test_mm256_cmpeq_epi8();
	test_mm256_cmpeq_epi16();
	test_mm256_cmpeq_epi32();
	test_mm256_cmpgt_epi8();
	test_mm256_cmpgt_epi16();
	test_mm256_cmpgt_epi32();
	test_mm256_movemask_epi8();
	test_mm256_shuffle_epi32();
	test_mm256_set1_epi32();
	test_mm256_set1_epi64x();
	test_mm_cvtsi32_si128();
	test_mm_cvtsi64_si128();
	test_mm_cvtsi128_si32();
	test_mm_cvtsi128_si64();
	test_mm256_blendv_epi8();
	test_mm256_permutevar8x32_epi32();
	test_mm256_extracti128_si256();
	test_mm256_castsi256_si128();
	test_values_across_calls();
	if (avx512)
	{
		wide_mm512_add_epi8();
		wide_mm512_add_epi16();
		wide_mm512_add_epi32();
		wide_mm512_add_epi64();
		wide_mm512_sub_epi8();
		wide_mm512_sub_epi16();
		wide_mm512_sub_epi32();
		wide_mm512_sub_epi64();
		wide_mm512_mullo_epi16();
		wide_mm512_mul_epu32();
		wide_mm512_sad_epu8();
		wide_mm512_min_epu8();
		wide_mm512_max_epu8();
		wide_mm512_min_epi16();
		wide_mm512_max_epi16();
		wide_mm512_unpacklo_epi8();
		wide_mm512_unpacklo_epi16();
		wide_mm512_unpacklo_epi32();
		wide_mm512_unpacklo_epi64();
		wide_mm512_unpackhi_epi8();
		wide_mm512_unpackhi_epi16();
		wide_mm512_unpackhi_epi32();
		wide_mm512_unpackhi_epi64();
		wide_mm512_mullo_epi32();
		wide_mm512_min_epi32();
		wide_mm512_max_epi32();
		wide_mm512_min_epu32();
		wide_mm512_max_epu32();
		wide_mm512_shuffle_epi8();
		wide_mm512_and_si512();
		wide_mm512_andnot_si512();
		wide_mm512_or_si512();
		wide_mm512_xor_si512();
		wide_mm512_shuffle_epi32();
		wide_mm512_set1_epi32();
		wide_mm512_set1_epi64();
		wide_parts();
	}
	return 0;
}
