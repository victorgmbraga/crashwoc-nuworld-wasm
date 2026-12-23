/* x86_64's answers where processors or C libraries differ; tools/softdouble.py calls these. */
#include <math.h>
#include <stdint.h>
#include <string.h>

#define NW_FP_TO_INT(type, name) \
    int32_t name##_s32(type x) \
    { \
        return x >= (type)-0x1p31 && x < (type)0x1p31 ? (int32_t)x : INT32_MIN; \
    } \
    int64_t name##_s64(type x) \
    { \
        return x >= (type)-0x1p63 && x < (type)0x1p63 ? (int64_t)x : INT64_MIN; \
    } \
    int8_t name##_i8(type x) \
    { \
        return (int8_t)name##_s32(x); \
    } \
    int16_t name##_i16(type x) \
    { \
        return (int16_t)name##_s32(x); \
    } \
    uint32_t name##_u32(type x) \
    { \
        return (uint32_t)name##_s64(x); \
    } \
    uint64_t name##_u64(type x) \
    { \
        return x >= (type)0x1p63 ? (uint64_t)name##_s64(x - (type)0x1p63) ^ (uint64_t)INT64_MIN \
                                 : (uint64_t)name##_s64(x); \
    }

NW_FP_TO_INT(float, nw_fp_f32)
NW_FP_TO_INT(double, nw_fp_f64)

#ifdef __EMSCRIPTEN__
#define NW_FP_SEEN(x, least) (fabs(x) < (least) ? 0 : (x)) /* what a comparison in the game's mode sees */
#else
#define NW_FP_SEEN(x, least) (x)
#endif

/* Of two zeros the negative one is the smaller, of a number and a NaN the number is the result. */
#define NW_FP_MIN_MAX(type, min, max, least) \
    type min(type a, type b) \
    { \
        type x = NW_FP_SEEN(a, least), y = NW_FP_SEEN(b, least); \
        return x < y || (x == y ? signbit(a) : a == a && b != b) ? a : b; \
    } \
    type max(type a, type b) \
    { \
        type x = NW_FP_SEEN(a, least), y = NW_FP_SEEN(b, least); \
        return x > y || (x == y ? !signbit(a) : a == a && b != b) ? a : b; \
    }

NW_FP_MIN_MAX(float, nw_fp_f32_min, nw_fp_f32_max, 0x1p-126)
NW_FP_MIN_MAX(double, nw_fp_f64_min, nw_fp_f64_max, 0x1p-1022)

double nw_fp_f64_flush(double x)
{
    uint64_t bits;
    memcpy(&bits, &x, sizeof(bits));
    return bits & 0x7FF0000000000000u ? x : 0.0;
}

#ifdef __EMSCRIPTEN__
float nw_rz_sqrt(float x); /* eefpu.c */
#endif

float nw_fp_sqrtf(float x)
{
    uint32_t bits;
    memcpy(&bits, &x, sizeof(bits));
    if (bits > 0x80000000u && bits <= 0xFF800000u) {
        bits = 0xFFC00000u;
        memcpy(&x, &bits, sizeof(x));
        return x;
    }
#ifdef __EMSCRIPTEN__
    return nw_rz_sqrt(x); /* sqrtf in the game's mode */
#else
    return sqrtf(x);
#endif
}

long nw_fp_lroundf(float x)
{
    x = roundf(x);
    return x >= -0x1p31f && x < 0x1p31f ? (long)x : 0;
}
