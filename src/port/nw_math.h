/* Float math for NuWorld's own game logic: the decomp's newlib (port/nw_newlib.h), so every OS gets the same bits.
   The host's libm (UCRT, glibc) can differ in the last bit; drawing code may keep it. */
#ifndef NUWORLD_PORT_NW_MATH_H
#define NUWORLD_PORT_NW_MATH_H

double nw_sin(double x);
double nw_cos(double x);
double nw_tan(double x);
double nw_atan2(double y, double x);
double nw_pow(double x, double y);
double nw_fmod(double x, double y);

static inline float nw_sinf(float x)
{
    return (float)nw_sin(x);
}

static inline float nw_cosf(float x)
{
    return (float)nw_cos(x);
}

static inline float nw_tanf(float x)
{
    return (float)nw_tan(x);
}

static inline float nw_atan2f(float y, float x)
{
    return (float)nw_atan2(y, x);
}

static inline float nw_powf(float x, float y)
{
    return (float)nw_pow(x, y);
}

static inline float nw_fmodf(float x, float y)
{
    return (float)nw_fmod(x, y);
}

#endif
