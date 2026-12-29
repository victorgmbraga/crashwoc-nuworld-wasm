#include "gameplay/hubpath.h"

#include <math.h>
#include <stdint.h>

#include <SDL3/SDL.h>

#include "game/creature.h"
#include "game/game.retail.h"
#include "game/gametypes.h"
#include "gamelib/terrain.h"
#include "gamelib/terrain.retail.h"
#include "gameplay/gameplay.h"
#include "gameplay/hubfx.h"
#include "gameplay/hubgate.h"
#include "gameplay/hubgem.h"
#include "gameplay/hubroom.h"
#include "gfx/interp.h"
#include "nu3d/nucamera.h"
#include "nu_port.h"
#include "numath/numtx.h"
#include "numath/nutrig.h"

void NuCameraSet(struct nucamera_s *cam);
void StartTransporter(struct obj_s *cyl, struct nuvec_s *pos);
s32 ObjectCylinderCollision(struct obj_s *obj, struct obj_s *cyl, f32 scale, s32 flag);
void BlendGameCamera(struct cammtx_s *cam, f32 time);
void GameSfx(s32 sfx, struct nuvec_s *pos);
s32 KillPlayer(struct obj_s *obj, s32 anim);

extern s32 Hub;
extern struct game_s Game;
extern struct cammtx_s GameCam[];
extern struct nucamera_s *pNuCam;
extern TerrainSetType *CurTerr;
extern struct nuvec_s ShadNorm;
extern f32 NuTrigTable[];

#define NW_HUBPATH_TERR 0x7FF
#define NW_HUBPATH_LIST 4095
#define NW_HUBPATH_NOTHING 2000000.0f
#define NW_HUBPATH_TICK NW_HZ(0.02f, 1.0f / 60.0f)
#define NW_HUBPATH_FOLLOW NW_HZ(0.1f, 0.0841f)
#define NW_HUBPATH_NEAR 0.45f
#define NW_HUBPATH_MID 0.25f
#define NW_HUBPATH_ON 0.6f
#define NW_HUBPATH_STEP 0.15f
#define NW_HUBPATH_LEAVE 1.0f
#define NW_HUBPATH_ENTER 1.2f
#define NW_HUBPATH_IN (-7.0f)
#define NW_HUBPATH_OUT (-8.5f)
#define NW_HUBPATH_MARGIN 1.0f
#define NW_HUBPATH_FLOOR 7.0f
#define NW_HUBPATH_HOLE 1.1f
#define NW_HUBPATH_RIM 0.04f
#define NW_HUBPATH_DROP 2.5f
#define NW_HUBPATH_CHIME 8.41f
#define NW_HUBPATH_TAU 6.2831853f

typedef struct NwHubMoored {
    int bit;
    bool released, lock, low;
    int ride;
    float mid, on;
    struct obj_s cyl;
    struct numtx_s mtx;
} NwHubMoored;

static struct {
    const NwHubRoom *room;
    const NwHubGemData *data;
    bool here;
    NwHubMoored plat[NW_HUBROOM_PLATS];
    int place;
    int riding;
    bool up;
    float time;
    bool held, inside;
    struct {
        struct nuvec_s pos;
        int place;
    } safe;
    float blend, trailing, floor;
    NwHubPose from, lead, trail, view;
} nw_hp;

static float nw_hubpath_cos(float turns)
{
    return NuTrigTable[((int)(turns * 65536.0f) + 0x4000) & 0xFFFF];
}

static float nw_hubpath_sin(float turns)
{
    return NuTrigTable[(int)(turns * 65536.0f) & 0xFFFF];
}

static struct nuvec_s nw_hubpath_sub(struct nuvec_s a, struct nuvec_s b)
{
    return (struct nuvec_s){ a.x - b.x, a.y - b.y, a.z - b.z };
}

static float nw_hubpath_len(struct nuvec_s v)
{
    return sqrtf(v.x * v.x + v.y * v.y + v.z * v.z);
}

static struct nuvec_s nw_hubpath_mix(struct nuvec_s a, struct nuvec_s b, float t)
{
    return (struct nuvec_s){ a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t };
}

static NwHubPose nw_hubpath_pose(NwHubPose a, NwHubPose b, float t)
{
    return (NwHubPose){ nw_hubpath_mix(a.pos, b.pos, t), nw_hubpath_mix(a.look, b.look, t) };
}

static float nw_hubpath_smooth(float t)
{
    t = SDL_clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static void nw_hubpath_terrain(void)
{
    TerrainSetType *t = CurTerr;
    if (!t || t->terrgroupcnt >= 256) {
        return;
    }
    TerrainSituType *s = &t->terr[NW_HUBPATH_TERR];
    SDL_zerop(s);
    s->model = (s16 *)nw_hp.room->terrain;
    s->min = nw_hp.room->min;
    s->max = nw_hp.room->max;
    s->type = 0;
    s->id = -1;
    s->radius = nw_hp.room->radius;
    t->terrlist[NW_HUBPATH_LIST] = NW_HUBPATH_TERR;
    TerrainGroupType *g = &t->terrgroup[t->terrgroupcnt++];
    g->start = NW_HUBPATH_LIST;
    g->count = 1;
    g->bounds[0] = nw_hp.room->min.x;
    g->bounds[1] = nw_hp.room->min.z;
    g->bounds[2] = nw_hp.room->max.x;
    g->bounds[3] = nw_hp.room->max.z;
    if (nw_hp.room->min.y < (float)t->miny) {
        t->miny = (s32)floorf(nw_hp.room->min.y);
    }
    for (int i = 0; i < 9; i++) {
        t->pollist[i].timer = 0;
        t->pollist[i].hitdata[0] = NULL;
    }
}

static void nw_hubpath_release(void)
{
    static const struct {
        const char *gem;
        int bit;
    } gems[] = { { "red", 0x1 }, { "green", 0x2 }, { "blue", 0x4 }, { "yellow", 0x8 }, { "purple", 0x10 } };
    for (int i = 0; i < nw_hp.room->nplats; i++) {
        NwHubMoored *p = &nw_hp.plat[i];
        for (int k = 0; k < 5 && !p->bit; k++) {
            p->bit = SDL_strcmp(nw_hp.room->plat[i].gem, gems[k].gem) == 0 ? gems[k].bit : 0;
        }
        bool owned = p->bit == 0x4 ? nw_hubgem_out() : (Game.gembits & p->bit) != 0;
        p->released = owned && (nw_hp.data->path_gems & p->bit) != 0;
    }
}

static void nw_hubpath_waits(int plat, int place, int *ride, bool *low)
{
    for (int i = 0; i < nw_hp.room->nrides; i++) {
        const NwHubRide *r = &nw_hp.room->ride[i];
        if (r->plat == plat) {
            *ride = i;
            *low = place > r->upper;
            if (place <= r->lower) {
                return;
            }
        }
    }
}

static struct nuvec_s nw_hubpath_dock(int ride, bool low)
{
    const NwHubRide *r = &nw_hp.room->ride[ride];
    return r->pts[low ? r->npts - 1 : 0].top;
}

static const NwHubPlat *nw_hubpath_plat(const NwHubMoored *p)
{
    return &nw_hp.room->plat[p - nw_hp.plat];
}

static void nw_hubpath_moor(NwHubMoored *p, int ride, bool low)
{
    struct nuvec_s at = nw_hubpath_dock(ride, low);
    StartTransporter(&p->cyl, &at);
    p->cyl.RADIUS = p->cyl.radius = nw_hubpath_plat(p)->radius;
    p->cyl.bot = -nw_hubpath_plat(p)->height;
    p->ride = ride;
    p->low = low;
    p->lock = true;
    p->mid = p->on = 0.0f;
}

static bool nw_hubpath_unseen(const NwHubMoored *p, struct nuvec_s at)
{
    const struct cammtx_s *c = &GameCam[0];
    const NwHubPlat *size = nw_hubpath_plat(p);
    float half = size->height * 0.5f, r = sqrtf(size->radius * size->radius + half * half) + NW_HUBPATH_MARGIN;
    float dx = at.x - c->pos.x, dy = at.y - half - c->pos.y, dz = at.z - c->pos.z;
    float x = fabsf(dx * c->vX.x + dy * c->vX.y + dz * c->vX.z), y = fabsf(dx * c->vY.x + dy * c->vY.y + dz * c->vY.z);
    float z = dx * c->vZ.x + dy * c->vZ.y + dz * c->vZ.z;
    float fov = pNuCam->fov * 0.5f / NW_HUBPATH_TAU, ty = nw_hubpath_sin(fov) / nw_hubpath_cos(fov);
    float tx = ty / pNuCam->aspect;
    return z < -r || x - z * tx > r * sqrtf(1.0f + tx * tx) || y - z * ty > r * sqrtf(1.0f + ty * ty);
}

static void nw_hubpath_layout(bool now)
{
    for (int i = 0; i < nw_hp.room->nplats; i++) {
        NwHubMoored *p = &nw_hp.plat[i];
        int ride = p->ride;
        bool low = p->low;
        nw_hubpath_waits(i, nw_hp.place, &ride, &low);
        if ((nw_hp.riding >= 0 && nw_hp.room->ride[nw_hp.riding].plat == i) || (ride == p->ride && low == p->low)) {
            continue;
        }
        struct nuvec_s to = nw_hubpath_dock(ride, low);
        if (nw_hubpath_len(nw_hubpath_sub(p->cyl.pos, to)) < 0.5f) {
            p->ride = ride;
            p->low = low;
        } else if (now || (nw_hubpath_unseen(p, p->cyl.pos) && nw_hubpath_unseen(p, to))) {
            nw_hubpath_moor(p, ride, low);
        }
    }
}

static void nw_hubpath_locate(float y)
{
    int at = 0;
    for (int i = 1; i < nw_hp.room->nplaces; i++) {
        if (fabsf(nw_hp.room->place[i].arrive.y - y) < fabsf(nw_hp.room->place[at].arrive.y - y)) {
            at = i;
        }
    }
    if (at != nw_hp.place) {
        nw_hp.place = at;
        nw_hp.held = nw_hp.held && at == 0;
        nw_hubpath_layout(true);
    }
}

static void nw_hubpath_rides_start(void)
{
    nw_hp.riding = -1;
    nw_hp.place = 0;
    nw_hp.safe.place = -1;
    nw_hubpath_release();
    for (int i = 0; i < nw_hp.room->nplats; i++) {
        NwHubMoored *p = &nw_hp.plat[i];
        int ride = 0;
        bool low = false;
        nw_hubpath_waits(i, 0, &ride, &low);
        nw_hubpath_moor(p, ride, low);
    }
}

static NwHubPoint nw_hubpath_along(const NwHubRide *r, float e)
{
    float at = SDL_clamp(e, 0.0f, 1.0f) * (float)(r->npts - 1);
    int k = SDL_min((int)at, r->npts - 2);
    const NwHubPoint *a = &r->pts[k], *b = &r->pts[k + 1];
    float t = at - (float)k;
    return (NwHubPoint){ nw_hubpath_mix(a->top, b->top, t), nw_hubpath_pose(a->cam, b->cam, t) };
}

static float nw_hubpath_lasts(void)
{
    return nw_hp.up ? NW_HUBPATH_CHIME : nw_hp.room->ride[nw_hp.riding].duration;
}

static NwHubPoint nw_hubpath_ahead(void)
{
    const NwHubRide *r = &nw_hp.room->ride[nw_hp.riding];
    float t = nw_hp.time / nw_hubpath_lasts();
    return nw_hubpath_along(r, (1.0f - nw_hubpath_cos((nw_hp.up ? 1.0f - t : t) * 0.5f)) * 0.5f);
}

static void nw_hubpath_go(bool leaving)
{
    GameSfx(0x82, &player->obj.pos);
    NewBuzz(&player->rumble, 5);
    if (leaving && nw_hp.up) {
        GameSfx(0x111, NULL);
    }
}

static void nw_hubpath_follow(struct obj_s *cyl, struct nuvec_s to)
{
    cyl->oldpos = cyl->pos;
    cyl->pos = nw_hubpath_mix(cyl->pos, to, NW_HUBPATH_FOLLOW);
    cyl->mom.x = cyl->pos.x - cyl->oldpos.x;
    cyl->mom.y = cyl->pos.y - cyl->oldpos.y;
    cyl->mom.z = cyl->pos.z - cyl->oldpos.z;
    cyl->dyrot = 0;
}

static f32 nw_hubpath_base(struct nuvec_s *pos, f32 size, s32 extramask)
{
    f32 y = NewShadowMaskPlatRot__retail(pos, size, extramask);
    const struct nuvec_s *dock = &nw_hp.room->place[nw_hp.place].arrive;
    float hx = pos->x - dock->x, hz = pos->z - dock->z;
    bool hole = nw_hp.place > 0 || hx * hx + hz * hz < NW_HUBPATH_HOLE * NW_HUBPATH_HOLE;
    if (nw_hp.riding < 0 && nw_hp.place < nw_hp.room->nplaces - 1 && hole && y < dock->y - 1.5f) {
        y = NW_HUBPATH_NOTHING;
    }
    return y;
}

static float nw_hubpath_reach(const NwHubMoored *p, const struct obj_s *obj)
{
    return p->cyl.RADIUS + (obj ? obj->RADIUS : 0.22f) + NW_HUBPATH_RIM;
}

static void nw_hubpath_docked(NwHubMoored *p, struct obj_s *obj)
{
    struct obj_s *cyl = &p->cyl;
    float dx = obj->pos.x - cyl->pos.x, dz = obj->pos.z - cyl->pos.z, d = sqrtf(dx * dx + dz * dz);
    float up = cyl->pos.y + cyl->top * cyl->SCALE - obj->bot * obj->SCALE - obj->pos.y, r = cyl->RADIUS + obj->RADIUS;
    if (d > r && d <= nw_hubpath_reach(p, obj) && up < NW_HUBPATH_STEP &&
        nw_hubpath_base(&obj->pos, 0.0f, -1) == NW_HUBPATH_NOTHING) {
        float in = (r - 0.01f) / d;
        obj->pos.x = cyl->pos.x + dx * in;
        obj->pos.z = cyl->pos.z + dz * in;
        d = r - 0.01f;
    }
    bool near = d <= r, step = near && up > 0.0f && up < NW_HUBPATH_STEP;
    if (step && obj->mom.y <= 0.0f) {
        obj->pos.y += up;
        obj->oldpos.y = obj->pos.y;
        step = false;
    }
    bool on = !step && ObjectCylinderCollision(obj, cyl, 1.0f, 0) == 2;
    if (p->lock) {
        p->lock = on || near;
        on = false;
    }
    p->on = on ? p->on + NW_HUBPATH_TICK : 0.0f;
    p->mid = on && d <= NW_HUBPATH_NEAR ? p->mid + NW_HUBPATH_TICK : 0.0f;
    if (nw_hp.riding < 0 && (p->mid >= NW_HUBPATH_MID || p->on >= NW_HUBPATH_ON)) {
        const NwHubRide *r = &nw_hp.room->ride[p->ride];
        nw_hp.riding = p->ride;
        nw_hp.up = p->low;
        nw_hp.time = 0.0f;
        nw_hp.place = p->low ? r->upper : r->lower;
        nw_hubpath_go(true);
    }
    nw_hubpath_follow(cyl, nw_hubpath_dock(p->ride, p->low));
}

static void nw_hubpath_ride(struct obj_s *obj)
{
    const NwHubRide *r = &nw_hp.room->ride[nw_hp.riding];
    NwHubMoored *p = &nw_hp.plat[r->plat];
    struct obj_s *cyl = &p->cyl;
    float lasts = nw_hubpath_lasts();
    bool over = nw_hp.time >= lasts;
    nw_hp.time = SDL_min(nw_hp.time + NW_HUBPATH_TICK, lasts);
    obj->mom.y = 0.0f;
    nw_hubpath_follow(cyl, nw_hubpath_ahead().top);
    float y = cyl->pos.y + cyl->top * cyl->SCALE - obj->min.y * obj->SCALE;
    obj->pos.y = y;
    ObjectCylinderCollision(obj, cyl, 1.0f - nw_hp.time / lasts, 1);
    obj->pos.y = y;
    if (!over) {
        obj->transporting = 1;
        return;
    }
    obj->oldpos.y = y;
    nw_hubpath_go(false);
    p->low = !nw_hp.up;
    p->lock = true;
    p->mid = p->on = 0.0f;
    nw_hp.riding = -1;
    nw_hubpath_layout(true);
}

static f32 nw_hubpath_under(struct nuvec_s *pos, f32 size, s32 extramask)
{
    f32 y = nw_hubpath_base(pos, size, extramask);
    for (int i = 0; i < nw_hp.room->nplats && y == NW_HUBPATH_NOTHING; i++) {
        const NwHubMoored *p = &nw_hp.plat[i];
        if (!p->released || (nw_hp.riding >= 0 && nw_hp.room->ride[nw_hp.riding].plat == i)) {
            continue;
        }
        float dx = pos->x - p->cyl.pos.x, dz = pos->z - p->cyl.pos.z;
        float reach = nw_hubpath_reach(p, player ? &player->obj : NULL);
        if (dx * dx + dz * dz <= reach * reach && pos->y >= p->cyl.pos.y - 0.25f) {
            y = p->cyl.pos.y;
        }
    }
    return y;
}

static f32 nw_hubpath_stand(struct nuvec_s *pos, f32 size, s32 extramask)
{
    f32 y = nw_hubpath_under(pos, size, extramask);
    struct nuvec_s n = ShadNorm;
    if (y != NW_HUBPATH_NOTHING && nw_hp.place > 0 && player && pos == &player->obj.pos && n.y > 0.0f && n.y < 0.6f) {
        float flat = sqrtf(n.x * n.x + n.z * n.z);
        struct nuvec_s foot = { pos->x + n.x / flat * 0.5f, pos->y, pos->z + n.z / flat * 0.5f };
        bool ends = nw_hubpath_under(&foot, size, extramask) == NW_HUBPATH_NOTHING;
        y = nw_hubpath_under(pos, size, extramask); /* GetSurfaceInfo reads what it leaves */
        return ends ? NW_HUBPATH_NOTHING : y;
    }
    return y;
}

f32 NewShadowMaskPlatRot(struct nuvec_s *pos, f32 size, s32 extramask)
{
    if (!nw_hp.here) {
        return NewShadowMaskPlatRot__retail(pos, size, extramask);
    }
    NW_DEVIATION(hub_gem);
    return nw_hubpath_stand(pos, size, extramask);
}

bool nw_hubpath_here(void)
{
    return nw_hp.here;
}

bool nw_hubpath_below(void)
{
    return nw_hp.here && (nw_hp.riding >= 0 || nw_hp.place > 0);
}

bool nw_hubpath_near(void)
{
    return nw_hp.here && nw_hp.riding < 0 && nw_hp.place > 0 && nw_hubgate_near();
}

void HubSelect(struct creature_s *c)
{
    if (!nw_hubpath_below()) {
        struct nuvec_s was = c->obj.pos;
        HubSelect__retail(c);
        if (nw_profile.hub_gem && nw_profile.laser_gates) {
            NW_DEVIATION(laser_gates);
            nw_hubgate_rooms_select(c, was);
        }
        return;
    }
    NW_DEVIATION(hub_gem);
    Hub = -1;
    if (nw_hp.riding < 0) {
        nw_hubgate_select(c);
    }
}

bool nw_hubpath_level(const NwHubGemData *d)
{
    nw_hp.here = nw_hp.held = false;
    nw_hp.riding = -1;
    nw_hp.room = nw_hubroom_load();
    if (!nw_hp.room) {
        return false;
    }
    nw_hp.data = d;
    nw_hubpath_terrain();
    nw_hubroom_scene();
    nw_hubpath_rides_start();
    nw_hubgate_start(nw_hp.room->gate, nw_hp.room->ngates, d->gates_open, d->gate_range);
    nw_hubfx_start(nw_hp.room->fx, nw_hp.room->nfx);
    nw_hp.here = true;
    return true;
}

void nw_hubpath_close(void)
{
    if (nw_hp.here) {
        nw_hubfx_show(false);
    }
    nw_hp.here = nw_hp.held = false;
    nw_hp.riding = -1;
}

void nw_hubpath_draw(void)
{
    static struct numtx_s still;
    nw_hubfx_show(GameCam[0].pos.y < NW_HUBPATH_FLOOR);
    nw_hubpath_release();
    NuMtxSetIdentity(&still);
    nw_hubroom_draw(0, &still);
    for (int i = 0; i < nw_hp.room->nplats; i++) {
        NwHubMoored *p = &nw_hp.plat[i];
        if (!p->released && p->bit == 0x4) {
            continue;
        }
        NuMtxSetIdentity(&p->mtx);
        p->mtx._30 = p->cyl.pos.x;
        p->mtx._31 = p->cyl.pos.y;
        p->mtx._32 = p->cyl.pos.z;
        nw_hubroom_draw(p->released ? nw_hp.room->plat[i].solid : nw_hp.room->plat[i].wire, &p->mtx);
    }
    for (int i = 0; i < nw_hp.room->nrides; i++) {
        const NwHubRide *r = &nw_hp.room->ride[i];
        if (r->rail >= 0 && nw_hp.plat[r->plat].released) {
            nw_hubroom_draw(r->rail, &still);
        }
    }
    if (GameCam[0].pos.y < NW_HUBPATH_FLOOR) {
        nw_hubgate_draw();
    }
}

static void nw_hubpath_catch(struct obj_s *obj)
{
    if (nw_hp.riding >= 0) {
        return;
    }
    float feet = obj->pos.y + obj->bot * obj->SCALE;
    if (obj->ground && fabsf(feet - nw_hubpath_under(&obj->pos, 0.0f, -1)) < NW_HUBPATH_STEP) {
        nw_hubpath_locate(obj->pos.y);
    }
    float y = nw_hubpath_base(&obj->pos, 0.0f, -1);
    if (obj->ground && fabsf(feet - y) < NW_HUBPATH_STEP) {
        nw_hp.safe.pos = obj->pos;
        nw_hp.safe.place = nw_hp.place;
        return;
    }
    const NwHubPlace *at = &nw_hp.room->place[nw_hp.place];
    if (y == NW_HUBPATH_NOTHING && feet < at->arrive.y - NW_HUBPATH_DROP) {
        struct nuvec_s to = nw_hubpath_mix(at->arrive, at->leave, 0.5f);
        to.y += 0.05f - obj->bot * obj->SCALE;
        obj->pos = obj->oldpos = nw_hp.safe.place == nw_hp.place ? nw_hp.safe.pos : to;
        obj->mom.x = obj->mom.y = obj->mom.z = 0.0f;
        nw_interp_snap();
    }
}

void nw_hubpath_collide(struct obj_s *obj)
{
    if (!player || obj != &player->obj) {
        return;
    }
    if (!obj->dead && obj->pos.y < nw_hp.room->min.y - 12.0f) {
        KillPlayer(obj, 3);
    }
    if (obj->dead) {
        if (nw_hp.riding >= 0) {
            NwHubMoored *p = &nw_hp.plat[nw_hp.room->ride[nw_hp.riding].plat];
            nw_hubpath_moor(p, nw_hp.riding, !nw_hp.up);
            nw_hp.riding = -1;
            nw_hubpath_layout(true);
        }
        return;
    }
    nw_hubpath_release();
    nw_hubpath_catch(obj);
    int riding = nw_hp.riding;
    for (int i = 0; i < nw_hp.room->nplats; i++) {
        if (nw_hp.plat[i].released && (riding < 0 || nw_hp.room->ride[riding].plat != i)) {
            nw_hubpath_docked(&nw_hp.plat[i], obj);
        }
    }
    if (riding >= 0) {
        nw_hubpath_ride(obj);
    }
}

static NwHubPose nw_hubpath_place_view(const NwHubPlace *p, struct nuvec_s o)
{
    struct nuvec_s d = nw_hubpath_sub(p->leave, p->arrive);
    float len = d.x * d.x + d.y * d.y + d.z * d.z, t = 0.0f;
    if (len > 0.0001f) {
        struct nuvec_s q = nw_hubpath_sub(o, p->arrive);
        t = SDL_clamp((q.x * d.x + q.y * d.y + q.z * d.z) / len, 0.0f, 1.0f);
    }
    struct nuvec_s off = nw_hubpath_sub(o, nw_hubpath_mix(p->arrive, p->leave, t));
    NwHubPose v = nw_hubpath_pose(p->cam[0], p->cam[1], t);
    v.pos.x += off.x * p->side;
    v.pos.y += off.y * p->side;
    v.pos.z += off.z * p->side;
    v.look.x += off.x * p->side;
    v.look.y += off.y * p->side;
    v.look.z += off.z * p->side;
    return v;
}

static void nw_hubpath_trail(const struct obj_s *o)
{
    NwHubPose *v = &nw_hp.trail;
    float dx = v->pos.x - o->pos.x, dz = v->pos.z - o->pos.z, d = sqrtf(dx * dx + dz * dz);
    if (d < 0.01f) {
        dx = -1.0f;
        dz = 0.0f;
        d = 1.0f;
    }
    struct nuvec_s pos = { o->pos.x + dx / d * 7.0f, o->pos.y + 3.5f, o->pos.z + dz / d * 7.0f };
    struct nuvec_s look = { o->pos.x, o->pos.y + 0.9f, o->pos.z };
    float k = NW_HZ(0.12f, 0.1f);
    v->pos = nw_hubpath_mix(v->pos, pos, k);
    v->look = nw_hubpath_mix(v->look, look, k * 2.0f);
}

bool nw_hubpath_camera(struct cammtx_s *cam)
{
    if (cam != &GameCam[0] || !nw_hp.here || !player || !player->used) {
        return false;
    }
    struct obj_s *o = &player->obj;
    if (nw_hp.riding < 0 && nw_hp.place == 0) {
        if (nw_hp.held) {
            nw_hp.held = false;
            BlendGameCamera(cam, 1.0f * NW_HZ(1.0f, 1.2f));
        }
        return false;
    }
    float feet = o->pos.y + o->bot * o->SCALE;
    if (!nw_hp.held || nw_hp.riding >= 0 || o->ground || feet < nw_hp.floor - 0.5f) {
        nw_hp.floor = feet;
    }
    bool last = nw_hp.riding < 0 && nw_hp.place == nw_hp.room->nplaces - 1;
    nw_hp.inside = last && o->pos.x > (nw_hp.inside ? NW_HUBPATH_OUT : NW_HUBPATH_IN);
    struct nuvec_s stand = { o->pos.x, nw_hp.floor, o->pos.z };
    NwHubPose to = nw_hp.riding >= 0 ? nw_hubpath_ahead().cam :
                                       nw_hubpath_place_view(&nw_hp.room->place[nw_hp.place], stand);
    if (!nw_hp.held) {
        nw_hp.held = true;
        nw_hp.lead = to;
        nw_hp.trailing = nw_hp.inside ? 1.0f : 0.0f;
        nw_hp.trail = to;
        nw_hp.blend = 1.0f;
        if (nw_hp.riding >= 0) {
            float far = nw_hubpath_len(nw_hubpath_sub(to.look, to.pos));
            nw_hp.blend = 0.0f;
            nw_hp.from.pos = cam->pos;
            nw_hp.from.look = (struct nuvec_s){ cam->pos.x + cam->vZ.x * far, cam->pos.y + cam->vZ.y * far,
                                                cam->pos.z + cam->vZ.z * far };
        } else {
            nw_interp_snap();
        }
    }
    nw_hp.lead = nw_hubpath_pose(nw_hp.lead, to, NW_HUBPATH_FOLLOW);
    nw_hp.view = nw_hp.lead;
    if (nw_hp.blend < 1.0f) {
        nw_hp.blend = SDL_min(nw_hp.blend + NW_HUBPATH_TICK / NW_HUBPATH_LEAVE, 1.0f);
        nw_hp.view = nw_hubpath_pose(nw_hp.from, nw_hp.lead, nw_hubpath_smooth(nw_hp.blend));
    }
    if (nw_hp.inside && nw_hp.trailing <= 0.0f) {
        nw_hp.trail = nw_hp.lead;
    }
    float step = NW_HUBPATH_TICK / NW_HUBPATH_ENTER;
    nw_hp.trailing = SDL_clamp(nw_hp.trailing + (nw_hp.inside ? step : -step), 0.0f, 1.0f);
    if (nw_hp.trailing > 0.0f) {
        nw_hubpath_trail(o);
        nw_hp.view = nw_hubpath_pose(nw_hp.view, nw_hp.trail, nw_hubpath_smooth(nw_hp.trailing));
    }
    float pos[3] = { nw_hp.view.pos.x, nw_hp.view.pos.y, nw_hp.view.pos.z };
    float look[3] = { nw_hp.view.look.x, nw_hp.view.look.y, nw_hp.view.look.z };
    int x, y;
    nw_hubgem_aim(pos, look, &x, &y);
    cam->pos = nw_hp.view.pos;
    cam->newpos = cam->pos;
    cam->xrot = x;
    cam->yrot = y;
    cam->zrot = 0;
    cam->new_xrot = (u16)x;
    cam->new_yrot = (u16)y;
    cam->new_zrot = 0;
    NuMtxSetIdentity(&cam->m);
    NuMtxTranslate(&cam->m, &cam->pos);
    NuMtxPreRotateY(&cam->m, y);
    NuMtxPreRotateX(&cam->m, x);
    cam->vX.x = cam->m._00;
    cam->vX.y = cam->m._01;
    cam->vX.z = cam->m._02;
    cam->vY.x = cam->m._10;
    cam->vY.y = cam->m._11;
    cam->vY.z = cam->m._12;
    cam->vZ.x = cam->m._20;
    cam->vZ.y = cam->m._21;
    cam->vZ.z = cam->m._22;
    pNuCam->mtx = cam->m;
    NuCameraSet(pNuCam);
    cam->hdg_to_player = (u16)NuAtan2D(o->pos.x - cam->pos.x, o->pos.z - cam->pos.z);
    nw_hubpath_layout(false);
    return true;
}
