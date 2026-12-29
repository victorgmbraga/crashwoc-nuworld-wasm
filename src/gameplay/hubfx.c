#include "gameplay/hubfx.h"

#include <math.h>

#include <SDL3/SDL.h>

#include "gamelib/debris.h"
#include "nu_types.h"
#include "platform/log.h"

void AddDebrisEffect(s32 *key, s32 type, f32 x, f32 y, f32 z);
void DebFreeInstantly(s32 *key);
s32 LookupDebrisEffect(char *name);
void DebrisSetTrigger(s32 key, s32 trigger, s32 param, f32 value);
void DebrisSetGroupID(s32 key, s16 groupid);
void DebrisOrientation(s32 key, s16 rotz, s16 roty);
void DebrisEmitterOrientation(s32 key, s16 rotz, s16 roty);

/* gamelib/edptl.c's */
struct edppptl_s {
    struct nuvec_s pos;
    int type;
    int debris;
    short rotz;
    short roty;
    short emitrotz;
    short emitroty;
    int offset;
    char name[0x10];
    int switchtype;
    int switchid;
    float switchvar;
    short refrotz;
    short refroty;
    float bounceoffset;
    float bouncefactor;
    short group;
    char pad4A[0x2];
};
extern struct edppptl_s edpp_ptls[256];
extern s32 effect_types_used;

#define NW_HUBFX_KEYS 112
#define NW_HUBFX_ROW 3
#define NW_HUBFX_STEP 2.5f
#define NW_HUBFX_SEEN 90.0f
#define NW_HUBFX_TYPES 16

static struct {
    const NwHubFx *fx;
    int n;
    bool shown;
    s32 key[NW_HUBFX_KEYS];
    int nkeys;
    struct debinfo_s type[NW_HUBFX_TYPES];
    s32 from[NW_HUBFX_TYPES], slot[NW_HUBFX_TYPES];
    int ntypes;
} nw_fx;

static s32 nw_hubfx_far(s32 t)
{
    for (int i = 0; i < nw_fx.ntypes; i++) {
        if (nw_fx.from[i] == t) {
            return nw_fx.slot[i];
        }
    }
    if (nw_fx.ntypes >= NW_HUBFX_TYPES || effect_types_used < 1 || effect_types_used > 127) {
        return t;
    }
    struct debinfo_s *d = &nw_fx.type[nw_fx.ntypes];
    *d = *debtab[t];
    d->cutoff = SDL_max(d->cutoff, NW_HUBFX_SEEN);
    d->DmaDebTypePointer = NULL;
    d->variable_key = -1;
    nw_fx.from[nw_fx.ntypes] = t;
    nw_fx.slot[nw_fx.ntypes] = effect_types_used;
    debtab[effect_types_used] = d;
    nw_fx.ntypes++;
    return effect_types_used++;
}

static bool nw_hubfx_starts(const char *name, const char *with)
{
    return SDL_strncmp(name, with, SDL_strlen(with)) == 0;
}

static const struct edppptl_s *nw_hubfx_placed(s32 type)
{
    for (int i = 0; i < 256; i++) {
        if (edpp_ptls[i].debris != -1 && edpp_ptls[i].type == type) {
            return &edpp_ptls[i];
        }
    }
    return NULL;
}

static void nw_hubfx_emitter(s32 type, const struct edppptl_s *as, float x, float y, float z)
{
    if (nw_fx.nkeys >= NW_HUBFX_KEYS) {
        return;
    }
    s32 key = -1;
    AddDebrisEffect(&key, type, x, y, z);
    if (key == -1) {
        return;
    }
    if (as) {
        DebrisOrientation(key, as->rotz, as->roty);
        DebrisEmitterOrientation(key, as->emitrotz, as->emitroty);
    }
    debkeydata[key].instances = 0;
    DebrisSetTrigger(key, 0, -1, 0.0f);
    DebrisSetGroupID(key, 0);
    for (int s = 0; s < 4; s++) {
        debkeydata[key].sound_next[s] = 0;
    }
    nw_fx.key[nw_fx.nkeys++] = key;
}

static void nw_hubfx_place(const NwHubFx *f)
{
    s32 t = LookupDebrisEffect((char *)f->ptl);
    if (t < 1 || t > 127 || !debtab[t]) {
        nw_log_debug(NW_LOG_GAME, "hub path: no particle type %s", f->ptl);
        return;
    }
    const struct debinfo_s *d = debtab[t];
    if (d->ival_on + d->ival_off == 0 && !d->ival_on_ran && !d->ival_off_ran) {
        return;
    }
    bool rises = nw_hubfx_starts(f->ptl, "FIRE");
    bool falls = nw_hubfx_starts(f->ptl, "RAIN") || nw_hubfx_starts(f->ptl, "SNOW") || nw_hubfx_starts(f->ptl, "WATER");
    float y = rises ? f->mid.y - f->half.y : falls ? f->mid.y + f->half.y : f->mid.y;
    int nx = SDL_clamp((int)ceilf(f->half.x / NW_HUBFX_STEP), 1, NW_HUBFX_ROW);
    int nz = SDL_clamp((int)ceilf(f->half.z / NW_HUBFX_STEP), 1, NW_HUBFX_ROW);
    s32 seen = nw_hubfx_far(t);
    const struct edppptl_s *as = nw_hubfx_placed(t);
    for (int a = 0; a < nx; a++) {
        for (int b = 0; b < nz; b++) {
            nw_hubfx_emitter(seen, as, f->mid.x + f->half.x * ((2.0f * (float)a + 1.0f) / (float)nx - 1.0f), y,
                             f->mid.z + f->half.z * ((2.0f * (float)b + 1.0f) / (float)nz - 1.0f));
        }
    }
}

static void nw_hubfx_free(void)
{
    for (int i = 0; i < nw_fx.nkeys; i++) {
        s32 key = nw_fx.key[i];
        bool mine = false;
        for (int t = 0; t < nw_fx.ntypes && key >= 0 && key < 256; t++) {
            mine = mine || debkeydata[key].type == nw_fx.slot[t];
        }
        if (mine && debkeydata[key].active) {
            DebFreeInstantly(&nw_fx.key[i]);
        }
    }
    nw_fx.nkeys = 0;
}

void nw_hubfx_start(const NwHubFx *fx, int n)
{
    nw_fx.fx = fx;
    nw_fx.n = n;
    nw_fx.nkeys = nw_fx.ntypes = 0;
    nw_fx.shown = false;
}

void nw_hubfx_show(bool show)
{
    if (show == nw_fx.shown) {
        return;
    }
    nw_fx.shown = show;
    if (!show) {
        nw_hubfx_free();
        return;
    }
    for (int i = 0; i < nw_fx.n; i++) {
        nw_hubfx_place(&nw_fx.fx[i]);
    }
}
