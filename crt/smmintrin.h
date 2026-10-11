#ifndef _DDC_SMMINTRIN_H
#define _DDC_SMMINTRIN_H
#include <tmmintrin.h>

__m128i _mm_mullo_epi32(__m128i a, __m128i b);
__m128i _mm_min_epi32(__m128i a, __m128i b);
__m128i _mm_max_epi32(__m128i a, __m128i b);
__m128i _mm_min_epu32(__m128i a, __m128i b);
__m128i _mm_max_epu32(__m128i a, __m128i b);
#endif
