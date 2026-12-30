// Every function of <math.h>, for float, double and long double, through a pointer,
// so that each must be a real symbol. The three types must agree.
#include <cmath>
#include <cstdio>
#include <math.h>

namespace
{
int failures;

void check(const char* name, double f, double d, double l)
{
    // FLT_EPSILON is 1.2e-7. The functions may be wrong in the last bits.
    const auto differs = [d](double value, double tolerance)
    { return !(std::fabs(value - d) <= tolerance * std::fmax(1.0, std::fabs(d))); };
    if (differs(f, 1e-6) || differs(l, 0))
    {
        std::printf("FAIL  %s: float %.17g, double %.17g, long double %.17g\n", name, f, d, l);
        ++failures;
    }
}

#define CALL(name, type, suffix, parameters, ...) \
    [] { type(*volatile function) parameters = &::name##suffix; return static_cast<double>(function(__VA_ARGS__)); }()

#define ONE(name, x) \
    check(#name, CALL(name, float, f, (float), x), CALL(name, double, , (double), x), CALL(name, long double, l, (long double), x))
#define TWO(name, x, y) \
    check(#name, CALL(name, float, f, (float, float), x, y), CALL(name, double, , (double, double), x, y), \
          CALL(name, long double, l, (long double, long double), x, y))
#define INTEGER(name, type, x) \
    check(#name, CALL(name, type, f, (float), x), CALL(name, type, , (double), x), CALL(name, type, l, (long double), x))
#define SCALE(name, type, x, n) \
    check(#name, CALL(name, float, f, (float, type), x, n), CALL(name, double, , (double, type), x, n), \
          CALL(name, long double, l, (long double, type), x, n))

// A function with a second result: the test adds both.
template <typename Value, typename Extra>
double both(Value (*pointer)(Value, Extra*), Value x)
{
    Value (*volatile function)(Value, Extra*) = pointer;
    Extra extra = {};
    const Value result = function(x, &extra);
    return static_cast<double>(result) + 100.0 * static_cast<double>(extra);
}

template <typename Value>
double quotient(Value (*pointer)(Value, Value, int*))
{
    Value (*volatile function)(Value, Value, int*) = pointer;
    int bits = 0;
    const Value result = function(Value(7.5), Value(2), &bits);
    return static_cast<double>(result) + 100.0 * (bits & 7);
}

void expect(const char* name, double value, double expected)
{
    if (!(std::fabs(value - expected) <= 1e-6))
    {
        std::printf("FAIL  %s: %.17g, expected %.17g\n", name, value, expected);
        ++failures;
    }
}
} // namespace

int main()
{
    ONE(acos, 0.3); ONE(acosh, 1.5); ONE(asin, 0.3); ONE(asinh, 0.3); ONE(atan, 0.3); ONE(atanh, 0.3); ONE(cbrt, 0.3);
    ONE(ceil, 2.5); ONE(cos, 0.3); ONE(cosh, 0.3); ONE(erf, 0.3); ONE(erfc, 0.3); ONE(exp, 0.3); ONE(exp2, 0.3);
    ONE(expm1, 0.3); ONE(fabs, -2.5); ONE(floor, 2.5); ONE(lgamma, 0.3); ONE(log, 0.3); ONE(log10, 0.3); ONE(log1p, 0.3);
    ONE(log2, 0.3); ONE(logb, 10); ONE(nearbyint, 2.5); ONE(rint, 3.5); ONE(round, 2.5); ONE(sin, 0.3); ONE(sinh, 0.3);
    ONE(sqrt, 0.3); ONE(tan, 0.3); ONE(tanh, 0.3); ONE(tgamma, 0.3); ONE(trunc, -2.5);
    TWO(atan2, 0.3, -2); TWO(copysign, 3, -1); TWO(fdim, 5, 3); TWO(fmax, 2, 3); TWO(fmin, 2, 3); TWO(fmod, 7.5, 2);
    TWO(hypot, 3, 4); TWO(nextafter, 1, 2); TWO(pow, 0.3, 1.7); TWO(remainder, 7.5, 2);
    INTEGER(ilogb, int, 10); INTEGER(lrint, long, 3.5); INTEGER(lround, long, 2.5); INTEGER(llrint, long long, 3.5);
    INTEGER(llround, long long, -2.5);
    SCALE(ldexp, int, 0.3, 5); SCALE(scalbn, int, 0.3, -5); SCALE(scalbln, long, 0.3, 5);
    check("fma", CALL(fma, float, f, (float, float, float), 2, 3, 4), CALL(fma, double, , (double, double, double), 2, 3, 4),
          CALL(fma, long double, l, (long double, long double, long double), 2, 3, 4));
    check("nexttoward", CALL(nexttoward, float, f, (float, long double), 1, 2),
          CALL(nexttoward, double, , (double, long double), 1, 2),
          CALL(nexttoward, long double, l, (long double, long double), 1, 2));
    check("frexp", both<float, int>(frexpf, 10), both<double, int>(frexp, 10), both<long double, int>(frexpl, 10));
    check("modf", both<float, float>(modff, 2.75f), both<double, double>(modf, 2.75),
          both<long double, long double>(modfl, 2.75));
    check("remquo", quotient<float>(remquof), quotient<double>(remquo), quotient<long double>(remquol));
    if (!std::isnan(nanf("")) || !std::isnan(nan("")) || !std::isnan(nanl("")))
        expect("nan", 0, 1);

    // These become calls to ldexpf, sincosf and others that are not in the source.
    volatile float two = 2, three = 3, six = 6, angle = 0.3f;
    volatile int power = 10;
    expect("three-dimensional hypot", std::hypot(two, three, six), 7);
    expect("exp2 of an integer", std::exp2(static_cast<float>(power)), 1024);
    expect("power of two", std::pow(2.f, static_cast<float>(power)), 1024);
    const float same = angle;
    expect("sine and cosine", std::sin(same) * std::sin(same) + std::cos(same) * std::cos(same), 1);
    std::printf("failures=%d\n", failures);
    return failures != 0;
}
