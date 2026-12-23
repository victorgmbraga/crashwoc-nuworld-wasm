/* Round to nearest for the EE's software doubles and the C runtime; tools/softdouble.py calls these. */
#include <math.h>
#include <stdint.h>
#include <stdlib.h>

#include "hle/eefloat.h"
#include "hle/fpmode.h"

#pragma STDC FENV_ACCESS ON

double nw_sd_add(double a, double b)
{
    NW_NEAREST_OF(double, a + b, a == a && b == b);
}

double nw_sd_sub(double a, double b)
{
    NW_NEAREST_OF(double, a - b, a == a && b == b);
}

double nw_sd_mul(double a, double b)
{
    NW_NEAREST_OF(double, a * b, a == a && b == b);
}

double nw_sd_div(double a, double b)
{
    NW_NEAREST_OF(double, a / b, a == a && b == b);
}

double nw_sd_fma(double a, double b, double c)
{
    NW_NEAREST_OF(double, fma(a, b, c), a == a && b == b && c == c);
}

float nw_sd_to_f32(double a)
{
    NW_NEAREST(float, (float)a);
}

float nw_sd_s64_to_f32(int64_t a)
{
    NW_NEAREST(float, (float)a);
}

float nw_sd_u64_to_f32(uint64_t a)
{
    NW_NEAREST(float, (float)a);
}

static float nw_ee_curve(float at, float t0, float t1, float dtime, float v0, float v1, float s0, float s1)
{
    double d = nw_ee_in(v0);
    double dt = nw_ee_sub(nw_ee_in(t1), nw_ee_in(t0));
    double u = nw_ee_mul(nw_ee_sub(nw_ee_in(at), nw_ee_in(t0)), nw_ee_in(dtime));
    double b = nw_ee_mul(nw_ee_in(s0), dt);
    double c = nw_ee_mul(nw_ee_in(s1), dt);
    double a = nw_ee_sub(d, nw_ee_in(v1));
    double val = nw_ee_add(nw_ee_add(nw_ee_add(a, a), b), c);
    val = nw_ee_sub(nw_ee_sub(nw_ee_add(nw_ee_mul(u, val), nw_ee_mul(a, -3.0)), nw_ee_add(b, b)), c);
    val = nw_ee_add(nw_ee_mul(u, nw_ee_add(nw_ee_mul(u, val), b)), d);
    return nw_ee_out(val);
}

float nw_ee_hermite(float at, float t0, float t1, float dtime, float v0, float v1, float s0, float s1)
{
    NW_NEAREST(float, nw_ee_curve(at, t0, t1, dtime, v0, v1, s0, s1));
}

float nw_host_sinf(float x)
{
    NW_NEAREST(float, sinf(x));
}

float nw_host_cosf(float x)
{
    NW_NEAREST(float, cosf(x));
}

float nw_host_tanf(float x)
{
    NW_NEAREST(float, tanf(x));
}

float nw_host_atan2f(float y, float x)
{
    NW_NEAREST(float, atan2f(y, x));
}

float nw_host_powf(float x, float y)
{
    NW_NEAREST(float, powf(x, y));
}

float nw_host_fmodf(float x, float y)
{
    NW_NEAREST(float, fmodf(x, y));
}

double nw_host_atof(const char *s)
{
    NW_NEAREST(double, atof(s));
}

double nw_host_strtod(const char *s, char **end)
{
    NW_NEAREST(double, strtod(s, end));
}
