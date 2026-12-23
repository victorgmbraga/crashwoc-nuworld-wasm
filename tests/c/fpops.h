#ifndef NUWORLD_TESTS_FPOPS_H
#define NUWORLD_TESTS_FPOPS_H

#include <stdint.h>
#include <string.h>

typedef struct NwFpIn {
    float a, b, c;
    double x, y;
    int64_t i;
} NwFpIn;

typedef enum NwFpKind {
    NW_FP_F32,
    NW_FP_F64,
    NW_FP_INT,
    NW_FP_F32_FREE, /* a new NaN's sign is the processor's */
    NW_FP_F32_PICK, /* so is whether a denormal it picks stays or becomes 0 */
    NW_FP_F64_PICK,
} NwFpKind;

typedef struct NwFpOp {
    const char *name;
    void (*run)(const NwFpIn *in, uint64_t *out, int n);
    NwFpKind kind;
    uint32_t expected;
} NwFpOp;

extern const NwFpOp nw_fpops[], nw_fpops_vu0[];
extern const int nw_fpops_count, nw_fpops_vu0_count;

static inline uint64_t nw_fpops_f32(float f)
{
    uint32_t u;
    memcpy(&u, &f, sizeof(u));
    return u;
}

static inline uint64_t nw_fpops_f64(double d)
{
    uint64_t u;
    memcpy(&u, &d, sizeof(u));
    return u;
}

#define NW_FPOP(fn, wrap, expr) \
    static void fn(const NwFpIn *in, uint64_t *out, int n) \
    { \
        for (int k = 0; k < n; k++) { \
            float a = in[k].a, b = in[k].b, c = in[k].c; \
            double x = in[k].x, y = in[k].y; \
            int64_t i = in[k].i; \
            (void)a, (void)b, (void)c, (void)x, (void)y, (void)i; \
            out[k] = wrap(expr); \
        } \
    }

#endif
