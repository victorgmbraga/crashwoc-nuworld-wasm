#include "gameplay/menupaint.h"

#include <math.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "nu_port.h"
#include "nu_types.h"
#include "game/creature.h"
#include "game/gametypes.h"
#include "gameplay/menupics.h"
#include "gameplay/menutheme.h"
#include "gameplay/nativemenu.h"
#include "gfx/interp.h"
#include "gfx/rndr.h"
#include "nu3d/nucamera.h"
#include "nu3d/nugobj.h"
#include "nu3d/nuhgobj.h"
#include "nu3d/numtl.h"
#include "nu3d/nustream.h"
#include "nu3d/nutex.h"
#include "nu3d/nuvport.h"
#include "numath/numtx.h"
#include "port/font3d.h"
#include "port/text3d.h"
#include "port/wide.h"

/* Declared by no header. */
extern struct objtab_s ObjTab[201];
extern struct nucamera_s *pNuCam;
extern float PANEL3DMULX, PANEL3DMULY;
extern struct numtl_s *nurndr_forced_mtl;
extern s32 pause_rndr_on, pause_rt;
void NuRndrFlush(int flags);
void NuRndrRectUV2di(int x, int y, int width, int height, float u0, float v0, float u1, float v1, int colour,
                     struct numtl_s *mtl);
void NuHGobjEval(struct NUHGOBJ_s *hobj, int njanims, struct NUJOINTANIM_s *janim, struct numtx_s *mtx_array);
int NuHGobjRndrMtxDwa(struct NUHGOBJ_s *hobj, struct numtx_s *wm, int nlayers, short *layer, struct numtx_s *mtx_array,
                      float **dwa);
void Text3D(char *txt, f32 x, f32 y, f32 z, f32 scalex, f32 scaley, f32 scalez, s32 align, s32 colour);
s32 DrawPanel3DObject(s32 object, f32 x, f32 y, f32 z, f32 scalex, f32 scaley, f32 scalez, u16 xrot, u16 yrot,
                      u16 zrot, struct nugscn_s *scn, struct nuspecial_s *obj, s32 rot);

#define NW_PLATE_DEPTH 1.1f
#define NW_LETTER_DEPTH 1.0f
#define NW_MODEL_DEPTH 0.98f
#define NW_GLOW_DEPTH 1.04f
#define NW_OVER_DEPTH 0.8f
#define NW_PLATE_PRI 0x7E00
#define NW_PICTURES 8
#define NW_TEXT_LEFT 2
#define NW_FONT_PX 90.0f
#define NW_CELL_PX 48.0f
#define NW_TURN_TICKS NW_HZ(100, 120)

static const struct {
    int16_t model, glow;
    float scale, up;
    uint32_t dark;
} nw_menupaint_models[] = {
    { -1, -1, 0.111f, 0.1f, 0x323949 },
    { NW_MODEL_CRYSTAL, 0x84, 0.094f, 0.127f, 0x44184A },
    { NW_MODEL_CRATE_GEM, 0x88, 0.156f, -0.064f, 0x323949 },
    { NW_MODEL_GEM_CLEAR, 0x89, 0.156f, -0.035f, 0x323949 },
    { NW_MODEL_GEM_RED, 0x8A, 0.14f, 0.022f, 0x4A1418 },
    { NW_MODEL_GEM_GREEN, 0x8B, 0.126f, -0.047f, 0x123A1C },
    { NW_MODEL_GEM_BLUE, 0x8C, 0.118f, 0.015f, 0x16265E },
    { NW_MODEL_GEM_YELLOW, 0x8D, 0.157f, -0.083f, 0x3E320E },
    { NW_MODEL_GEM_PURPLE, 0x8E, 0.155f, -0.054f, 0x3A184E },
    { NW_MODEL_WUMPA, -1, 0.2f, 0.0f, 0 },
    { NW_MODEL_RELIC_PLATINUM, 0x85, 0.111f, 0.1f, 0x323949 },
    { NW_MODEL_RELIC_GOLD, 0x86, 0.111f, 0.1f, 0x3E320E },
    { NW_MODEL_RELIC_SAPPHIRE, 0x87, 0.111f, 0.1f, 0x16265E },
};

typedef enum NwStage { NW_STAGE_WHOLE, NW_STAGE_FIRST, NW_STAGE_GLOW } NwStage;

static const NwLights nw_menupaint_lamp = {
    .dir = { { -0.5f, 0.6f, -0.6f } }, .col = { { 0.6f, 0.6f, 0.6f } }, .ambient = { 0.7f, 0.7f, 0.7f },
};

static struct numtl_s *nw_menupaint_mtl[NW_LAYER_COUNT], *nw_menupaint_dark[SDL_arraysize(nw_menupaint_models)];
static struct numtl_s *nw_menupaint_picture, *nw_menupaint_behind;
static struct numtl_s *nw_menupaint_pictures[NW_PICTURES];
static int nw_menupaint_shown, nw_menupaint_kept = 640;
static SDL_AtomicInt nw_menupaint_scaled = { 1 };

void nw_menupaint_scale(int scale)
{
    SDL_SetAtomicInt(&nw_menupaint_scaled, scale);
}

void nw_menupaint_release(void)
{
    SDL_zeroa(nw_menupaint_pictures);
    SDL_zeroa(nw_menupaint_mtl);
    SDL_zeroa(nw_menupaint_dark);
    nw_menupaint_picture = NULL;
    nw_menupaint_behind = NULL;
}

float nw_menupaint_width(void)
{
    return NW_PAINT_HEIGHT * (4.0f / 3.0f) * nw_wide.k;
}

float nw_menupaint_letters(const char *text, bool raw)
{
    char game[128];
    if (!raw) {
        if (!nw_text3d_encode(text, game, sizeof(game))) {
            return 0.0f;
        }
        text = game;
    }
    return nw_font3d_measure(text, 10.0f);
}

static struct numtl_s *nw_menupaint_plate(int layer, int tid)
{
    struct numtl_s *mtl = NuMtlCreate(1);
    mtl->diffuse.r = 1.0f;
    mtl->diffuse.g = 1.0f;
    mtl->diffuse.b = 1.0f;
    mtl->alpha = 0.999f;
    mtl->attrib.cull = 2;
    mtl->attrib.zmode = 1; /* tested, not written */
    mtl->attrib.alpha = 1;
    mtl->attrib.lighting = 2;
    mtl->attrib.colour = 1;
    mtl->sort_pri = NW_PLATE_PRI + layer;
    mtl->tid = tid;
    NuMtlUpdate(mtl);
    return mtl;
}

static struct numtl_s *nw_menupaint_material(int layer)
{
    static uint8_t abgr[2 * 2 * 4];
    if (!nw_menupaint_mtl[layer]) {
        memset(abgr, 0xFF, sizeof(abgr));
        struct nutex_s tex = { 3, 2, 2, 1, abgr, NULL };
        nw_menupaint_mtl[layer] = nw_menupaint_plate(layer, NuTexCreate(&tex));
    }
    return nw_menupaint_mtl[layer];
}

/* world units at depth 1 */
static float nw_menupaint_px(void)
{
    return tanf(pNuCam->fov * 0.5f) / (NW_PAINT_HEIGHT * 0.5f);
}

static struct nucolour_s nw_menupaint_colour(uint32_t rgba, float alpha)
{
    uint32_t c[4];
    for (int i = 0; i < 4; i++) {
        c[i] = rgba >> (24 - 8 * i) & 0xFF;
    }
    return (struct nucolour_s){ c[0], c[1], c[2], (unsigned)((float)c[3] * alpha * (128.0f / 255.0f) + 0.5f) };
}

static void nw_menupaint_strip(struct numtl_s *mtl, const NwPaintItem *i, float x, float y, float px, float depth,
                               const struct nucolour_s colour[4], float u, float t)
{
    struct nuvtx_tc1_s v[4];
    struct nuvec_s s = { i->w * 0.5f * px * NW_PLATE_DEPTH, i->h * 0.5f * px * NW_PLATE_DEPTH, 1.0f };
    struct numtx_s m;
    memset(v, 0, sizeof(v));
    for (int k = 0; k < 4; k++) {
        v[k].pnt.x = k & 1 ? 1.0f : -1.0f;
        v[k].pnt.y = k & 2 ? -1.0f : 1.0f;
        v[k].rgba = colour[k];
        v[k].tc[0] = 0.5f + v[k].pnt.x * u;
        v[k].tc[1] = 0.5f - v[k].pnt.y * t;
    }
    NuMtxSetScale(&m, &s);
    m._30 = x * NW_PLATE_DEPTH;
    m._31 = y * NW_PLATE_DEPTH;
    m._32 = NW_PLATE_DEPTH * depth;
    NuRndrStreamAddMtl(&mtl->rs, mtl);
    nw_rndr_strip(v, 4, &m, &mtl->rs);
}

static void nw_menupaint_rect(const NwPaintItem *i, float x, float y, float px, float depth, float alpha)
{
    struct nucolour_s colour[4];
    for (int k = 0; k < 4; k++) {
        colour[k] = nw_menupaint_colour(i->rgba[k], alpha);
    }
    nw_menupaint_strip(nw_menupaint_material(i->layer), i, x, y, px, depth, colour, 0.0f, 0.0f);
}

static struct numtl_s *nw_menupaint_picture_mtl(int n, int tid, float texels, float depth)
{
    struct numtl_s *mtl = nw_menupaint_pictures[n];
    const float gs = (float)nw_wide_width() * (float)SDL_GetAtomicInt(&nw_menupaint_scaled) / nw_menupaint_width();
    const short k = (short)SDL_lroundf(SDL_logf(texels / gs / depth) / SDL_logf(2.0f) * 16.0f);
    if (!mtl) {
        mtl = nw_menupaint_pictures[n] = nw_menupaint_plate(NW_LAYER_PICTURE, tid);
        mtl->attrib.filter = 2;
        mtl->attrib.utc = mtl->attrib.vtc = 1;
    }
    mtl->tid = tid;
    mtl->K = k;
    NuMtlUpdate(mtl);
    return mtl;
}

static void nw_menupaint_picture_rect(const NwPaintItem *i, float x, float y, float px, float depth, float alpha)
{
    NwMenuPic pic;
    if (nw_menupaint_shown == NW_PICTURES || !nw_menupics_get(i->picture, &pic)) {
        return;
    }
    const float wide = (float)pic.width * i->h, high = (float)pic.height * i->w;
    const float u = 0.5f * SDL_min(high / wide, 1.0f), t = 0.5f * SDL_min(wide / high, 1.0f);
    struct nucolour_s colour = nw_menupaint_colour(i->rgba[0], alpha);
    colour.r = (colour.r + 1) / 2;
    colour.g = (colour.g + 1) / 2;
    colour.b = (colour.b + 1) / 2;
    const struct nucolour_s all[4] = { colour, colour, colour, colour };
    struct numtl_s *mtl = nw_menupaint_picture_mtl(nw_menupaint_shown++, pic.tid, (float)pic.width * u * 2.0f / i->w,
                                                   NW_PLATE_DEPTH * depth);
    nw_menupaint_strip(mtl, i, x, y, px, depth, all, u, t);
}

static void nw_menupaint_text(const NwPaintItem *i, float x, float y, float px, float depth, float front,
                              uint32_t tick)
{
    static const s32 colours[] = {
        [NW_TONE_TITLE] = 0, [NW_TONE_LABEL] = 2, [NW_TONE_SELECTED] = 0, [NW_TONE_TIME] = 4,
        [NW_TONE_WHITE] = NW_FONT3D_INK, [NW_TONE_DIM] = NW_FONT3D_DIM,
    };
    char text[sizeof(i->text)];
    if (i->raw) {
        SDL_strlcpy(text, i->text, sizeof(text));
    } else if (!nw_text3d_encode(i->text, text, sizeof(text))) {
        return;
    }
    const bool selected = i->tone == NW_TONE_SELECTED;
    s32 colour = selected && tick % NW_HZ(10, 12) >= NW_HZ(5, 6) ? 3 : colours[i->tone];
    uint32_t id = 2166136261u ^ i->slot;
    for (const char *c = text; *c; c++) {
        id = (id ^ (unsigned char)*c) * 16777619u;
    }
    float scale = i->size / NW_FONT_PX * front * (NW_CELL_PX * px / (0.1f * PANEL3DMULX));
    nw_font3d_identity(id ? id : 1);
    if (selected) {
        nw_menu_theme_scope(true);
    }
    Text3D(text, (x - i->w * 0.5f * front * px) / PANEL3DMULX, y / PANEL3DMULY, NW_LETTER_DEPTH * depth,
           scale * i->narrow, scale, scale, NW_TEXT_LEFT, colour);
    if (selected) {
        nw_menu_theme_scope(false);
    }
}

static size_t nw_menupaint_find(int model)
{
    size_t k = SDL_arraysize(nw_menupaint_models) - 1;
    while (k > 0 && nw_menupaint_models[k].model != model) {
        k--;
    }
    return k;
}

uint32_t nw_menupaint_unlit(int model)
{
    return nw_menupaint_models[nw_menupaint_find(model)].dark;
}

static struct numtl_s *nw_menupaint_shade(size_t k)
{
    if (!nw_menupaint_dark[k]) {
        const uint32_t rgb = nw_menupaint_models[k].dark;
        struct numtl_s *mtl = NuMtlCreate(1);
        mtl->diffuse.r = (float)(rgb >> 16) / 255.0f;
        mtl->diffuse.g = (float)(rgb >> 8 & 0xFF) / 255.0f;
        mtl->diffuse.b = (float)(rgb & 0xFF) / 255.0f;
        mtl->attrib.cull = 2;
        mtl->attrib.lighting = 0;
        mtl->attrib.colour = 1;
        NuMtlUpdate(mtl);
        nw_menupaint_dark[k] = mtl;
    }
    return nw_menupaint_dark[k];
}

static void nw_menupaint_character(int character, float x, float y, float z, float scale, u16 turn)
{
    static struct numtx_s joints[256];
    struct nuvec_s s = { scale, scale, scale };
    struct numtx_s m;
    if (CRemap[character] < 0) {
        return;
    }
    NuMtxSetScale(&m, &s);
    NuMtxRotateY(&m, turn);
    m._30 = x * PANEL3DMULX;
    m._31 = y * PANEL3DMULY;
    m._32 = z;
    NW_WIDE_HUD(&m);
    NuHGobjEval(CModel[CRemap[character]].obj, 0, NULL, joints);
    NuHGobjRndrMtxDwa(CModel[CRemap[character]].obj, &m, 1, NULL, joints, NULL);
}

static void nw_menupaint_object(int object, float x, float y, float z, float scale, u16 turn)
{
    const struct objtab_s *o = &ObjTab[object];
    DrawPanel3DObject(-1, x, y, z, scale, scale, scale, 0, turn, 0, o->obj.scene, o->obj.special, 1);
}

static void nw_menupaint_model(const NwPaintItem *i, float x, float y, float px, float depth, float front,
                               uint32_t tick, NwStage stage)
{
    const size_t k = nw_menupaint_find(i->model);
    const float s = nw_menupaint_models[k].scale * i->size * front * depth / 100.0f, z = NW_MODEL_DEPTH * depth;
    const u16 turn = i->dark ? 0 : (u16)(0u - (tick % NW_TURN_TICKS << 16) / NW_TURN_TICKS);
    const int object = i->model - NW_MODEL_OBJECT;
    x = x * NW_MODEL_DEPTH / PANEL3DMULX;
    y = (y - nw_menupaint_models[k].up * i->size * front * px) * NW_MODEL_DEPTH / PANEL3DMULY;
    if (!i->dark && nw_menupaint_models[k].glow >= 0) {
        const float far = stage == NW_STAGE_GLOW ? NW_GLOW_DEPTH / NW_MODEL_DEPTH : 1.0f;
        nw_menupaint_object(nw_menupaint_models[k].glow, x * far, y * far, z * far, s * far, 0);
    }
    if (!i->dark && stage == NW_STAGE_GLOW) {
        return;
    }
    const NwLights lights = nw_rndr_lights(&nw_menupaint_lamp);
    nurndr_forced_mtl = i->dark ? nw_menupaint_shade(k) : NULL;
    if (object >= 0) {
        nw_menupaint_object(object, x, y, z, s, turn);
    } else {
        nw_menupaint_character(i->model, x, y, z, s, turn);
    }
    nurndr_forced_mtl = NULL;
    nw_rndr_lights(&lights);
}

static struct numtl_s *nw_menupaint_flat(int zmode, bool clamp, int tid)
{
    struct numtl_s *mtl = NuMtlCreate(1);
    mtl->attrib.zmode = (unsigned)zmode;
    mtl->attrib.utc = clamp;
    mtl->attrib.vtc = clamp;
    mtl->attrib.filter = 1;
    mtl->attrib.lighting = 2;
    mtl->attrib.colour = 1;
    mtl->tid = tid;
    NuMtlUpdate(mtl);
    return mtl;
}

static void nw_menupaint_screen(struct numtl_s *mtl, float u0, float v0, float u1, float v1)
{
    const struct nuviewport_s *vp = NuVpGetCurrentViewport();
    NuRndrRectUV2di(NW_WIDE(0, nw_wide_vp_x()), 0, (int)vp->width, (int)vp->height, u0, v0, u1, v1, (int)0x80808080u,
                    mtl);
    NuRndrFlush(3);
}

void nw_menupaint_keep(void)
{
    nw_menupaint_kept = nw_wide_width();
    nw_rndr_keep();
}

float nw_menupaint_uv(int down, float at)
{
    const float was = (float)nw_menupaint_kept, now = (float)nw_wide_width(), part = down ? was / now : now / was;
    return nw_native_on() && part < 1.0f ? 0.5f + (at - 0.5f) * part : at;
}

/* what the glass of the won models shows */
static void nw_menupaint_sheen(void)
{
    static uint32_t rgba[8 * 8];
    if (!nw_menupaint_behind) {
        for (uint32_t k = 0; k < SDL_arraysize(rgba); k++) {
            rgba[k] = (k + k / 8) % 4 < 2 ? 0xC8D0E0FFu : 0x484C58FFu;
        }
        struct nutex_s tex = { 3, 8, 8, 1, rgba, NULL };
        nw_menupaint_behind = nw_menupaint_flat(3, false, NuTexCreate(&tex));
    }
    nw_menupaint_screen(nw_menupaint_behind, 0.0f, 0.0f, SDL_min(nw_menupaint_width() / 160.0f, 7.9f),
                        NW_PAINT_HEIGHT / 160.0f);
}

static void nw_menupaint_item(const NwPaint *p, const NwPaintItem *i, uint32_t tick, float behind, float front,
                              NwStage stage)
{
    static const char owner[3];
    const float depth = i->over ? NW_OVER_DEPTH : 1.0f, px = nw_menupaint_px() * depth;
    float x = (i->x + i->w * 0.5f - p->width * 0.5f) * px, y = (NW_PAINT_HEIGHT * 0.5f - i->y - i->h * 0.5f) * px;
    if (i->kind == NW_PAINT_TEXT) {
        nw_menupaint_text(i, x, y, px, depth, front, tick);
        return;
    }
    nw_interp_slot(&owner[i->kind == NW_PAINT_RECT ? 0 : stage == NW_STAGE_GLOW ? 2 : 1], i->slot);
    if (i->kind == NW_PAINT_RECT && i->layer == NW_LAYER_PICTURE) {
        nw_menupaint_picture_rect(i, x, y, px, depth, front);
    } else if (i->kind == NW_PAINT_RECT) {
        nw_menupaint_rect(i, x, y, px, depth, i->layer == NW_LAYER_BACK ? behind : front);
    } else {
        nw_menupaint_model(i, x, y, px, depth, front, tick, stage);
    }
    nw_interp_slot(NULL, 0);
}

static bool nw_menupaint_won(const NwPaint *p, uint32_t tick, float front)
{
    bool any = false;
    for (int k = 0; pause_rndr_on && front > 0.0f && k < p->n; k++) {
        const NwPaintItem *i = &p->item[k];
        if (i->kind == NW_PAINT_MODEL && !i->dark && !i->over) {
            if (!any) {
                nw_menupaint_sheen();
            }
            any = true;
            nw_menupaint_item(p, i, tick, 0.0f, front, NW_STAGE_FIRST);
        }
    }
    if (any) {
        NuRndrFlush(3);
        if (!nw_menupaint_picture || nw_menupaint_picture->tid != pause_rt) {
            nw_menupaint_picture = nw_menupaint_flat(1, true, pause_rt);
        }
        nw_menupaint_screen(nw_menupaint_picture, nw_menupaint_uv(0, 0.0f), nw_menupaint_uv(1, 0.0f),
                            nw_menupaint_uv(0, 1.0f), nw_menupaint_uv(1, 1.0f));
    }
    return any;
}

void nw_menupaint(const NwPaint *p, uint32_t tick, float behind, float front)
{
    const NwStage stage = nw_menupaint_won(p, tick, front) ? NW_STAGE_GLOW : NW_STAGE_WHOLE;
    nw_menupaint_shown = 0;
    for (int pass = 0, drawn = 0; pass < 2 * NW_PAINT_KINDS; pass++) {
        for (int k = 0; k < p->n; k++) {
            const NwPaintItem *i = &p->item[k];
            if (i->over * NW_PAINT_KINDS + i->kind != pass || (i->kind != NW_PAINT_RECT && front <= 0.0f)) {
                continue;
            }
            if (drawn != pass) {
                NuRndrFlush(3);
                drawn = pass;
            }
            nw_menupaint_item(p, i, tick, behind, front, stage);
        }
    }
}
