#ifndef XW_MATH_H
#define XW_MATH_H
#include <_xw.h>
/* long double is 64-bit on x86_64-windows-itanium, so every *l is the double. */
typedef float float_t;
typedef double double_t;
#define HUGE_VAL __builtin_huge_val()
#define HUGE_VALF __builtin_huge_valf()
#define HUGE_VALL __builtin_huge_vall()
#define INFINITY __builtin_inff()
#define NAN __builtin_nanf("")
#define FP_NAN 2
#define FP_INFINITE 1
#define FP_ZERO 0
#define FP_SUBNORMAL (-2)
#define FP_NORMAL (-1)
#define FP_ILOGB0 (-2147483647 - 1)
#define FP_ILOGBNAN 2147483647
#define MATH_ERRNO 1
#define MATH_ERREXCEPT 2
#define math_errhandling 3
#define M_E 2.71828182845904523536
#define M_LOG2E 1.44269504088896340736
#define M_LOG10E 0.434294481903251827651
#define M_LN2 0.693147180559945309417
#define M_LN10 2.30258509299404568402
#define M_PI 3.14159265358979323846
#define M_PI_2 1.57079632679489661923
#define M_PI_4 0.785398163397448309616
#define M_1_PI 0.318309886183790671538
#define M_2_PI 0.636619772367581343076
#define M_2_SQRTPI 1.12837916709551257390
#define M_SQRT2 1.41421356237309504880
#define M_SQRT1_2 0.707106781186547524401
#define fpclassify(x) __builtin_fpclassify(FP_NAN, FP_INFINITE, FP_NORMAL, FP_SUBNORMAL, FP_ZERO, x)
#define isfinite(x) __builtin_isfinite(x)
#define isinf(x) __builtin_isinf(x)
#define isnan(x) __builtin_isnan(x)
#define isnormal(x) __builtin_isnormal(x)
#define signbit(x) __builtin_signbit(x)
#define isgreater(x, y) __builtin_isgreater(x, y)
#define isgreaterequal(x, y) __builtin_isgreaterequal(x, y)
#define isless(x, y) __builtin_isless(x, y)
#define islessequal(x, y) __builtin_islessequal(x, y)
#define islessgreater(x, y) __builtin_islessgreater(x, y)
#define isunordered(x, y) __builtin_isunordered(x, y)
XW_BEGIN
double acos(double); float acosf(float); XW_INLINE long double acosl(long double x) { return acos((double)x); }
double acosh(double); float acoshf(float); XW_INLINE long double acoshl(long double x) { return acosh((double)x); }
double asin(double); float asinf(float); XW_INLINE long double asinl(long double x) { return asin((double)x); }
double asinh(double); float asinhf(float); XW_INLINE long double asinhl(long double x) { return asinh((double)x); }
double atan(double); float atanf(float); XW_INLINE long double atanl(long double x) { return atan((double)x); }
double atanh(double); float atanhf(float); XW_INLINE long double atanhl(long double x) { return atanh((double)x); }
double cbrt(double); float cbrtf(float); XW_INLINE long double cbrtl(long double x) { return cbrt((double)x); }
double ceil(double); float ceilf(float); XW_INLINE long double ceill(long double x) { return ceil((double)x); }
double cos(double); float cosf(float); XW_INLINE long double cosl(long double x) { return cos((double)x); }
double cosh(double); float coshf(float); XW_INLINE long double coshl(long double x) { return cosh((double)x); }
double erf(double); float erff(float); XW_INLINE long double erfl(long double x) { return erf((double)x); }
double erfc(double); float erfcf(float); XW_INLINE long double erfcl(long double x) { return erfc((double)x); }
double exp(double); float expf(float); XW_INLINE long double expl(long double x) { return exp((double)x); }
double exp2(double); float exp2f(float); XW_INLINE long double exp2l(long double x) { return exp2((double)x); }
double expm1(double); float expm1f(float); XW_INLINE long double expm1l(long double x) { return expm1((double)x); }
double floor(double); float floorf(float); XW_INLINE long double floorl(long double x) { return floor((double)x); }
double lgamma(double); float lgammaf(float); XW_INLINE long double lgammal(long double x) { return lgamma((double)x); }
double log(double); float logf(float); XW_INLINE long double logl(long double x) { return log((double)x); }
double log10(double); float log10f(float); XW_INLINE long double log10l(long double x) { return log10((double)x); }
double log1p(double); float log1pf(float); XW_INLINE long double log1pl(long double x) { return log1p((double)x); }
double log2(double); float log2f(float); XW_INLINE long double log2l(long double x) { return log2((double)x); }
double logb(double); float logbf(float); XW_INLINE long double logbl(long double x) { return logb((double)x); }
double nearbyint(double); float nearbyintf(float); XW_INLINE long double nearbyintl(long double x) { return nearbyint((double)x); }
double rint(double); float rintf(float); XW_INLINE long double rintl(long double x) { return rint((double)x); }
double round(double); float roundf(float); XW_INLINE long double roundl(long double x) { return round((double)x); }
double sin(double); float sinf(float); XW_INLINE long double sinl(long double x) { return sin((double)x); }
double sinh(double); float sinhf(float); XW_INLINE long double sinhl(long double x) { return sinh((double)x); }
double sqrt(double); float sqrtf(float); XW_INLINE long double sqrtl(long double x) { return sqrt((double)x); }
double tan(double); float tanf(float); XW_INLINE long double tanl(long double x) { return tan((double)x); }
double tanh(double); float tanhf(float); XW_INLINE long double tanhl(long double x) { return tanh((double)x); }
double tgamma(double); float tgammaf(float); XW_INLINE long double tgammal(long double x) { return tgamma((double)x); }
double trunc(double); float truncf(float); XW_INLINE long double truncl(long double x) { return trunc((double)x); }
double atan2(double, double); float atan2f(float, float); XW_INLINE long double atan2l(long double x, long double y) { return atan2((double)x, (double)y); }
double copysign(double, double); float copysignf(float, float); XW_INLINE long double copysignl(long double x, long double y) { return copysign((double)x, (double)y); }
double fdim(double, double); float fdimf(float, float); XW_INLINE long double fdiml(long double x, long double y) { return fdim((double)x, (double)y); }
double fmax(double, double); float fmaxf(float, float); XW_INLINE long double fmaxl(long double x, long double y) { return fmax((double)x, (double)y); }
double fmin(double, double); float fminf(float, float); XW_INLINE long double fminl(long double x, long double y) { return fmin((double)x, (double)y); }
double fmod(double, double); float fmodf(float, float); XW_INLINE long double fmodl(long double x, long double y) { return fmod((double)x, (double)y); }
double nextafter(double, double); float nextafterf(float, float); XW_INLINE long double nextafterl(long double x, long double y) { return nextafter((double)x, (double)y); }
double pow(double, double); float powf(float, float); XW_INLINE long double powl(long double x, long double y) { return pow((double)x, (double)y); }
double remainder(double, double); float remainderf(float, float); XW_INLINE long double remainderl(long double x, long double y) { return remainder((double)x, (double)y); }
double fabs(double); XW_INLINE float fabsf(float x) { return __builtin_fabsf(x); } XW_INLINE long double fabsl(long double x) { return __builtin_fabs((double)x); }
double _hypot(double, double); float _hypotf(float, float);
XW_INLINE double hypot(double x, double y) { return _hypot(x, y); } XW_INLINE float hypotf(float x, float y) { return _hypotf(x, y); } XW_INLINE long double hypotl(long double x, long double y) { return _hypot((double)x, (double)y); }
double frexp(double, int*); XW_INLINE float frexpf(float x, int* e) { return (float)frexp(x, e); } XW_INLINE long double frexpl(long double x, int* e) { return frexp((double)x, e); }
double ldexp(double, int); XW_INLINE float ldexpf(float x, int e) { return (float)ldexp(x, e); } XW_INLINE long double ldexpl(long double x, int e) { return ldexp((double)x, e); }
double modf(double, double*); float modff(float, float*); XW_INLINE long double modfl(long double x, long double* p) { double i, r = modf((double)x, &i); *p = i; return r; }
double fma(double, double, double); float fmaf(float, float, float); XW_INLINE long double fmal(long double x, long double y, long double z) { return fma((double)x, (double)y, (double)z); }
double nan(const char*); float nanf(const char*); XW_INLINE long double nanl(const char* s) { return nan(s); }
double remquo(double, double, int*); float remquof(float, float, int*); XW_INLINE long double remquol(long double x, long double y, int* q) { return remquo((double)x, (double)y, q); }
double nexttoward(double, long double); float nexttowardf(float, long double); XW_INLINE long double nexttowardl(long double x, long double y) { return nextafter((double)x, (double)y); }
double scalbn(double, int); float scalbnf(float, int); XW_INLINE long double scalbnl(long double x, int n) { return scalbn((double)x, n); }
double scalbln(double, long); float scalblnf(float, long); XW_INLINE long double scalblnl(long double x, long n) { return scalbln((double)x, n); }
int ilogb(double); int ilogbf(float); XW_INLINE int ilogbl(long double x) { return ilogb((double)x); }
long lrint(double); long lrintf(float); XW_INLINE long lrintl(long double x) { return lrint((double)x); }
long lround(double); long lroundf(float); XW_INLINE long lroundl(long double x) { return lround((double)x); }
long long llrint(double); long long llrintf(float); XW_INLINE long long llrintl(long double x) { return llrint((double)x); }
long long llround(double); long long llroundf(float); XW_INLINE long long llroundl(long double x) { return llround((double)x); }
XW_END
#endif
