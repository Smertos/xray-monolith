/* libm entry points clang may call that ucrtbase does not export. volatile stops
 * clang from folding sin+cos back into a call to sincos. */
double sin(double);
double cos(double);
float sinf(float);
float cosf(float);
double _hypot(double, double);
float _hypotf(float, float);

void sincos(double x, double* s, double* c)
{
    volatile double v = x;
    *s = sin(v);
    *c = cos(v);
}

void sincosf(float x, float* s, float* c)
{
    volatile float v = x;
    *s = sinf(v);
    *c = cosf(v);
}

double hypot(double x, double y)
{
    return _hypot(x, y);
}

float hypotf(float x, float y)
{
    return _hypotf(x, y);
}
