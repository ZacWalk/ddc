#ifndef _DDC_MATH_H
#define _DDC_MATH_H
typedef float float_t;
typedef double double_t;
#define HUGE_VAL (1e308 * 10.0)
#define INFINITY ((float)(1e308 * 10.0))
#define NAN (-(float)(INFINITY * 0.0F))
#define HUGE_VALF INFINITY
double acos(double x);
double asin(double x);
double atan(double x);
double cos(double x);
double sin(double x);
double tan(double x);
double cosh(double x);
double sinh(double x);
double tanh(double x);
double acosh(double x);
double asinh(double x);
double atanh(double x);
double exp(double x);
double exp2(double x);
double expm1(double x);
double log(double x);
double log10(double x);
double log1p(double x);
double log2(double x);
double cbrt(double x);
double fabs(double x);
double sqrt(double x);
double erf(double x);
double erfc(double x);
double lgamma(double x);
double tgamma(double x);
double ceil(double x);
double floor(double x);
double nearbyint(double x);
double rint(double x);
double round(double x);
double trunc(double x);
double atan2(double x, double y);
double fmod(double x, double y);
double pow(double x, double y);
double hypot(double x, double y);
double fmax(double x, double y);
double fmin(double x, double y);
double fdim(double x, double y);
double copysign(double x, double y);
double nextafter(double x, double y);
double remainder(double x, double y);
double frexp(double x, int* exponent);
double ldexp(double x, int exponent);
double modf(double x, double* whole);
double fma(double x, double y, double z);
long lround(double x);
long long llround(double x);
long lrint(double x);
long long llrint(double x);
float acosf(float x);
float asinf(float x);
float atanf(float x);
float cosf(float x);
float sinf(float x);
float tanf(float x);
float expf(float x);
float logf(float x);
float log10f(float x);
float sqrtf(float x);
float ceilf(float x);
float floorf(float x);
float roundf(float x);
float truncf(float x);
float cbrtf(float x);
float exp2f(float x);
float log2f(float x);
float rintf(float x);
float nearbyintf(float x);
float atan2f(float x, float y);
float fmodf(float x, float y);
float powf(float x, float y);
float fmaxf(float x, float y);
float fminf(float x, float y);
float copysignf(float x, float y);
float _hypotf(float x, float y);
#define hypotf _hypotf
float fmaf(float x, float y, float z);
short _dclass(double x);
short _fdclass(float x);
int _dsign(double x);
#define fabsf(x) ((float)fabs((double)(x)))
#define ldexpf(x, exponent) ((float)ldexp((double)(x), (exponent)))
#define FP_INFINITE 1
#define FP_NAN 2
#define FP_NORMAL (-1)
#define FP_SUBNORMAL (-2)
#define FP_ZERO 0
#define fpclassify(x) (sizeof(x) == sizeof(float) ? (int)_fdclass((float)(x)) : (int)_dclass((double)(x)))
#define isfinite(x) (fpclassify(x) <= 0)
#define isinf(x) (fpclassify(x) == FP_INFINITE)
#define isnan(x) (fpclassify(x) == FP_NAN)
#define isnormal(x) (fpclassify(x) == FP_NORMAL)
#define signbit(x) (_dsign((double)(x)) != 0)
#endif
