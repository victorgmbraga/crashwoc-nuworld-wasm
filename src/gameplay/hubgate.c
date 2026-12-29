#include "gameplay/hubgate.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "game/creature.h"
#include "game/gametypes.h"
#include "gameplay/gameplay.h"
#include "gfx/interp.h"
#include "gfx/packet.h"
#include "gfx/rndr.h"
#include "gfx/tex.h"
#include "nu3d/nugobj.h"
#include "nu3d/nugscn.h"
#include "nu3d/numtl.h"
#include "nu3d/nutex.h"
#include "nu_port.h"
#include "numath/numtx.h"
#include "numath/nutrig.h"

void AddGameDebris(s32 i, struct nuvec_s *pos);
void GameSfx(s32 sfx, struct nuvec_s *pos);
void GameSfxLoop(s32 sfx, struct nuvec_s *pos);

struct hdata_s {
    s8 level[6];
    s8 i_spl[2];
    u8 barrier;
    u8 i_gdeb;
    short sfx;
};

extern s32 plr_rebound, gamesfx_effect_volume;
extern struct gtimer_s GameTimer;
extern struct game_s Game;
extern struct hdata_s HData[6];
extern struct objtab_s ObjTab[201];
extern struct cammtx_s GameCam[];
extern struct nugscn_s *world_scene[];
extern f32 NuTrigTable[];

#define NW_HUBGATE_BOLTS 5
#define NW_HUBGATE_BOLT_TEX 72 /* the hub's own five */
#define NW_HUBGATE_FILM 64
#define NW_HUBGATE_SEGMENTS 20
#define NW_HUBGATE_RUN 42 /* nw_rndr_strip restarts there */
#define NW_HUBGATE_PACK (24 * NW_HUBGATE_RUN)
#define NW_HUBGATE_VEIL NW_HUBGATE_BOLTS
#define NW_HUBGATE_GLOW (NW_HUBGATE_BOLTS + 1)
#define NW_HUBGATE_MTLS (NW_HUBGATE_BOLTS + 2)
#define NW_HUBGATE_COLUMNS 12
#define NW_HUBGATE_MARGIN 0.35f
#define NW_HUBGATE_DEPTH 30.0f
#define NW_HUBGATE_HALF 3.5f
#define NW_HUBGATE_FLOORS 3.0f
#define NW_HUBGATE_TALL 6.0f
#define NW_HUBGATE_FLARE 0.5f
#define NW_HUBGATE_AGAIN 0.35f
#define NW_HUBGATE_HUM 0x77
#define NW_HUBGATE_HUM_NEAR 2.5f
#define NW_HUBGATE_HUM_FAR 6.0f
#define NW_HUBGATE_TICK NW_HZ(0.02f, 1.0f / 60.0f)
#define NW_HUBGATE_ROOMS 4
#define NW_HUBGATE_ROOM_ROWS 4
#define NW_HUBGATE_ROOM_FOOT 7.55f
#define NW_HUBGATE_OPEN 0.3f
#define NW_HUBGATE_LID 0.7f
#define NW_HUBGATE_SPARK 32
#define NW_HUBGATE_POLE 0.03f
#define NW_HUBGATE_ASIDE 0.02f
#define NW_HUBGATE_BLEED 2.6f
#define NW_HUBGATE_BOW 0.12f
#define NW_HUBGATE_BEHIND 5.0f

typedef struct NwHubRoomGate {
    float rgb[3], half[NW_HUBGATE_ROOM_ROWS], tip[NW_HUBGATE_ROOM_ROWS][3];
    bool cross;
} NwHubRoomGate;

static const NwHubRoomGate nw_hubgate_rooms[NW_HUBGATE_ROOMS] = {
    { { 0.05f, 0.42f, 1.0f },
      { 1.62f, 1.78f, 1.77f, 1.39f },
      { { 0.1f, 0.85f, 1.0f }, { 0.1f, 0.85f, 1.0f }, { 0.1f, 0.85f, 1.0f }, { 0.1f, 0.85f, 1.0f } },
      false },
    { { 1.0f, 0.36f, 0.05f },
      { 1.6f, 1.74f, 1.74f, 1.36f },
      { { 1.0f, 0.14f, 0.02f }, { 1.0f, 0.2f, 0.02f }, { 1.0f, 0.3f, 0.04f }, { 1.0f, 0.45f, 0.06f } },
      true },
    { { 0.35f, 0.45f, 1.0f },
      { 1.6f, 1.75f, 1.69f, 1.33f },
      { { 0.88f, 0.94f, 1.0f }, { 0.88f, 0.94f, 1.0f }, { 0.88f, 0.94f, 1.0f }, { 0.88f, 0.94f, 1.0f } },
      false },
    { { 0.55f, 0.2f, 1.0f },
      { 1.63f, 1.78f, 1.78f, 1.36f },
      { { 1.0f, 0.06f, 0.32f }, { 1.0f, 0.3f, 0.04f }, { 1.0f, 0.6f, 0.05f }, { 1.0f, 0.85f, 0.08f } },
      true },
};
static const float nw_hubgate_room_row[NW_HUBGATE_ROOM_ROWS] = { 0.82f, 1.63f, 2.63f, 3.6f };
static const float nw_hubgate_room_pole[NW_HUBGATE_ROOM_ROWS] = { 1.0f, 0.715f, 0.48f, 0.31f };
static const struct nuvec_s nw_hubgate_room_floor[] = {
    { 0.0f, 0.05f, 0.48f }, { 0.0f, 0.35f, 0.62f }, { 0.0f, 0.5f, 1.2f }, { 0.0f, 0.65f, 1.5f },
};

static struct {
    const NwHubGate *gate;
    int n, open;
    float range;
    bool near, ready;
    struct numtl_s *mtl[NW_HUBGATE_MTLS];
    int packed[NW_HUBGATE_MTLS];
    NwHubGate room[NW_HUBGATE_ROOMS];
    struct {
        struct nuvec_s at;
        u32 frame;
        bool lit;
    } hit[NW_HUBROOM_GATES + NW_HUBGATE_ROOMS];
} nw_gt;

static float nw_hubgate_sin(float turns)
{
    return NuTrigTable[(int)(turns * 65536.0f) & 0xFFFF];
}

static float nw_hubgate_noise(uint32_t x)
{
    x = (x ^ 61u ^ (x >> 16)) * 9u;
    x = (x ^ (x >> 4)) * 0x27D4EB2Du;
    return (float)((x ^ (x >> 15)) & 0xFFFFu) / 65535.0f;
}

static float nw_hubgate_smooth(float t)
{
    t = SDL_clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static struct numtl_s *nw_hubgate_material(int w, int h, void *abgr)
{
    struct nutex_s tex = { .type = 3, .width = w, .height = h, .mmcnt = 1, .bits = abgr, .pal = NULL };
    struct numtl_s *mtl = NuMtlCreate(1);
    mtl->diffuse.r = mtl->diffuse.g = mtl->diffuse.b = 1.0f;
    mtl->alpha = 0.999f;
    mtl->attrib.cull = 2;
    mtl->attrib.zmode = 1;
    mtl->attrib.alpha = 2;
    mtl->attrib.lighting = 2;
    mtl->attrib.colour = 1;
    mtl->tid = NuTexCreate(&tex);
    mtl->sort_pri = NW_HUBROOM_PRI_GATE;
    NuMtlUpdate(mtl);
    return mtl;
}

static struct numtl_s *nw_hubgate_bolt_material(int k)
{
    const struct nugscn_s *sc = world_scene[0];
    int i = NW_HUBGATE_BOLT_TEX + k;
    const NwGpuTex *src = sc && i < sc->numtid ? nw_rndr_texture(sc->tids[i]) : NULL;
    if (!src || src->tex.nlevels == 0) {
        return NULL;
    }
    uint32_t w = src->tex.levels[0].width, h = src->tex.levels[0].height;
    uint8_t *px = SDL_malloc((size_t)w * h * 4);
    if (!px) {
        return NULL;
    }
    for (uint32_t y = 0; y < h; y++) {
        nw_tex_rgba(&src->tex, y, px + (size_t)y * w * 4);
    }
    for (size_t p = 0; p < (size_t)w * h * 4; p += 4) {
        uint8_t top = SDL_max(px[p], SDL_max(px[p + 1], px[p + 2]));
        px[p] = px[p + 1] = px[p + 2] = px[p + 3] = top;
    }
    struct numtl_s *mtl = nw_hubgate_material((int)w, (int)h, px);
    SDL_free(px);
    return mtl;
}

static struct numtl_s *nw_hubgate_film_material(void)
{
    static uint8_t px[NW_HUBGATE_FILM * NW_HUBGATE_FILM * 4];
    for (int y = 0; y < NW_HUBGATE_FILM; y++) {
        for (int x = 0; x < NW_HUBGATE_FILM; x++) {
            float u = (float)x / NW_HUBGATE_FILM, v = (float)y / NW_HUBGATE_FILM;
            float a = nw_hubgate_sin(u + 0.21f * nw_hubgate_sin(2.0f * v)) *
                      nw_hubgate_sin(2.0f * v + 0.17f * nw_hubgate_sin(u));
            float b = nw_hubgate_sin(3.0f * u - v + 0.13f * nw_hubgate_sin(2.0f * u + v));
            float s = 0.5f + 0.3f * a + 0.2f * b;
            uint8_t *p = &px[(y * NW_HUBGATE_FILM + x) * 4];
            p[0] = p[1] = p[2] = p[3] = (uint8_t)(255.0f * s * s);
        }
    }
    return nw_hubgate_material(NW_HUBGATE_FILM, NW_HUBGATE_FILM, px);
}

static struct numtl_s *nw_hubgate_spark_material(void)
{
    static uint8_t px[NW_HUBGATE_SPARK * NW_HUBGATE_SPARK * 4];
    for (int y = 0; y < NW_HUBGATE_SPARK; y++) {
        for (int x = 0; x < NW_HUBGATE_SPARK; x++) {
            float u = (2.0f * (float)x + 1.0f) / NW_HUBGATE_SPARK - 1.0f;
            float v = (2.0f * (float)y + 1.0f) / NW_HUBGATE_SPARK - 1.0f;
            float a = SDL_max(1.0f - sqrtf(u * u + v * v), 0.0f);
            uint8_t *p = &px[(y * NW_HUBGATE_SPARK + x) * 4];
            p[0] = p[1] = p[2] = p[3] = (uint8_t)(255.0f * a);
        }
    }
    return nw_hubgate_material(NW_HUBGATE_SPARK, NW_HUBGATE_SPARK, px);
}

static struct nuinstance_s *nw_hubgate_fence(int i)
{
    int o = HData[i + 1].barrier;
    const struct nuspecial_s *sp = o != 0xFF ? ObjTab[o].obj.special : NULL;
    return sp ? sp->instance : NULL;
}

static bool nw_hubgate_shut(int i)
{
    return nw_gt.room[i].nline != 0 && !(Game.hub[i + 1].flags & 1);
}

static void nw_hubgate_place(int i)
{
    const struct nuinstance_s *in = nw_hubgate_fence(i);
    const struct nugscn_s *sc = world_scene[0];
    const struct nugobj_s *o = in && sc && in->objid >= 0 && in->objid < sc->numgobj ? sc->gobjs[in->objid] : NULL;
    if (!o) {
        return;
    }
    struct nuvec_s mid = { (o->min.x + o->max.x) * 0.5f, NW_HUBGATE_ROOM_FOOT, (o->min.z + o->max.z) * 0.5f };
    float r = sqrtf(mid.x * mid.x + mid.z * mid.z);
    if (r < 1.0f) {
        return;
    }
    const NwHubRoomGate *look = &nw_hubgate_rooms[i];
    NwHubGate *g = &nw_gt.room[i];
    SDL_zerop(g);
    g->cross = look->cross;
    g->tip = look->tip;
    g->out[0] = mid.x / r;
    g->out[1] = mid.z / r;
    g->foot = (struct nuvec_s){ mid.x - g->out[1] * NW_HUBGATE_ASIDE, mid.y, mid.z + g->out[0] * NW_HUBGATE_ASIDE };
    memcpy(g->rgb, look->rgb, sizeof(g->rgb));
    memcpy(g->line, nw_hubgate_room_floor, sizeof(nw_hubgate_room_floor));
    g->nrows = NW_HUBGATE_ROOM_ROWS;
    g->nline = (int)SDL_arraysize(nw_hubgate_room_floor);
    for (int k = 0; k < g->nrows; k++) {
        struct nuvec_s at = { 0.0f, nw_hubgate_room_row[k], look->half[k] };
        if (k > 0) {
            const struct nuvec_s *was = &g->line[g->nline - 1];
            g->line[g->nline] = (struct nuvec_s){ 0.0f, (was->y + at.y) * 0.5f, (was->z + at.z) * 0.5f };
            g->nline++;
        }
        g->line[g->nline++] = at;
        at.x = g->cross ? nw_hubgate_room_pole[k] : 0.0f;
        g->row[k] = at;
    }
}

void nw_hubgate_level(void)
{
    SDL_zero(nw_gt);
    for (int k = 0; k < NW_HUBGATE_BOLTS; k++) {
        nw_gt.mtl[k] = nw_hubgate_bolt_material(k);
    }
    nw_gt.mtl[NW_HUBGATE_VEIL] = nw_hubgate_film_material();
    nw_gt.mtl[NW_HUBGATE_GLOW] = nw_hubgate_spark_material();
    for (int i = 0; i < NW_HUBGATE_ROOMS; i++) {
        nw_hubgate_place(i);
    }
    nw_gt.ready = true;
}

void nw_hubgate_start(const NwHubGate *gates, int n, int open, float range)
{
    nw_gt.gate = gates;
    nw_gt.n = n;
    nw_gt.open = open;
    nw_gt.range = range;
}

void nw_hubgate_stop(void)
{
    SDL_zero(nw_gt);
}

bool nw_hubgate_near(void)
{
    return nw_gt.near;
}

static struct nuvec_s nw_hubgate_in(const NwHubGate *g, struct nuvec_s p)
{
    float x = p.x - g->foot.x, z = p.z - g->foot.z;
    return (struct nuvec_s){ x * g->out[0] + z * g->out[1], p.y - g->foot.y, z * g->out[0] - x * g->out[1] };
}

static struct nuvec_s nw_hubgate_world(const NwHubGate *g, struct nuvec_s p)
{
    return (struct nuvec_s){ g->foot.x + p.x * g->out[0] - p.z * g->out[1], g->foot.y + p.y,
                             g->foot.z + p.x * g->out[1] + p.z * g->out[0] };
}

static struct nuvec_s nw_hubgate_mirror(struct nuvec_s p)
{
    p.z = -p.z;
    return p;
}

static struct nuvec_s nw_hubgate_end(const NwHubGate *g, struct nuvec_s row, int k)
{
    struct nuvec_s p = k & 1 ? nw_hubgate_mirror(row) : row;
    if (g->cross) {
        p.x = (k & 2 ? row.x : -row.x) - NW_HUBGATE_POLE;
    }
    return p;
}

static float nw_hubgate_flare(int i)
{
    float t = (float)(GameTimer.frame - nw_gt.hit[i].frame) * NW_HUBGATE_TICK / NW_HUBGATE_FLARE;
    return nw_gt.hit[i].lit && t < 1.0f ? 1.0f - t : 0.0f;
}

static void nw_hubgate_strike(const NwHubGate *g, int i, struct obj_s *o, struct nuvec_s in, s32 volume)
{
    float middle = (o->bot + o->top) * o->SCALE * 0.5f;
    if (nw_gt.hit[i].lit && (float)(GameTimer.frame - nw_gt.hit[i].frame) * NW_HUBGATE_TICK < NW_HUBGATE_AGAIN) {
        return;
    }
    nw_gt.hit[i].lit = true;
    nw_gt.hit[i].frame = GameTimer.frame;
    nw_gt.hit[i].at = (struct nuvec_s){ 0.0f, in.y + middle, in.z };
    if (volume == 0) {
        return;
    }
    gamesfx_effect_volume = volume;
    GameSfx(0x4B, &o->pos);
    struct nuvec_s pos = { o->pos.x + g->out[0] * o->RADIUS, o->pos.y + middle, o->pos.z + g->out[1] * o->RADIUS };
    AddGameDebris(0x82, &pos);
}

/* HubSelect's rebound */
static void nw_hubgate_rebound(int i, struct creature_s *c, struct nuvec_s in)
{
    const NwHubGate *g = &nw_gt.gate[i];
    struct obj_s *o = &c->obj;
    u16 yrot = (u16)NuAtan2D(-g->out[0], -g->out[1]);
    if (c->spin && c->spin_frame < c->spin_frames - c->minfo->SPINRESETFRAMES) {
        o->mom.x = NuTrigTable[yrot] * NW_HZ(0.06f, 0.05f);
        o->mom.z = NuTrigTable[(u16)(yrot + 0x4000)] * NW_HZ(0.06f, 0.05f);
        nw_hubgate_strike(g, i, o, in, 0x3FFF);
        return;
    }
    nw_gt.hit[i].lit = false;
    nw_hubgate_strike(g, i, o, in, 0x7FFE);
    o->mom.x = NuTrigTable[yrot] * c->minfo->WALKSPEED;
    o->mom.z = NuTrigTable[(u16)(yrot + 0x4000)] * c->minfo->WALKSPEED;
    o->thdg = yrot;
    c->crawl_lock = 1;
    c->slam = 0;
    c->crawl = 0;
    c->crouch_pos = 0;
    c->somersault = 0;
    c->land = 0;
    c->slide = 0;
    o->mom.y = c->minfo->JUMPHEIGHT * (c->jump_type == 3 ? 1.5f : 1.0f) / c->minfo->JUMPFRAMES2;
    c->jump = 6;
    c->jump_frame = c->jump_frames;
    c->jump_type = 4;
    plr_rebound = 1;
    if (o->model->anmdata[0x19]) {
        ResetAnimPacket(&o->anim, 0x19);
        o->anim.anim_time = o->model->anmdata[0x19]->time;
    }
    NewBuzz(&c->rumble, NW_HZ(10, 12));
}

static void nw_hubgate_hum(const NwHubGate *g, float dist)
{
    float t = (NW_HUBGATE_HUM_FAR - dist) / (NW_HUBGATE_HUM_FAR - NW_HUBGATE_HUM_NEAR);
    if (t > 0.0f) {
        gamesfx_effect_volume = (s32)(SDL_min(t, 1.0f) * 16383.0f);
        GameSfxLoop(NW_HUBGATE_HUM, (struct nuvec_s *)&g->foot);
    }
}

void nw_hubgate_select(struct creature_s *c)
{
    struct obj_s *o = &c->obj;
    nw_gt.near = false;
    if (o->dead) {
        return;
    }
    if (plr_rebound != 0 && o->ground != 0) {
        plr_rebound = 0;
        o->mom.x = o->mom.z = 0.0f;
    }
    for (int i = 0; i < nw_gt.n; i++) {
        const NwHubGate *g = &nw_gt.gate[i];
        struct nuvec_s in = nw_hubgate_in(g, o->pos);
        if ((nw_gt.open & (1 << i)) || in.y < -NW_HUBGATE_FLOORS || in.y > NW_HUBGATE_TALL) {
            continue;
        }
        float dist = sqrtf(in.x * in.x + in.z * in.z);
        nw_hubgate_hum(g, dist);
        nw_gt.near = nw_gt.near || (dist <= nw_gt.range && fabsf(in.y) <= NW_HUBGATE_FLOORS);
        if (in.x <= -NW_HUBGATE_MARGIN || in.x > NW_HUBGATE_DEPTH ||
            fabsf(in.z) > NW_HUBGATE_HALF + SDL_max(in.x, 0.0f) * 0.3f) {
            continue;
        }
        struct nuvec_s was = nw_hubgate_in(g, o->oldpos);
        if (was.x <= -NW_HUBGATE_MARGIN) {
            o->pos.x = o->oldpos.x;
            o->pos.z = o->oldpos.z;
        } else {
            o->pos.x -= g->out[0] * (in.x + NW_HUBGATE_MARGIN);
            o->pos.z -= g->out[1] * (in.x + NW_HUBGATE_MARGIN);
        }
        nw_hubgate_rebound(i, c, in);
        return;
    }
}

void nw_hubgate_rooms_select(struct creature_s *c, struct nuvec_s was)
{
    struct obj_s *o = &c->obj;
    int at = -1;
    float near = NW_HUBGATE_HUM_FAR;
    for (int i = 0; i < NW_HUBGATE_ROOMS && nw_gt.ready; i++) {
        if (!nw_hubgate_shut(i)) {
            continue;
        }
        struct nuvec_s in = nw_hubgate_in(&nw_gt.room[i], was);
        float dist = sqrtf(in.x * in.x + in.y * in.y + in.z * in.z);
        nw_hubgate_hum(&nw_gt.room[i], dist);
        if (dist < near) {
            near = dist;
            at = i;
        }
    }
    if (at < 0 || (o->pos.x == was.x && o->pos.z == was.z)) {
        return;
    }
    const NwHubGate *g = &nw_gt.room[at];
    if (plr_rebound != 0) {
        nw_gt.hit[NW_HUBROOM_GATES + at].lit = false;
    }
    nw_hubgate_strike(g, NW_HUBROOM_GATES + at, o, nw_hubgate_in(g, o->pos), plr_rebound != 0 ? 0 : 0x3FFF);
}

static struct nucolour_s nw_hubgate_shade(const float rgb[3], float white, float a)
{
    float c[3];
    for (int k = 0; k < 3; k++) {
        c[k] = SDL_clamp((rgb[k] + (1.0f - rgb[k]) * white) * 128.0f, 0.0f, 255.0f);
    }
    return (struct nucolour_s){ (unsigned)c[0], (unsigned)c[1], (unsigned)c[2],
                                (unsigned)SDL_clamp(a * 128.0f, 0.0f, 255.0f) };
}

static struct nucolour_s nw_hubgate_colour(const NwHubGate *g, float white, float a)
{
    return nw_hubgate_shade(g->rgb, white, a);
}

static struct nuvtx_tc1_s nw_hubgate_pack[NW_HUBGATE_MTLS][NW_HUBGATE_PACK];

static void nw_hubgate_flush(int m)
{
    static struct numtx_s still;
    if (nw_gt.packed[m]) {
        NuMtxSetIdentity(&still);
        nw_interp_key(nw_gt.mtl[m]);
        nw_rndr_strip(nw_hubgate_pack[m], nw_gt.packed[m], &still, &nw_gt.mtl[m]->rs);
        nw_gt.packed[m] = 0;
    }
}

static void nw_hubgate_strip(const struct nuvtx_tc1_s *v, int n, int m)
{
    struct nuvtx_tc1_s *pack = nw_hubgate_pack[m];
    int at = nw_gt.packed[m], used = at % NW_HUBGATE_RUN;
    if (!nw_gt.mtl[m]) {
        return;
    }
    if (used && used + n + 2 > NW_HUBGATE_RUN) {
        for (; at % NW_HUBGATE_RUN; at++) {
            pack[at] = pack[at - 1];
        }
        used = 0;
    }
    nw_gt.packed[m] = at;
    if (at == NW_HUBGATE_PACK) {
        nw_hubgate_flush(m);
        at = 0;
    }
    if (used) {
        pack[at] = pack[at - 1];
        pack[at + 1] = v[0];
        at += 2;
    }
    memcpy(pack + at, v, (size_t)n * sizeof(*v));
    nw_gt.packed[m] = at + n;
}

static bool nw_hubgate_seen(const NwHubGate *g)
{
    const struct cammtx_s *c = &GameCam[0];
    return (g->foot.x - c->pos.x) * c->vZ.x + (g->foot.y - c->pos.y) * c->vZ.y + (g->foot.z - c->pos.z) * c->vZ.z >
           -NW_HUBGATE_BEHIND;
}

typedef struct NwHubBolt {
    struct nuvec_s a, b;
    float width, sway, white, alpha, speed;
    uint32_t seed;
    const float *tip[2];
    float bow;
} NwHubBolt;

static void nw_hubgate_bolt(const NwHubGate *g, const NwHubBolt *b, float time)
{
    struct nuvtx_tc1_s v[2 * (NW_HUBGATE_SEGMENTS + 1)];
    struct nuvec_s p0 = nw_hubgate_world(g, b->a), p1 = nw_hubgate_world(g, b->b), cam = GameCam[0].pos;
    struct nuvec_s d = { p1.x - p0.x, p1.y - p0.y, p1.z - p0.z };
    float len = sqrtf(d.x * d.x + d.y * d.y + d.z * d.z);
    int look = (int)((GameTimer.frame / 3 + b->seed) % NW_HUBGATE_BOLTS);
    if (len < 0.01f) {
        return;
    }
    float phase = nw_hubgate_noise(b->seed);
    float flicker = 0.7f + 0.3f * nw_hubgate_noise(b->seed * 131u + GameTimer.frame / 5);
    memset(v, 0, sizeof(v));
    for (int i = 0; i <= NW_HUBGATE_SEGMENTS; i++) {
        float t = (float)i / NW_HUBGATE_SEGMENTS, ends = nw_hubgate_smooth(SDL_min(t, 1.0f - t) * 5.0f);
        float up = ends * b->sway * (0.6f * nw_hubgate_sin(1.5f * t + 0.6f * time + phase) +
                                     0.4f * nw_hubgate_sin(4.0f * t - 1.1f * time + 2.0f * phase));
        float out = ends * b->sway * 0.7f * nw_hubgate_sin(2.5f * t + 0.8f * time + 3.0f * phase);
        float in = ends * (b->a.z > 0.0f ? b->bow : -b->bow);
        struct nuvec_s at = { p0.x + d.x * t + g->out[0] * out + g->out[1] * in, p0.y + d.y * t + up,
                              p0.z + d.z * t + g->out[1] * out - g->out[0] * in };
        struct nuvec_s e = { cam.x - at.x, cam.y - at.y, cam.z - at.z };
        struct nuvec_s w = { d.y * e.z - d.z * e.y, d.z * e.x - d.x * e.z, d.x * e.y - d.y * e.x };
        float n = sqrtf(w.x * w.x + w.y * w.y + w.z * w.z);
        float half = b->width * (0.12f + 0.88f * ends) * 0.5f / SDL_max(n, 0.0001f);
        float u = t * len / (b->width * 4.0f) + b->speed * time + phase;
        const float *tip = b->tip[t > 0.5f];
        float rgb[3], far = nw_hubgate_smooth(SDL_min(t, 1.0f - t) * NW_HUBGATE_BLEED);
        for (int k = 0; k < 3; k++) {
            rgb[k] = tip ? tip[k] + (g->rgb[k] - tip[k]) * far : g->rgb[k];
        }
        struct nucolour_s c = nw_hubgate_shade(rgb, b->white, b->alpha * flicker);
        for (int k = 0; k < 2; k++) {
            struct nuvtx_tc1_s *q = &v[2 * i + k];
            float s = k ? half : -half;
            q->pnt = (struct nuvec_s){ at.x + w.x * s, at.y + w.y * s, at.z + w.z * s };
            q->rgba = c;
            q->tc[0] = u;
            q->tc[1] = k ? 0.98f : 0.02f;
        }
    }
    nw_hubgate_strip(v, 2 * (NW_HUBGATE_SEGMENTS + 1), look);
}

static void nw_hubgate_row(const NwHubGate *g, struct nuvec_s left, const float *tip, uint32_t seed, float boost,
                           float time)
{
    NwHubBolt b = { .a = nw_hubgate_end(g, left, 0), .b = nw_hubgate_end(g, left, 3), .width = 0.62f, .sway = 0.09f,
                    .white = 0.0f, .alpha = 0.95f * boost, .speed = 0.35f, .seed = seed, .tip = { tip, tip } };
    nw_hubgate_bolt(g, &b, time);
    b.a = nw_hubgate_end(g, left, 2);
    b.b = nw_hubgate_end(g, left, 1);
    b.width = 0.4f;
    b.sway = 0.06f;
    b.white = 0.55f;
    b.alpha = 0.8f * boost;
    b.speed = -0.5f;
    b.seed = seed + 17;
    nw_hubgate_bolt(g, &b, time);
}

static void nw_hubgate_film(const NwHubGate *g, int i, float time)
{
    struct nuvtx_tc1_s v[2 * (NW_HUBROOM_LINE + 1)];
    float flare = nw_hubgate_flare(i), breath = 0.85f + 0.15f * nw_hubgate_sin(0.3f * time + 0.37f * (float)i);
    int rows = SDL_min(g->nline + 1, 20);
    struct nuvec_s lid = g->line[g->nline - 1];
    for (int c = 0; c < NW_HUBGATE_COLUMNS; c++) {
        memset(v, 0, sizeof(v));
        for (int r = 0; r < rows; r++) {
            struct nuvec_s edge = g->line[SDL_max(r - 1, 0)];
            if (r == 0) {
                edge.y = 0.0f;
            }
            for (int k = 0; k < 2; k++) {
                float s = 2.0f * (float)(c + k) / NW_HUBGATE_COLUMNS - 1.0f, rim = s * s;
                struct nuvec_s p = { edge.x, edge.y, edge.z * s };
                float dy = p.y - nw_gt.hit[i].at.y, dz = p.z - nw_gt.hit[i].at.z;
                float glow = flare * (0.25f + 0.9f / (1.0f + 2.5f * (dy * dy + dz * dz)));
                float fade = lid.z > NW_HUBGATE_OPEN ? nw_hubgate_smooth((lid.y - p.y) / NW_HUBGATE_LID) : 1.0f;
                float side = g->cross ? nw_hubgate_smooth((1.0f - SDL_fabsf(s)) * 4.0f) : 1.0f;
                struct nuvtx_tc1_s *q = &v[2 * r + k];
                q->pnt = nw_hubgate_world(g, p);
                q->rgba = nw_hubgate_colour(g, 0.35f * flare, (0.22f * breath + 0.4f * rim * rim + glow) * fade * side);
                q->tc[0] = p.z * 0.3f + 0.05f * time;
                q->tc[1] = p.y * 0.3f - 0.16f * time;
            }
        }
        nw_hubgate_strip(v, 2 * rows, NW_HUBGATE_VEIL);
    }
}

static void nw_hubgate_lightning(const NwHubGate *g, int i, float time)
{
    uint32_t seed = 1000u * (uint32_t)i;
    float flare = nw_hubgate_flare(i), boost = 1.0f + 0.5f * flare;
    struct nuvec_s low = g->nrows ? g->row[0] : g->line[0];
    if (low.y > 1.0f) {
        struct nuvec_s ground = { low.x, 0.45f, g->line[0].z };
        nw_hubgate_row(g, ground, NULL, seed + 1, boost, time);
    }
    for (int r = 0; r < g->nrows; r++) {
        nw_hubgate_row(g, g->row[r], g->tip ? g->tip[r] : NULL, seed + 41u * (uint32_t)(r + 1), boost, time);
    }
    if (flare <= 0.0f) {
        return;
    }
    for (int r = 0; r < SDL_min(g->nrows, 3); r++) {
        for (int side = 0; side < 2; side++) {
            NwHubBolt b = { .a = nw_hubgate_end(g, g->row[r], side), .b = nw_gt.hit[i].at, .width = 0.5f,
                            .sway = 0.16f, .white = 0.6f, .alpha = 1.3f * flare, .speed = 1.2f,
                            .seed = seed + 500u + 7u * (uint32_t)(2 * r + side) + GameTimer.frame / 6 };
            nw_hubgate_bolt(g, &b, time);
        }
    }
}

static void nw_hubgate_climb(const NwHubGate *g, int i, float time)
{
    int ends = g->cross ? 4 : 2;
    for (int r = 0; r < ends * (g->nrows - 1); r++) {
        int row = r / ends, k = r % ends;
        NwHubBolt b = { .a = nw_hubgate_end(g, g->row[row], k), .b = nw_hubgate_end(g, g->row[row + 1], k),
                        .width = 0.3f, .sway = 0.03f, .white = 0.15f, .alpha = 0.7f, .speed = -0.6f,
                        .seed = 1000u * (uint32_t)i + 700u + 13u * (uint32_t)r, .tip = { g->tip[row], g->tip[row + 1] },
                        .bow = g->cross ? 0.0f : NW_HUBGATE_BOW };
        nw_hubgate_bolt(g, &b, time);
    }
}

static void nw_hubgate_spark(const NwHubGate *g, struct nuvec_s p, const float *rgb, float size, float white, float a)
{
    const struct cammtx_s *c = &GameCam[0];
    struct nuvtx_tc1_s v[4];
    struct nuvec_s at = nw_hubgate_world(g, p);
    memset(v, 0, sizeof(v));
    for (int k = 0; k < 4; k++) {
        float x = (k & 1 ? size : -size) * 0.5f, y = (k & 2 ? size : -size) * 0.5f;
        v[k].pnt = (struct nuvec_s){ at.x + c->vX.x * x + c->vY.x * y, at.y + c->vX.y * x + c->vY.y * y,
                                     at.z + c->vX.z * x + c->vY.z * y };
        v[k].rgba = nw_hubgate_shade(rgb, white, a);
        v[k].tc[0] = k & 1 ? 0.98f : 0.02f;
        v[k].tc[1] = k & 2 ? 0.98f : 0.02f;
    }
    nw_hubgate_strip(v, 4, NW_HUBGATE_GLOW);
}

void nw_hubgate_rooms_hide(void)
{
    for (int i = 0; i < NW_HUBGATE_ROOMS && nw_gt.ready; i++) {
        if (nw_gt.room[i].nline) {
            nw_hubgate_fence(i)->flags.visible = 0;
        }
    }
}

void nw_hubgate_rooms_draw(void)
{
    float time = (float)(GameTimer.frame % 60000u) * NW_HUBGATE_TICK;
    for (int i = 0; i < NW_HUBGATE_ROOMS && nw_gt.ready; i++) {
        const NwHubGate *g = &nw_gt.room[i];
        int hit = NW_HUBROOM_GATES + i;
        if (!nw_hubgate_shut(i) || !nw_hubgate_seen(g)) {
            continue;
        }
        nw_hubgate_film(g, hit, time);
        nw_hubgate_lightning(g, hit, time);
        nw_hubgate_climb(g, hit, time);
        int ends = g->cross ? 4 : 2;
        for (int r = 0; r < ends * g->nrows; r++) {
            struct nuvec_s p = nw_hubgate_end(g, g->row[r / ends], r % ends);
            float beat = 0.8f + 0.2f * nw_hubgate_noise((uint32_t)(1000 * i + r) * 131u + GameTimer.frame / 4);
            nw_hubgate_spark(g, p, g->tip[r / ends], 0.7f, 0.0f, 0.9f * beat);
            nw_hubgate_spark(g, p, g->tip[r / ends], 0.26f, 0.35f, 1.2f * beat);
        }
    }
    for (int m = 0; m < NW_HUBGATE_MTLS; m++) {
        nw_hubgate_flush(m);
    }
}

void nw_hubgate_draw(void)
{
    float time = (float)(GameTimer.frame % 60000u) * NW_HUBGATE_TICK;
    for (int i = 0; i < nw_gt.n; i++) {
        if (!(nw_gt.open & (1 << i)) && nw_hubgate_seen(&nw_gt.gate[i])) {
            nw_hubgate_film(&nw_gt.gate[i], i, time);
            nw_hubgate_lightning(&nw_gt.gate[i], i, time);
        }
    }
    for (int m = 0; m < NW_HUBGATE_MTLS; m++) {
        nw_hubgate_flush(m);
    }
}
