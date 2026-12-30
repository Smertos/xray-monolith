/* Mathematical functions that ucrtbase.dll does not export.
 * -fno-builtin keeps it from turning these functions into calls to themselves. */
#include <math.h>

void sincos(double x, double* s, double* c)
{
    *s = sin(x);
    *c = cos(x);
}

void sincosf(float x, float* s, float* c)
{
    *s = sinf(x);
    *c = cosf(x);
}

double hypot(double x, double y)
{
    return _hypot(x, y);
}

float hypotf(float x, float y)
{
    return _hypotf(x, y);
}

float fabsf(float x)
{
    return __builtin_fabsf(x);
}

float frexpf(float x, int* exponent)
{
    return (float)frexp(x, exponent);
}

float ldexpf(float x, int exponent)
{
    return (float)ldexp(x, exponent);
}

/* long double is double. */
#define ONE(name) long double name##l(long double x) { return name(x); }
ONE(acos) ONE(acosh) ONE(asin) ONE(asinh) ONE(atan) ONE(atanh) ONE(cbrt) ONE(ceil) ONE(cos) ONE(cosh)
ONE(erf) ONE(erfc) ONE(exp) ONE(exp2) ONE(expm1) ONE(fabs) ONE(floor) ONE(lgamma) ONE(log) ONE(log10)
ONE(log1p) ONE(log2) ONE(logb) ONE(nearbyint) ONE(rint) ONE(round) ONE(sin) ONE(sinh) ONE(sqrt) ONE(tan)
ONE(tanh) ONE(tgamma) ONE(trunc)

#define TWO(name) long double name##l(long double x, long double y) { return name(x, y); }
TWO(atan2) TWO(copysign) TWO(fdim) TWO(fmax) TWO(fmin) TWO(fmod) TWO(hypot) TWO(nextafter) TWO(nexttoward)
TWO(pow) TWO(remainder)

#define INTEGER(type, name) type name##l(long double x) { return name(x); }
INTEGER(int, ilogb) INTEGER(long, lrint) INTEGER(long, lround) INTEGER(long long, llrint) INTEGER(long long, llround)

long double fmal(long double x, long double y, long double z)
{
    return fma(x, y, z);
}

long double frexpl(long double x, int* exponent)
{
    return frexp(x, exponent);
}

long double ldexpl(long double x, int exponent)
{
    return ldexp(x, exponent);
}

long double modfl(long double x, long double* integer)
{
    double part;
    const double fraction = modf(x, &part);
    *integer = part;
    return fraction;
}

long double nanl(const char* text)
{
    return nan(text);
}

long double remquol(long double x, long double y, int* quotient)
{
    return remquo(x, y, quotient);
}

long double scalbnl(long double x, int exponent)
{
    return scalbn(x, exponent);
}

long double scalblnl(long double x, long exponent)
{
    return scalbln(x, exponent);
}

void sincosl(long double x, long double* s, long double* c)
{
    *s = sin(x);
    *c = cos(x);
}
