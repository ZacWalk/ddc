/* SSE2 on integers. ddc emits each of these as an instruction; the ones that are
   missing, and vectors of float and double, are not supported. */
#ifndef _DDC_EMMINTRIN_H
#define _DDC_EMMINTRIN_H
typedef __ddc_vector128 __m128i;

#define _MM_SHUFFLE(d, c, b, a) (((d) << 6) | ((c) << 4) | ((b) << 2) | (a))

__m128i _mm_setzero_si128(void);
__m128i _mm_load_si128(const __m128i* address);
__m128i _mm_loadu_si128(const __m128i* address);
void _mm_store_si128(__m128i* address, __m128i value);
void _mm_storeu_si128(__m128i* address, __m128i value);
__m128i _mm_add_epi8(__m128i a, __m128i b);
__m128i _mm_add_epi16(__m128i a, __m128i b);
__m128i _mm_add_epi32(__m128i a, __m128i b);
__m128i _mm_add_epi64(__m128i a, __m128i b);
__m128i _mm_sub_epi8(__m128i a, __m128i b);
__m128i _mm_sub_epi16(__m128i a, __m128i b);
__m128i _mm_sub_epi32(__m128i a, __m128i b);
__m128i _mm_sub_epi64(__m128i a, __m128i b);
__m128i _mm_mullo_epi16(__m128i a, __m128i b);
__m128i _mm_mul_epu32(__m128i a, __m128i b);
__m128i _mm_sad_epu8(__m128i a, __m128i b);
__m128i _mm_min_epu8(__m128i a, __m128i b);
__m128i _mm_max_epu8(__m128i a, __m128i b);
__m128i _mm_min_epi16(__m128i a, __m128i b);
__m128i _mm_max_epi16(__m128i a, __m128i b);
__m128i _mm_unpacklo_epi8(__m128i a, __m128i b);
__m128i _mm_unpacklo_epi16(__m128i a, __m128i b);
__m128i _mm_unpacklo_epi32(__m128i a, __m128i b);
__m128i _mm_unpacklo_epi64(__m128i a, __m128i b);
__m128i _mm_unpackhi_epi8(__m128i a, __m128i b);
__m128i _mm_unpackhi_epi16(__m128i a, __m128i b);
__m128i _mm_unpackhi_epi32(__m128i a, __m128i b);
__m128i _mm_unpackhi_epi64(__m128i a, __m128i b);
__m128i _mm_and_si128(__m128i a, __m128i b);
__m128i _mm_andnot_si128(__m128i a, __m128i b);
__m128i _mm_or_si128(__m128i a, __m128i b);
__m128i _mm_xor_si128(__m128i a, __m128i b);
__m128i _mm_cmpeq_epi8(__m128i a, __m128i b);
__m128i _mm_cmpeq_epi16(__m128i a, __m128i b);
__m128i _mm_cmpeq_epi32(__m128i a, __m128i b);
__m128i _mm_cmpgt_epi8(__m128i a, __m128i b);
__m128i _mm_cmpgt_epi16(__m128i a, __m128i b);
__m128i _mm_cmpgt_epi32(__m128i a, __m128i b);
int _mm_movemask_epi8(__m128i a);
__m128i _mm_shuffle_epi32(__m128i a, int order);
__m128i _mm_set1_epi32(int value);
__m128i _mm_set1_epi64x(long long value);
__m128i _mm_cvtsi32_si128(int value);
__m128i _mm_cvtsi64_si128(long long value);
int _mm_cvtsi128_si32(__m128i a);
long long _mm_cvtsi128_si64(__m128i a);

static inline __m128i _mm_set1_epi16(short value)
{
	return _mm_set1_epi32((int)((unsigned short)value * 0x10001u));
}
static inline __m128i _mm_set1_epi8(char value)
{
	return _mm_set1_epi32((int)((unsigned char)value * 0x1010101u));
}
#endif
