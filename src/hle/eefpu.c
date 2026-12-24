#include <math.h>
#include <stdint.h>
#include <string.h>

#ifdef __wasm_simd128__
#include <wasm_simd128.h>
#endif
#if defined(__aarch64__) && defined(NW_GL21)
#include <arm_neon.h>
#endif

#include "hle/fpmode.h"

#pragma STDC FENV_ACCESS ON

#define NW_FPU_NEAREST(expr, numbers) \
    unsigned mode = nw_fp_get(); \
    nw_fp_set(nw_fp_nearest(mode)); \
    float r = (expr); \
    nw_fp_set(mode); \
    return NW_FP_NAN(r, numbers)

#ifdef __EMSCRIPTEN__
static inline float nw_rz_in(float f);
static inline float nw_rz_out(double x, int below);
#define NW_FPU_ADD(a, b) nw_rz_out((double)nw_rz_in(a) + (double)nw_rz_in(b), 0) /* exact: the guard keeps 25 bits */
#define NW_FPU_SUB(a, b) NW_FPU_ADD(a, -(b))
#define NW_FPU_DIV(a, b) nw_rz_in(nw_rz_in(a) / nw_rz_in(b))
#else
#define NW_FPU_ADD(a, b) ((a) + (b))
#define NW_FPU_SUB(a, b) ((a) - (b))
#define NW_FPU_DIV(a, b) ((a) / (b))
#endif

static void nw_fpu_guard(float *d, float *t)
{
    uint32_t a, b;
    memcpy(&a, d, sizeof(a));
    memcpy(&b, t, sizeof(b));
    int diff = (int)(a >> 23 & 0xFF) - (int)(b >> 23 & 0xFF);
    if (diff >= 25) {
        b &= 0x80000000u;
    } else if (diff > 0) {
        b &= 0xFFFFFFFFu << (diff - 1);
    } else if (diff <= -25) {
        a &= 0x80000000u;
    } else if (diff < 0) {
        a &= 0xFFFFFFFFu << (-diff - 1);
    }
    memcpy(d, &a, sizeof(a));
    memcpy(t, &b, sizeof(b));
}

#if defined(__aarch64__) && defined(NW_GL21)
/* nw_fpu_add of four numbers. */
static inline float32x4_t nw_fpu_add4(float32x4_t x, float32x4_t y)
{
    const int32x4_t zero = vdupq_n_s32(0), one = vdupq_n_s32(1), most = vdupq_n_s32(31), far = vdupq_n_s32(25);
    const uint32x4_t all = vdupq_n_u32(~0u);
    uint32x4_t a = vreinterpretq_u32_f32(x), b = vreinterpretq_u32_f32(y);
    int32x4_t diff = vsubq_s32(vreinterpretq_s32_u32(vshrq_n_u32(vshlq_n_u32(a, 1), 24)),
                               vreinterpretq_s32_u32(vshrq_n_u32(vshlq_n_u32(b, 1), 24)));
    int32x4_t back = vnegq_s32(diff);
    int32x4_t cut_b = vbslq_s32(vcgeq_s32(diff, far), most, vmaxq_s32(vsubq_s32(diff, one), zero));
    int32x4_t cut_a = vbslq_s32(vcgeq_s32(back, far), most, vmaxq_s32(vsubq_s32(back, one), zero));
    return vaddq_f32(vreinterpretq_f32_u32(vandq_u32(a, vshlq_u32(all, cut_a))),
                     vreinterpretq_f32_u32(vandq_u32(b, vshlq_u32(all, cut_b))));
}

/* src/port/cloudfx.c's points: p / 16 - w folded into +-rng, plus pos. */
void nw_fpu_clouds(float (*out)[4], const int16_t *p, int n, const float w[4], float rng, const float pos[4])
{
    const float32x4_t back = vnegq_f32(vld1q_f32(w)), at = vld1q_f32(pos), r = vdupq_n_f32(rng), l = vnegq_f32(r);
    const float32x4_t scale = vdupq_n_f32(1000000.0f), one = vdupq_n_f32(1.0f), wrap = vdupq_n_f32(rng + rng);
    for (int i = 0; i < n; i++, p += 3) {
        const int32_t in[4] = { p[0], p[1], p[2], 0 };
        float32x4_t d = nw_fpu_add4(vmulq_n_f32(vcvtq_f32_s32(vld1q_s32(in)), 0.0625f), back);
        uint32x4_t above = vcgeq_f32(vmulq_f32(nw_fpu_add4(d, l), scale), one);
        uint32x4_t below = vcleq_f32(vmulq_f32(nw_fpu_add4(d, r), scale), vnegq_f32(one));
        d = nw_fpu_add4(d, vreinterpretq_f32_u32(vandq_u32(above, vreinterpretq_u32_f32(vnegq_f32(wrap)))));
        d = nw_fpu_add4(d, vreinterpretq_f32_u32(vandq_u32(below, vreinterpretq_u32_f32(wrap))));
        vst1q_f32(out[i], nw_fpu_add4(d, at));
    }
}
#endif

float nw_fpu_add(float a, float b)
{
    nw_fpu_guard(&a, &b);
    float r = NW_FPU_ADD(a, b);
    return NW_FP_NAN(r, a == a && b == b);
}

float nw_fpu_sub(float a, float b)
{
    nw_fpu_guard(&a, &b);
    float r = NW_FPU_SUB(a, b);
    return NW_FP_NAN(r, a == a && b == b);
}

float nw_fpu_div(float a, float b)
{
    NW_FPU_NEAREST(NW_FPU_DIV(a, b), a == a && b == b);
}

float nw_fpu_sqrt(float x)
{
    uint32_t bits;
    memcpy(&bits, &x, sizeof(bits));
    if ((bits & 0x7F800000u) == 0) {
        bits &= 0x80000000u;
        memcpy(&x, &bits, sizeof(bits));
        return x;
    }
    NW_FPU_NEAREST(sqrtf(fabsf(x)), 0);
}

#ifdef __EMSCRIPTEN__
/* The singles x86 rounds through MXCSR (toward zero, denormals zero); tools/softdouble.py calls these on wasm. */

static inline float nw_rz_in(float f)
{
    uint32_t bits;
    memcpy(&bits, &f, sizeof(bits));
    return bits & 0x7F800000u ? f : copysignf(0.0f, f);
}

/* An exact x (or its nearest double and the sign the remainder pulls to) as a single: 29 bits fewer. */
static inline float nw_rz_out(double x, int below)
{
    uint64_t bits;
    memcpy(&bits, &x, sizeof(bits));
    bits = (bits - (uint64_t)below) & ~UINT64_C(0x1FFFFFFF);
    double t;
    memcpy(&t, &bits, sizeof(t));
    double m = fabs(t);
    if (m < 0x1p-126) {
        return copysignf(0.0f, (float)x);
    }
    if (m > 0x1.fffffep127) {
        return m <= 0x1.fffffffffffffp1023 ? copysignf(0x1.fffffep127f, (float)x) : (float)x;
    }
    return (float)t;
}

/* Infinite, NaN or close enough to the ends for a step on the way to leave the range. */
static inline int nw_rz_odd(uint32_t bits)
{
    bits &= 0x7FFFFFFFu;
    return bits && bits - 0x01000000u >= 0x7D800000u;
}

static __attribute__((noinline)) float nw_rz_add_odd(float a, float b)
{
    double x = nw_rz_in(a), y = nw_rz_in(b);
    double s = x + y, v = s - x;
    double err = (x - (s - v)) + (y - v);
    return nw_rz_out(s, isfinite(s) && err != 0.0 && (err < 0.0) != (s < 0.0));
}

static __attribute__((noinline)) float nw_rz_mul_odd(float a, float b)
{
    return nw_rz_out((double)nw_rz_in(a) * (double)nw_rz_in(b), 0);
}

/* A third of the game thread's time went here: the nearest sum, one bit less when what it lost points to zero. */
float nw_rz_add(float a, float b)
{
    a = fabsf(a) < 0x1p-126f ? a * 0.0f : a;
    b = fabsf(b) < 0x1p-126f ? b * 0.0f : b;
    float s = a + b, v = s - a, err = (a - (s - v)) + (b - v);
    uint32_t bits, lost;
    memcpy(&bits, &s, sizeof(bits));
    memcpy(&lost, &err, sizeof(lost));
    if (nw_rz_odd(bits)) {
        return nw_rz_add_odd(a, b);
    }
    bits -= (bits ^ lost) >> 31 & (err != 0.0f);
    memcpy(&s, &bits, sizeof(s));
    return s;
}

float nw_rz_sub(float a, float b)
{
    return nw_rz_add(a, -b);
}

float nw_rz_mul(float a, float b)
{
    double p = (double)a * (double)b;
    uint64_t wide;
    memcpy(&wide, &p, sizeof(wide));
    wide &= ~UINT64_C(0x1FFFFFFF);
    memcpy(&p, &wide, sizeof(p));
    float s = (float)p;
    uint32_t bits;
    memcpy(&bits, &s, sizeof(bits));
    /* A denormal operand can still give a normal product. */
    if (nw_rz_odd(bits) || fabsf(a) < 0x1p-126f || fabsf(b) < 0x1p-126f) {
        return nw_rz_mul_odd(a, b);
    }
    return s;
}

float nw_rz_div(float a, float b)
{
    double x = nw_rz_in(a), y = nw_rz_in(b), q = x / y;
    double r = fma(q, y, -x); /* > 0 past x */
    return nw_rz_out(q, isfinite(q) && isfinite(y) && r != 0.0 && (r > 0.0) == (x > 0.0));
}

float nw_rz_sqrt(float x)
{
    double v = nw_rz_in(x), q = sqrt(v);
    return nw_rz_out(q, q > 0.0 && isfinite(q) && fma(q, q, -v) > 0.0);
}

float nw_rz_s32(int32_t a)
{
    return nw_rz_out((double)a, 0);
}

float nw_rz_u32(uint32_t a)
{
    return nw_rz_out((double)a, 0);
}

#ifdef __wasm_simd128__
static inline v128_t nw_rz_odd4(v128_t v)
{
    v128_t bits = wasm_v128_and(v, wasm_i32x4_splat(0x7FFFFFFF));
    return wasm_v128_and(wasm_u32x4_ge(wasm_i32x4_sub(bits, wasm_i32x4_splat(0x01000000)), wasm_i32x4_splat(0x7D800000)),
                         wasm_i32x4_ne(bits, wasm_i32x4_splat(0)));
}

/* nw_rz_mul and nw_rz_add of four, right where no lane of the operands and the results is odd. */
static inline v128_t nw_rz_mul4(v128_t a, v128_t b)
{
    const v128_t keep = wasm_i64x2_splat(~INT64_C(0x1FFFFFFF));
    v128_t lo = wasm_f64x2_mul(wasm_f64x2_promote_low_f32x4(a), b);
    v128_t hi = wasm_f64x2_mul(wasm_f64x2_promote_low_f32x4(wasm_i64x2_shuffle(a, a, 1, 1)), b);
    lo = wasm_f32x4_demote_f64x2_zero(wasm_v128_and(lo, keep));
    hi = wasm_f32x4_demote_f64x2_zero(wasm_v128_and(hi, keep));
    return wasm_i64x2_shuffle(lo, hi, 0, 2);
}

static inline v128_t nw_rz_add4(v128_t a, v128_t b)
{
    v128_t s = wasm_f32x4_add(a, b), v = wasm_f32x4_sub(s, a);
    v128_t err = wasm_f32x4_add(wasm_f32x4_sub(a, wasm_f32x4_sub(s, v)), wasm_f32x4_sub(b, v));
    v128_t past = wasm_v128_and(wasm_i32x4_shr(wasm_v128_xor(s, err), 31), wasm_f32x4_ne(err, wasm_f32x4_splat(0.0f)));
    return wasm_i32x4_add(s, past);
}

void nw_rz_combine(float d[4], const float m[][4], const float *k, int n)
{
    v128_t sum = wasm_i32x4_splat(0), odd = sum;
    for (int i = 0; i < n; i++) {
        v128_t row = wasm_v128_load(m[i]), by = wasm_v128_load32_splat(&k[i]);
        v128_t part = nw_rz_mul4(row, wasm_f64x2_promote_low_f32x4(by));
        sum = i ? nw_rz_add4(sum, part) : part;
        odd = wasm_v128_or(odd, wasm_v128_or(wasm_v128_or(nw_rz_odd4(row), nw_rz_odd4(by)),
                                             wasm_v128_or(nw_rz_odd4(part), nw_rz_odd4(sum))));
    }
    if (!wasm_v128_any_true(odd)) {
        wasm_v128_store(d, sum);
        return;
    }
    for (int j = 0; j < 4; j++) {
        float s = nw_rz_mul(m[0][j], k[0]);
        for (int i = 1; i < n; i++) {
            s = nw_rz_add(s, nw_rz_mul(m[i][j], k[i]));
        }
        d[j] = s;
    }
}
#endif
#endif
