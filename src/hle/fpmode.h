#ifndef NUWORLD_HLE_FPMODE_H
#define NUWORLD_HLE_FPMODE_H

#include <stdint.h>

#if defined(__x86_64__) || defined(_M_X64)
#include <xmmintrin.h>

static inline unsigned nw_fp_get(void)
{
    return _mm_getcsr();
}

static inline void nw_fp_set(unsigned mode)
{
    _mm_setcsr(mode);
}

#define NW_FP_NAN(r, numbers) (r)

/* Toward zero, denormals flushed: MXCSR RC, FTZ, DAZ. */
static inline unsigned nw_fp_game(unsigned mode)
{
    return mode | 0xE040;
}

/* Nearest, denormals kept. */
static inline unsigned nw_fp_plain(unsigned mode)
{
    (void)mode;
    return 0x1F80;
}

/* Nearest, the flush as in mode. */
static inline unsigned nw_fp_nearest(unsigned mode)
{
    return mode & ~0x6000u;
}
#elif defined(__aarch64__)
static inline unsigned nw_fp_get(void)
{
    uint64_t mode;
    __asm__ volatile("mrs %0, fpcr" : "=r"(mode));
    return (unsigned)mode;
}

static inline void nw_fp_set(unsigned mode)
{
    __asm__ volatile("msr fpcr, %0" : : "r"((uint64_t)mode));
}

/* A new NaN is negative on x86_64. */
#define NW_FP_NAN(r, numbers) ((r) != (r) && (numbers) ? -(r) : (r))

/* FPCR RMode, FZ. */
static inline unsigned nw_fp_game(unsigned mode)
{
    return mode | 0x1C00000;
}

static inline unsigned nw_fp_plain(unsigned mode)
{
    (void)mode;
    return 0;
}

static inline unsigned nw_fp_nearest(unsigned mode)
{
    return mode & ~0xC00000u;
}
#elif defined(__EMSCRIPTEN__)
/* WebAssembly has one mode, nearest with denormals: what the game's does is in the calls tools/softdouble.py makes. */
static inline unsigned nw_fp_get(void)
{
    return 0;
}

static inline void nw_fp_set(unsigned mode)
{
    (void)mode;
}

/* A new NaN has the sign of the machine below: negative as on x86_64. */
#define NW_FP_NAN(r, numbers) ((r) != (r) && (numbers) ? __builtin_copysign((r), -1.0) : (r))

static inline unsigned nw_fp_game(unsigned mode)
{
    return mode;
}

static inline unsigned nw_fp_plain(unsigned mode)
{
    return mode;
}

static inline unsigned nw_fp_nearest(unsigned mode)
{
    return mode;
}
#else
#error "no float mode for this processor"
#endif

#define NW_NEAREST(type, expr) NW_NEAREST_OF(type, expr, 0)
#define NW_NEAREST_OF(type, expr, numbers) \
    unsigned mode = nw_fp_get(); \
    nw_fp_set(nw_fp_plain(mode)); \
    type r = (expr); \
    nw_fp_set(mode); \
    return NW_FP_NAN(r, numbers)

#endif
