/* The VU0's float operations, compiled as src/hle's VU0 files are: tools/softdouble.py goes by the name. */
#include "fpops.h"

#include <math.h>

#include "hle/vu0.h"

void NuMtxMulVU0(struct numtx_s *dst, struct numtx_s *a, struct numtx_s *b);

float NuTrigTable[65536];

static float nw_fpop_vector(const NwFpIn *in, int which)
{
    struct numtx_s m, n, r;
    float v[4];
    for (int i = 0; i < 16; i++) {
        (&m._00)[i] = i % 3 == 0 ? in->a : i % 3 == 1 ? in->b : in->c;
        (&n._00)[i] = (float)(i - 7) * in->c + in->a;
    }
    if (which == 2) {
        NuMtxMulVU0(&r, &m, &n);
        return r._00 + r._11 * r._22 + r._33;
    }
    if (which == 1) {
        nw_vu0_rotate(v, &m, in->b, in->c, in->a);
    } else {
        nw_vu0_xform(v, &m, in->b, in->c, in->a, 1.0f);
    }
    return v[0] + v[1] * v[2] + v[3];
}

NW_FPOP(nw_fpop_add, nw_fpops_f32, a + b)
NW_FPOP(nw_fpop_sub, nw_fpops_f32, a - b)
NW_FPOP(nw_fpop_mul, nw_fpops_f32, a * b)
NW_FPOP(nw_fpop_div, nw_fpops_f32, a / b)
NW_FPOP(nw_fpop_to_s32, (uint64_t), (int32_t)a)
NW_FPOP(nw_fpop_to_u16, (uint64_t), (uint16_t)a)
NW_FPOP(nw_fpop_fmin, nw_fpops_f32, fminf(a, b))
NW_FPOP(nw_fpop_fmax, nw_fpops_f32, fmaxf(a, b))
NW_FPOP(nw_fpop_sqrt, nw_fpops_f32, sqrtf(a))
NW_FPOP(nw_fpop_xform, nw_fpops_f32, nw_fpop_vector(in + k, 0))
NW_FPOP(nw_fpop_rotate, nw_fpops_f32, nw_fpop_vector(in + k, 1))
NW_FPOP(nw_fpop_mtx_mul, nw_fpops_f32, nw_fpop_vector(in + k, 2))

const NwFpOp nw_fpops_vu0[] = {
    { "a + b", nw_fpop_add, NW_FP_F32_FREE, 0x549c5373 },
    { "a - b", nw_fpop_sub, NW_FP_F32_FREE, 0x7a6dc3f2 },
    { "a * b", nw_fpop_mul, NW_FP_F32_FREE, 0x0258f142 },
    { "a / b", nw_fpop_div, NW_FP_F32_FREE, 0xa2e6453d },
    { "(int32_t)a", nw_fpop_to_s32, NW_FP_INT, 0x09e5f4f9 },
    { "(uint16_t)a", nw_fpop_to_u16, NW_FP_INT, 0x3c2b8b8f },
    { "fminf(a, b)", nw_fpop_fmin, NW_FP_F32, 0xdd78263d },
    { "fmaxf(a, b)", nw_fpop_fmax, NW_FP_F32, 0xb69bd18c },
    { "sqrtf(a)", nw_fpop_sqrt, NW_FP_F32, 0xe236e904 },
    { "nw_vu0_xform", nw_fpop_xform, NW_FP_F32_FREE, 0x1806be64 },
    { "nw_vu0_rotate", nw_fpop_rotate, NW_FP_F32_FREE, 0xa588f811 },
    { "NuMtxMulVU0", nw_fpop_mtx_mul, NW_FP_F32_FREE, 0xacf85679 },
};
const int nw_fpops_vu0_count = sizeof(nw_fpops_vu0) / sizeof(nw_fpops_vu0[0]);
