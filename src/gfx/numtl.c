/* nu3d/numtl override (port/units.toml): material state kept for the renderer instead of retail's DMA packet. */
#include <stddef.h>
#include <string.h>

#include "gfx/rndr.h"
#include "nu3d/numtl.h"
#include "nu3d/nustream.h"
#include "nu3d/nutex.h"
#include "port/nw_newlib.h"

extern struct nutexslot_s *tinfo;
#define TexList tinfo
extern int numtl_force_mipmap;
extern int sys_mm_k;
extern int sys_mm_l;
extern struct rndrstream_s *rndrstream_mtl_sort;
extern int gs_top;
extern float NuTrigTable[];

_Static_assert(sizeof(NwStateBlock) <= sizeof(((struct numtl_s *)0)->sbdata), "the state block fits sbdata");

/* keep leaves the VU 0x14-0x15 words (NuMtlAnimate's offset); the row is zeroed either way, as retail's STROW. */
int CreateStateBlock(struct numtl_s *mtl, int keep)
{
    NwStateBlock *sb = (NwStateBlock *)mtl->sbdata;
    uint32_t attrib[2];
    memcpy(attrib, &mtl->attrib, sizeof(attrib));
    int k = numtl_force_mipmap ? sys_mm_k : mtl->K;
    int l = numtl_force_mipmap ? sys_mm_l : mtl->L;
    uint32_t levels = mtl->tid > 0 ? TexList[mtl->tid - 1].ps2tex.mipcount : 0;
    sb->gs = nw_mtl_state(attrib, (int16_t)k, (uint8_t)l, levels);
    sb->diffuse[0] = mtl->diffuse.r * 128.0f;
    sb->diffuse[1] = mtl->diffuse.g * 128.0f;
    sb->diffuse[2] = mtl->diffuse.b * 128.0f;
    sb->diffuse[3] = mtl->alpha * 128.0f;
    if (!keep) {
        memset(sb->vuattr, 0, 8 * sizeof(uint32_t));
    }
    memset(sb->vuattr + 8, 0, 5 * sizeof(uint32_t));
    mtl->vuattr.u32 = sb->vuattr;
    return 1;
}

const NwStateBlock *nw_rndr_state(const struct numtl_s *mtl)
{
    return (const NwStateBlock *)mtl->sbdata;
}

/* The list as it was last walked: only a hint of what comes next, for the memory to be there by then. */
#define NW_MTL_AHEAD 6
static struct numtl_s *nw_mtl_walk[4096];

static inline void nw_mtl_ahead(struct numtl_s *mtl, int i, size_t first, size_t second)
{
    if (i < (int)(sizeof(nw_mtl_walk) / sizeof(nw_mtl_walk[0])) - NW_MTL_AHEAD) {
        const char *next = (const char *)nw_mtl_walk[i + NW_MTL_AHEAD];
        __builtin_prefetch((const void *)((uintptr_t)next + first));
        __builtin_prefetch((const void *)((uintptr_t)next + second));
        if (nw_mtl_walk[i] != mtl) {
            nw_mtl_walk[i] = mtl;
        }
    }
}

void NuMtlBuildRenderList(void)
{
    int i = 0;
    for (struct numtl_s *mtl = NuMtlIterate(1); mtl; mtl = mtl->snext) {
        nw_mtl_ahead(mtl, i++, offsetof(struct numtl_s, rs), offsetof(struct numtl_s, snext));
        struct rndrstream_s *rs = &mtl->rs;
        if (!rs->t_base.voidptr && !rs->base.voidptr && !rs->ptr.voidptr && !rs->t_ptr.voidptr && rs->mtl == mtl &&
            rs->gs_ptr == (unsigned int)gs_top && rs->local_mtx_id == -2 && rs->view_mtx_id == -2 && rs->scissor_id == -2 &&
            !rs->misc_addr.voidptr && rs->tid == 0 && rs->xyoffset_id == -2) {
            continue; /* as the reset leaves it: most are not drawn in a frame */
        }
        nw_rndr_splice(rndrstream_mtl_sort, rs);
        NuRndrStreamResetStream(rs, 1);
        rs->mtl = mtl;
    }
}

static void nw_mtl_scroll(struct numtl_s *mtl, int axis, int mode, float *d, float s, float dt, float sinetime)
{
    float x;
    switch (mode) {
    case 1:
        x = *d;
        break;
    case 2:
        *d += s * dt;
        *d = *d - floor(*d);
        x = *d;
        break;
    case 3:
        x = NuTrigTable[(int)(sinetime * s * 65536.0f) & 0xFFFF] * *d;
        break;
    case 4:
        x = NuTrigTable[((int)(sinetime * s * 65536.0f) + 0x4000) & 0xFFFF] * *d;
        break;
    default:
        return;
    }
    mtl->vuattr.f32[axis] = x;
    mtl->vuattr.s32[9 + axis] = x * 4096.0f;
}

/* Retail's, with the walk's hint. */
void NuMtlAnimate(float dt)
{
    static float sinetime = 0.0f;
    int i = 0;

    sinetime += dt;
    for (struct numtl_s *mtl = NuMtlIterate(1); mtl; mtl = mtl->snext) {
        nw_mtl_ahead(mtl, i++, offsetof(struct numtl_s, du), offsetof(struct numtl_s, snext));
        if (mtl->uanmmode) {
            nw_mtl_scroll(mtl, 0, mtl->uanmmode, &mtl->du, mtl->su, dt, sinetime);
        }
        if (mtl->vanmmode) {
            nw_mtl_scroll(mtl, 1, mtl->vanmmode, &mtl->dv, mtl->sv, dt, sinetime);
        }
    }
}
