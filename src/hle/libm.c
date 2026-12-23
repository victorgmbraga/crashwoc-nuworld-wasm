#include "hle/fpmode.h"
#include "port/nw_newlib.h"

#define NW_LIBM_DENORMAL(x) (__builtin_fabs(x) < 0x1p-1022)

/* numbers: where a result that is not a number is a new one, whose sign the processor chose. */
#define NW_LIBM1(name, numbers) \
    double nw_libm_##name(double x); \
    double nw_##name(double x) \
    { \
        NW_NEAREST_OF(double, nw_libm_##name(x), numbers); \
    }

#define NW_LIBM2(name, numbers) \
    double nw_libm_##name(double x, double y); \
    double nw_##name(double x, double y) \
    { \
        NW_NEAREST_OF(double, nw_libm_##name(x, y), numbers); \
    }

NW_LIBM1(acos, 0)
NW_LIBM1(atan, 0)
NW_LIBM1(cos, x == x)
NW_LIBM1(floor, 0)
NW_LIBM1(rint, 0)
NW_LIBM1(sin, x == x)
NW_LIBM1(sqrt, NW_LIBM_DENORMAL(x))
NW_LIBM1(tan, x == x)
NW_LIBM2(atan2, 0)
NW_LIBM2(fmod, x == x && y == y && !NW_LIBM_DENORMAL(y))
NW_LIBM2(pow, x == x && y == y && (NW_LIBM_DENORMAL(x) || __builtin_isinf(x) || __builtin_isinf(y)))

double nw_libm_scalbn(double x, int n);

double nw_scalbn(double x, int n)
{
    NW_NEAREST(double, nw_libm_scalbn(x, n));
}
