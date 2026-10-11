/* AVX2 and AVX-512 (F and BW) on integers. The program has to check the processor
   for them: see __cpuidex and _xgetbv. */
#ifndef _DDC_IMMINTRIN_H
#define _DDC_IMMINTRIN_H
#include <nmmintrin.h>

typedef __ddc_vector256 __m256i;
typedef __ddc_vector512 __m512i;

unsigned long long _xgetbv(unsigned int control);

__m256i _mm256_setzero_si256(void);
__m256i _mm256_load_si256(const __m256i* address);
__m256i _mm256_loadu_si256(const __m256i* address);
void _mm256_store_si256(__m256i* address, __m256i value);
void _mm256_storeu_si256(__m256i* address, __m256i value);
__m256i _mm256_add_epi8(__m256i a, __m256i b);
__m256i _mm256_add_epi16(__m256i a, __m256i b);
__m256i _mm256_add_epi32(__m256i a, __m256i b);
__m256i _mm256_add_epi64(__m256i a, __m256i b);
__m256i _mm256_sub_epi8(__m256i a, __m256i b);
__m256i _mm256_sub_epi16(__m256i a, __m256i b);
__m256i _mm256_sub_epi32(__m256i a, __m256i b);
__m256i _mm256_sub_epi64(__m256i a, __m256i b);
__m256i _mm256_mullo_epi16(__m256i a, __m256i b);
__m256i _mm256_mul_epu32(__m256i a, __m256i b);
__m256i _mm256_sad_epu8(__m256i a, __m256i b);
__m256i _mm256_min_epu8(__m256i a, __m256i b);
__m256i _mm256_max_epu8(__m256i a, __m256i b);
__m256i _mm256_min_epi16(__m256i a, __m256i b);
__m256i _mm256_max_epi16(__m256i a, __m256i b);
__m256i _mm256_unpacklo_epi8(__m256i a, __m256i b);
__m256i _mm256_unpacklo_epi16(__m256i a, __m256i b);
__m256i _mm256_unpacklo_epi32(__m256i a, __m256i b);
__m256i _mm256_unpacklo_epi64(__m256i a, __m256i b);
__m256i _mm256_unpackhi_epi8(__m256i a, __m256i b);
__m256i _mm256_unpackhi_epi16(__m256i a, __m256i b);
__m256i _mm256_unpackhi_epi32(__m256i a, __m256i b);
__m256i _mm256_unpackhi_epi64(__m256i a, __m256i b);
__m256i _mm256_mullo_epi32(__m256i a, __m256i b);
__m256i _mm256_min_epi32(__m256i a, __m256i b);
__m256i _mm256_max_epi32(__m256i a, __m256i b);
__m256i _mm256_min_epu32(__m256i a, __m256i b);
__m256i _mm256_max_epu32(__m256i a, __m256i b);
__m256i _mm256_shuffle_epi8(__m256i a, __m256i b);
__m256i _mm256_and_si256(__m256i a, __m256i b);
__m256i _mm256_andnot_si256(__m256i a, __m256i b);
__m256i _mm256_or_si256(__m256i a, __m256i b);
__m256i _mm256_xor_si256(__m256i a, __m256i b);
__m256i _mm256_cmpeq_epi8(__m256i a, __m256i b);
__m256i _mm256_cmpeq_epi16(__m256i a, __m256i b);
__m256i _mm256_cmpeq_epi32(__m256i a, __m256i b);
__m256i _mm256_cmpgt_epi8(__m256i a, __m256i b);
__m256i _mm256_cmpgt_epi16(__m256i a, __m256i b);
__m256i _mm256_cmpgt_epi32(__m256i a, __m256i b);
int _mm256_movemask_epi8(__m256i a);
__m256i _mm256_shuffle_epi32(__m256i a, int order);
__m256i _mm256_set1_epi32(int value);
__m256i _mm256_set1_epi64x(long long value);
__m512i _mm512_setzero_si512(void);
__m512i _mm512_load_si512(const void* address);
__m512i _mm512_loadu_si512(const void* address);
void _mm512_store_si512(void* address, __m512i value);
void _mm512_storeu_si512(void* address, __m512i value);
__m512i _mm512_add_epi8(__m512i a, __m512i b);
__m512i _mm512_add_epi16(__m512i a, __m512i b);
__m512i _mm512_add_epi32(__m512i a, __m512i b);
__m512i _mm512_add_epi64(__m512i a, __m512i b);
__m512i _mm512_sub_epi8(__m512i a, __m512i b);
__m512i _mm512_sub_epi16(__m512i a, __m512i b);
__m512i _mm512_sub_epi32(__m512i a, __m512i b);
__m512i _mm512_sub_epi64(__m512i a, __m512i b);
__m512i _mm512_mullo_epi16(__m512i a, __m512i b);
__m512i _mm512_mul_epu32(__m512i a, __m512i b);
__m512i _mm512_sad_epu8(__m512i a, __m512i b);
__m512i _mm512_min_epu8(__m512i a, __m512i b);
__m512i _mm512_max_epu8(__m512i a, __m512i b);
__m512i _mm512_min_epi16(__m512i a, __m512i b);
__m512i _mm512_max_epi16(__m512i a, __m512i b);
__m512i _mm512_unpacklo_epi8(__m512i a, __m512i b);
__m512i _mm512_unpacklo_epi16(__m512i a, __m512i b);
__m512i _mm512_unpacklo_epi32(__m512i a, __m512i b);
__m512i _mm512_unpacklo_epi64(__m512i a, __m512i b);
__m512i _mm512_unpackhi_epi8(__m512i a, __m512i b);
__m512i _mm512_unpackhi_epi16(__m512i a, __m512i b);
__m512i _mm512_unpackhi_epi32(__m512i a, __m512i b);
__m512i _mm512_unpackhi_epi64(__m512i a, __m512i b);
__m512i _mm512_mullo_epi32(__m512i a, __m512i b);
__m512i _mm512_min_epi32(__m512i a, __m512i b);
__m512i _mm512_max_epi32(__m512i a, __m512i b);
__m512i _mm512_min_epu32(__m512i a, __m512i b);
__m512i _mm512_max_epu32(__m512i a, __m512i b);
__m512i _mm512_shuffle_epi8(__m512i a, __m512i b);
__m512i _mm512_and_si512(__m512i a, __m512i b);
__m512i _mm512_andnot_si512(__m512i a, __m512i b);
__m512i _mm512_or_si512(__m512i a, __m512i b);
__m512i _mm512_xor_si512(__m512i a, __m512i b);
__m512i _mm512_shuffle_epi32(__m512i a, int order);
__m512i _mm512_set1_epi32(int value);
__m512i _mm512_set1_epi64(long long value);
__m256i _mm256_blendv_epi8(__m256i a, __m256i b, __m256i mask);
__m256i _mm256_permutevar8x32_epi32(__m256i a, __m256i indices);
__m512i _mm512_permutexvar_epi32(__m512i indices, __m512i a);
__m128i _mm256_extracti128_si256(__m256i a, int part);
__m256i _mm512_extracti64x4_epi64(__m512i a, int part);
__m128i _mm256_castsi256_si128(__m256i a);
__m256i _mm512_castsi512_si256(__m512i a);
__m128i _mm512_castsi512_si128(__m512i a);

static inline __m256i _mm256_set1_epi16(short value)
{
	return _mm256_set1_epi32((int)((unsigned short)value * 0x10001u));
}
static inline __m256i _mm256_set1_epi8(char value)
{
	return _mm256_set1_epi32((int)((unsigned char)value * 0x1010101u));
}
static inline long long _mm512_reduce_add_epi64(__m512i a)
{
	__m256i half = _mm256_add_epi64(_mm512_castsi512_si256(a), _mm512_extracti64x4_epi64(a, 1));
	__m128i quarter = _mm_add_epi64(_mm256_castsi256_si128(half), _mm256_extracti128_si256(half, 1));
	return _mm_cvtsi128_si64(_mm_add_epi64(quarter, _mm_unpackhi_epi64(quarter, quarter)));
}
#endif
