#include "port/statehash.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include <SDL3/SDL.h>

#include "nu_types.h"

#include "game/creature.h"
#include "game/gametypes.h"
#include "port/level.h"
#include "shim/shim.h"

extern struct creature_s Character[9], *player;
extern struct cammtx_s GameCam[];
extern struct cratecube_s Crate[];
extern struct gtimer_s GameTimer, GlobalTimer, TimeTrialTimer;
extern struct game_s Game;
extern s32 qseed, Level, CRATECOUNT, TimeTrial;

#define NW_HASH_START 0x811C9DC5u
#define NW_HASH_PRIME 0x01000193u
/* first..last: no pointer, no padding */
#define NW_HASH_SPAN(h, type, p, first, last) \
    nw_hash(h, (const unsigned char *)(p) + offsetof(type, first), \
            offsetof(type, last) + sizeof((p)->last) - offsetof(type, first))

static struct {
    FILE *file;
    int lines;
    SDL_AtomicInt vblank;
} nw_sh;

static uint32_t nw_hash(uint32_t h, const void *data, size_t size)
{
    const unsigned char *p = data;
    for (size_t i = 0; i < size; i++) {
        h = (h ^ p[i]) * NW_HASH_PRIME;
    }
    return h;
}

/* draw_frame and the rail position are left out */
static uint32_t nw_hash_obj(uint32_t h, const struct obj_s *obj)
{
    h = nw_hash(h, &obj->anim, sizeof(obj->anim));
    h = NW_HASH_SPAN(h, struct obj_s, obj, character, frame);
    return NW_HASH_SPAN(h, struct obj_s, obj, pos, touch);
}

bool nw_state_hash_start(const char *path, int lines)
{
    nw_state_hash_stop();
    nw_sh.lines = lines;
    nw_sh.file = fopen(path, "wb");
    if (nw_sh.file) {
        fputs("# vblank frame level trial global game qseed rand player camera timers crates creatures\n", nw_sh.file);
    }
    return nw_sh.file != NULL;
}

void nw_state_hash_stop(void)
{
    if (nw_sh.file) {
        fclose(nw_sh.file);
    }
    nw_sh.file = NULL;
    SDL_SetAtomicInt(&nw_sh.vblank, 0);
}

bool nw_state_hash_done(void)
{
    return !nw_sh.file || !nw_sh.lines || SDL_GetAtomicInt(&nw_sh.vblank) >= nw_sh.lines;
}

static void nw_state_groups(uint32_t h[5])
{
    for (int i = 0; i < 5; i++) {
        h[i] = NW_HASH_START;
    }
    if (player) {
        h[0] = nw_hash_obj(h[0], &player->obj);
    }
    h[1] = NW_HASH_SPAN(h[1], struct cammtx_s, &GameCam[0], m, hdg_to_player);
    h[2] = nw_hash(h[2], &GameTimer, sizeof(GameTimer));
    h[2] = nw_hash(h[2], &TimeTrialTimer, sizeof(TimeTrialTimer));
    for (int i = 0; i < CRATECOUNT; i++) {
        h[3] = NW_HASH_SPAN(h[3], struct cratecube_s, &Crate[i], pos0, colbox);
    }
    for (int i = 1; i < 9; i++) {
        if (Character[i].on && Character[i].used) {
            h[4] = nw_hash_obj(h[4], &Character[i].obj);
        }
    }
}

void nw_state_hash_vblank(void)
{
    int vblank = SDL_GetAtomicInt(&nw_sh.vblank);
    if (!nw_sh.file || (nw_sh.lines && vblank >= nw_sh.lines) || (nw_level_arrival() >= 0 && !nw_level_arrived())) {
        return;
    }
    uint32_t h[5];
    nw_state_groups(h);
    fprintf(nw_sh.file, "%d %u %d %d %u %08x %04x %08x %08x %08x %08x %08x %08x\n", vblank,
            (unsigned)GameTimer.frame, (int)Level, (int)TimeTrial, (unsigned)GlobalTimer.frame,
            nw_hash(NW_HASH_START, &Game, sizeof(Game)), (unsigned)qseed & 0xFFFF, nw_newlib_rand(), h[0], h[1], h[2],
            h[3], h[4]);
    SDL_SetAtomicInt(&nw_sh.vblank, vblank + 1);
}
