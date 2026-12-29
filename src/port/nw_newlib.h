/* Decomp code gets newlib's results and the PS2's RAND_MAX on every OS; SDL, ImGui and the CRT keep the host's. */
#ifndef NUWORLD_PORT_NW_NEWLIB_H
#define NUWORLD_PORT_NW_NEWLIB_H

#ifndef NW_NEWLIB_UNIT
double nw_acos(double x);
double nw_atan(double x);
double nw_atan2(double y, double x);
double nw_copysign(double x, double y);
double nw_cos(double x);
double nw_fabs(double x);
double nw_floor(double x);
double nw_fmod(double x, double y);
double nw_pow(double x, double y);
double nw_rint(double x);
double nw_scalbn(double x, int n);
double nw_sin(double x);
double nw_sqrt(double x);
double nw_tan(double x);
int nw_rand(void);
void nw_srand(unsigned int seed);
#endif

/* The units run in the nearest mode, which src/hle/libm.c sets once per call. */
#ifdef NW_NEWLIB_UNIT
#define NW_LIBM(name) nw_libm_##name
#else
#define NW_LIBM(name) nw_##name
#endif

#define acos NW_LIBM(acos)
#define atan NW_LIBM(atan)
#define atan2 NW_LIBM(atan2)
#define copysign nw_copysign
#define cos NW_LIBM(cos)
#define fabs nw_fabs
#define floor NW_LIBM(floor)
#define fmod NW_LIBM(fmod)
#define pow NW_LIBM(pow)
#define rint NW_LIBM(rint)
#define scalbn NW_LIBM(scalbn)
#define sin NW_LIBM(sin)
#define sqrt NW_LIBM(sqrt)
#define tan NW_LIBM(tan)
#define rand nw_rand
#define srand nw_srand

#define __ieee754_acos nw___ieee754_acos
#define __ieee754_atan2 nw___ieee754_atan2
#define __ieee754_fmod nw___ieee754_fmod
#define __ieee754_pow nw___ieee754_pow
#define __ieee754_rem_pio2 nw___ieee754_rem_pio2
#define __ieee754_sqrt nw___ieee754_sqrt
#define __kernel_cos nw___kernel_cos
#define __kernel_rem_pio2 nw___kernel_rem_pio2
#define __kernel_sin nw___kernel_sin
#define __kernel_tan nw___kernel_tan

/* Only newlib units: elsewhere these are host math.h macros, and MinGW's math.h defines matherr as _matherr. */
#ifdef NW_NEWLIB_UNIT
#define __errno nw_errno
#define matherr nw_matherr
#define finite nw_finite
#define isinf nw_isinf
#define isnan nw_isnan
#endif

#endif
