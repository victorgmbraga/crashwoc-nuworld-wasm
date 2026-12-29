/* Needs a current GL context (src/gfx/gl.h). */
#ifndef NUWORLD_GFX_VU_H
#define NUWORLD_GFX_VU_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "gfx/mtl.h"
#include "gfx/tex.h"

/* How game textures are filtered; render targets and depth CLUTs keep the GS's. */
typedef enum NwTexFilter {
    NW_FILTER_RETAIL, /* the GS's, per material: TEX1 MMAG and MMIN */
    NW_FILTER_NEAREST,
    NW_FILTER_BILINEAR,
    NW_FILTERS
} NwTexFilter;

/* tri runs tric's code; water, wateruv, triglass and sknglass read the frame copy at each vertex's pixel. */
typedef enum NwVuProgram {
    NW_VU_TRIC,
    NW_VU_TRICU,
    NW_VU_TRICA,
    NW_VU_TRICDV,
    NW_VU_FACEON,
    NW_VU_FACEY,
    NW_VU_SKIN,
    NW_VU_TRIXUV,
    NW_VU_SKINXUV,
    NW_VU_PTL,
    NW_VU_WATER,
    NW_VU_WATERUV,
    NW_VU_TRIGLASS,
    NW_VU_SKNGLASS,
    NW_VU_PTL_GENERAL, /* general particle filtering; PTL specializes power-of-two bilinear textures without mipmaps */
    NW_VU_GEM,         /* [video] gems (gfx/gem.h): a tric geom in world space, shaded as cut stone or metal */
    NW_VU_SKNGEM,      /* the same for a skin geom */
    NW_VU_PROGRAMS
} NwVuProgram;

/* lv: VF01-04 (local x screen); sprite: faceon/facey/ptl corner scale; GS xy = gl_FragCoord.xy * frag.xy + frag.zw */
typedef struct NwVuObject {
    float lv[16];
    float ambient[4];
    float lightdir[3][4];
    float lightcol[3][4];
    float uv[4][4];
    float sprite[4];
    float frag[4];
} NwVuObject;

typedef struct NwVuSpriteVertex {
    float pos[4];
    float tex[4];
    uint8_t col[4];
} NwVuSpriteVertex;

/* Lit streams: VU 0x0C-0x12 lights in world space; specular/fx streams: a UV matrix at 0x0C-0x0F, offset in row 3. */
typedef struct NwLights {
    float dir[3][3];
    float col[3][3];
    float ambient[3];
    float uv[4][4];
} NwLights;

/* rgba: RGBA8UI, GS bytes with the palette applied; index: R8UI for a draw under another texture's CLUT (256x1
   RGBA8UI), or a surface (RGBA8: alpha / 128, GS row y at height - 1 - y). */
typedef struct NwVuTexture {
    unsigned int index, clut;
    bool tcc; /* TEX0.TCC */
    bool surface;
    bool filtered;
    unsigned int rgba;
    uint8_t alpha_min, alpha_max; /* rgba's, across its mip levels */
    bool power_of_two;
    uint8_t sampler; /* GL 2.1: the filter and wrap its GL texture has, 0 none yet */
} NwVuTexture;

/* Read in place of the texture or its alpha; clear: 0 none, 1 NuLightFogClear's, 2 a spot light's, then its two Z. */
typedef struct NwVuZClut {
    unsigned int depth, clut;
    uint32_t shift, base, far, near;
    uint32_t clear[3];
    bool alpha;
    uint8_t ad;
} NwVuZClut;

/* diffuse is VU 0x13 (x128); tex NULL or 0 and zclut NULL mean none; dst NULL: GL's blend. */
typedef struct NwVuMaterial {
    float diffuse[4];
    float uvoff[4]; /* VU 0x14 u, v; the STROW row u, v (x4096) when the geom unpacks its texcoords under STMOD 1 */
    float vu[8];    /* VU 0x14-0x15 as the material uploads them (numtl_s.vuattr) */
    const NwVuTexture *tex;
    NwMtlState state;
    const NwVuZClut *zclut;
    const NwVuTexture *dst;
    const uint8_t *alphas; /* the least and the greatest vertex alpha; NULL: unknown */
#ifdef NW_GL21
    uint8_t alpha_min;      /* no vertex colour's alpha is less; 0 when it is not known */
    const float (*box)[3];  /* the least and the most x, y, z of the vertices; NULL not known */
#endif
} NwVuMaterial;

/* Floats the vertex programs read by index: a texture buffer, or a 2D texture where the driver's buffers are small. */
typedef enum NwVuTexelUnit {
    NW_VU_POOL = 3, /* joint palettes, a matrix as its four rows */
    NW_VU_WEIGHTS,  /* blend-shape weights, one float a texel, the others four */
    NW_VU_DELTAS,
} NwVuTexelUnit;

typedef struct NwVuTexels {
    unsigned int buffer, tex;
    int rows; /* in a browser: the texture's */
} NwVuTexels;

/* Leaves them bound to their unit. */
void nw_vu_texels(NwVuTexels *t, NwVuTexelUnit unit, const float *data, uint32_t count, bool stream);
void nw_vu_texels_bind(const NwVuTexels *t, NwVuTexelUnit unit);
void nw_vu_texels_free(NwVuTexels *t);
/* Before nw_vu_init: treats the driver's texture buffers as no larger than this many texels; 0: as they are. */
void nw_vu_texel_limit(int texels);

/* Also in a new context, whose old programs went with the lost one. */
bool nw_vu_init(void);
void nw_vu_shutdown(void);
/* After GL calls of others that change what a draw sets. */
void nw_vu_dirty(void);
/* Off: every draw in the general program with all its passes, for the same picture. */
void nw_vu_shortcuts(bool on);
NwVuProgram nw_vu_program(const char *package);
#ifdef NW_GL21
bool nw_vu21_draws(NwVuProgram program);
/* A posed skin's vertex: x, y, z, the normal's x; u, v, the normal's y, z, all x4096 as a mesh's. */
typedef struct NwVu21SkinVertex {
    float pos[4], tex[4];
} NwVu21SkinVertex;
struct NwVifSkin;
void nw_vu21_pose(NwVu21SkinVertex *out, const struct NwVifSkin *s, const float (*joints)[16], const float *weights,
                  uint32_t nweights);
/* Into the array buffer that is bound, from the byte offset on. */
typedef enum NwVu21Fog {
    NW_VU21_FOG_NONE,
    NW_VU21_FOG_DEPTH,
    NW_VU21_FOG_FARTHEST, /* the share of the far end, whatever the depth */
} NwVu21Fog;
void nw_vu21_fog_table(const uint8_t table[256][4], const float depth[2]);
void nw_vu21_fog(NwVu21Fog fog);
/* After the last draw: leaves no state that other programs would not expect. */
void nw_vu21_end(void);
void nw_vu21_skin_attribs(size_t offset);
#endif
/* MSCAL 0x302: skin in tri, skinxuv in xformuv, sknglass in glass; NW_VU_PROGRAMS for the other packages. */
NwVuProgram nw_vu_skin_program(const char *package);
/* Palette and weights on texture units 3 and 4, the geom's deltas on unit 5. */
void nw_vu_skin(uint32_t joints, uint32_t weights, uint32_t nweights);
void nw_vu_silhouette(bool skin, const float lv[16], uint32_t joints);
/* water's and wateruv's VU 0x1B2-0x1D1: the 32 waves a vertex picks by its normal's y, until the next table. */
void nw_vu_waves(const float waves[32][4]);
/* ptl's VU 0x3C-0xBF: the effect list as NwPtlList holds it. */
void nw_vu_ptl(const uint32_t image[132][4]);
NwVuProgram nw_vu_particle_program(const NwVuTexture *texture, const NwMtlState *state);
/* One particle per instance, from the byte offset on. */
void nw_vu_ptl_attribs(size_t offset);
/* vu1init and clipinit alike (src/gfx/vu1init.c), unlit: the GPU clips, so clip and trivclip need no counterpart. */
void nw_vu1init(NwVuObject *o, const float local[16], const float view[16]);
/* Lit streams (mode 1): directions dotted with the local matrix's normalised rows, colours with w 0. */
void nw_vu1init_lights(NwVuObject *o, const float local[16], const NwLights *l);
/* Specular or fx streams (mode 4): the first three rows into the object's space, the offset as it is. */
void nw_vu1init_uv(NwVuObject *o, const float local[16], const NwLights *l);
/* Row-major as lv; cam: right, up, forward; kind and role as gfx/gem.h; panel: drawn by a menu or the HUD. */
typedef struct NwVuGem {
    float world[16], vp[16];
    float eye[3], cam[9], tint[3];
    int kind, role, panel;
    int viewport[4];
} NwVuGem;
void nw_vu_gem(const NwVuGem *g);
/* tex on a texture unit, 0 for none; after binding one past it, nw_vu_unbound. */
void nw_vu_unit(uint32_t unit, unsigned int tex);
void nw_vu_unbound(void);
/* Returns the passes its alpha test draws the triangles in; those below are of the last program used. */
uint32_t nw_vu_use(NwVuProgram program, const NwVuObject *o, const NwVuMaterial *m, NwMtlPass pass[2]);
/* Whether the target keeps the alpha the passes write (a PSMCT24 frame does not). */
void nw_vu_alpha_writes(bool on);
void nw_vu_filter(NwTexFilter filter);
void nw_vu_pass(const NwVuMaterial *m, const NwMtlPass *pass);
void nw_vu_texture(NwVuTexture *tex, const NwTex *t);
void nw_vu_texture_free(NwVuTexture *tex);
/* Makes its indices for another CLUT; false without a palette. */
bool nw_vu_texture_index(NwVuTexture *tex, const NwTex *t);
void nw_vu_attribs(void);
void nw_vu_sprite_attribs(void);
void nw_vu_skin_attribs(void);

#endif
