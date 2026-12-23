#include <math.h>

#include "vu0.h"

#include "nu_port.h"
#include "port/wide.h"

static struct numtx_s nw_clip_vpc, nw_clip_sci;

/* xs scales clip x: nw_wide.k gives retail's 4:3 frustum under a wider view. */
static inline unsigned nw_clip_flags(const float p[4], float xs)
{
    float x = p[0] * xs, w = fabsf(p[3]);
    return (unsigned)(x > w) | (unsigned)(x < -w) << 1 | (unsigned)(p[1] > w) << 2 | (unsigned)(p[1] < -w) << 3 |
           (unsigned)(p[2] > w) << 4 | (unsigned)(p[2] < -w) << 5;
}

/* The box's planes times the matrix's rows, which its corners share */
typedef struct {
    float at[3][3][4];
    const float *last;
} NwClipBox;

static void nw_clip_box(NwClipBox *b, const struct numtx_s *m, const float at[3][3])
{
    const float (*r)[4] = (const float (*)[4])m;
    for (int axis = 0; axis < 3; axis++) {
        for (int k = 0; k < 3; k++) {
            for (int i = 0; i < 4; i++) {
                b->at[axis][k][i] = r[axis][i] * at[axis][k];
            }
        }
    }
    b->last = r[3];
}

static inline void nw_clip_corner(float p[4], const NwClipBox *b, int x, int y, int z)
{
    for (int i = 0; i < 4; i++) {
        p[i] = b->at[0][x][i] + b->at[1][y][i] + b->at[2][z][i] + b->last[i];
    }
}

void NuCameraInitClipTestVU0(struct numtx_s *vpc, struct numtx_s *scissor, struct numtx_s *wm)
{
    nw_wide_clip_mtx(wm);
    if (vpc) {
        if (wm) {
            nw_vu0_mtx_mul(&nw_clip_vpc, wm, vpc);
        } else {
            nw_clip_vpc = *vpc;
        }
    }
    if (scissor) {
        if (wm) {
            nw_vu0_mtx_mul(&nw_clip_sci, wm, scissor);
        } else {
            nw_clip_sci = *scissor;
        }
    }
}

int NuCameraClipTestExtentsVU0(struct nuvec_s *min, struct nuvec_s *max)
{
    /* Each axis: min, min + (max - min) as the VU0 code gets it, and max, which only the last corner takes */
    const float at[3][3] = { { min->x, min->x + (max->x - min->x), max->x },
                             { min->y, min->y + (max->y - min->y), max->y },
                             { min->z, min->z + (max->z - min->z), max->z } };
    unsigned all = 0x3F, any = 0, retail = 0x3F;
    NwClipBox vpc, sci;
    nw_clip_box(&vpc, &nw_clip_vpc, at);
    nw_clip_box(&sci, &nw_clip_sci, at);
    for (int i = 0; i < 8; i++) {
        int x = i == 7 ? 2 : i & 1, y = i == 7 ? 2 : i >> 1 & 1, z = i == 7 ? 2 : i >> 2;
        float p[4], q[4];
        nw_clip_corner(p, &vpc, x, y, z);
        nw_clip_corner(q, &sci, x, y, z);
        all &= nw_clip_flags(p, 1.0f);
        any |= nw_clip_flags(q, 1.0f);
        retail &= nw_clip_flags(p, nw_wide.k);
    }
    nw_wide_clip(retail == 0);
    if (nw_wide_unseen(retail == 0)) {
        return 0x3F3F; /* as if outside */
    }
    return (int)(any << 8 | all);
}
