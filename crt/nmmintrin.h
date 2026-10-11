#ifndef _DDC_NMMINTRIN_H
#define _DDC_NMMINTRIN_H
#include <smmintrin.h>

unsigned int _mm_crc32_u8(unsigned int crc, unsigned char value);
unsigned int _mm_crc32_u32(unsigned int crc, unsigned int value);
unsigned long long _mm_crc32_u64(unsigned long long crc, unsigned long long value);
#endif
