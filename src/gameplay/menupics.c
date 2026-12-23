#include "gameplay/menupics.h"

#include <SDL3/SDL.h>

#include "gameplay/previews.h"
#include "gfx/rndr.h"
#include "nu3d/nutex.h"
#include "platform/log.h"

/* Declared by no header. */
extern struct nutexslot_s *tinfo;

#define NW_MENUPICS_WIDTH 1024
#define NW_MENUPICS_LEVELS 4

typedef struct NwMenuPicSlot {
    int picture;
    bool ready;
    uint32_t used;
    NwMenuPic pic;
} NwMenuPicSlot;

static struct {
    NwMenuPicSlot slot[NW_MENUPICS];
    uint32_t clock;
    uint64_t failed, warned;
    SDL_Thread *thread;
    NwMenuPicSlot *loading;
    SDL_AtomicInt done;
    char *path; /* the worker's until done */
    NwGpuTex *gpu;
} nw_menupics;

static NwMenuPicSlot *nw_menupics_find(int picture)
{
    for (int i = 0; i < NW_MENUPICS; i++) {
        NwMenuPicSlot *s = &nw_menupics.slot[i];
        if (s->used && s->picture == picture) {
            return s;
        }
    }
    return NULL;
}

static int SDLCALL nw_menupics_load(void *user)
{
    (void)user;
    nw_menupics.gpu = nw_previews_decode(nw_menupics.path, NULL, NW_MENUPICS_WIDTH, NW_MENUPICS_LEVELS);
    if (!nw_menupics.gpu && !(nw_menupics.warned >> nw_menupics.loading->picture & 1)) {
        nw_log_warn(NW_LOG_LOAD, "menu pictures: %s: %s", nw_menupics.path, SDL_GetError());
    }
    SDL_SetAtomicInt(&nw_menupics.done, 1);
    return 0;
}

static void nw_menupics_drop(NwMenuPicSlot *s)
{
    nw_menupics.failed |= UINT64_C(1) << s->picture;
    nw_menupics.warned |= UINT64_C(1) << s->picture;
    s->used = 0;
}

static void nw_menupics_start(NwMenuPicSlot *s, int picture)
{
    s->picture = picture;
    s->used = nw_menupics.clock;
    s->ready = false;
    nw_menupics.path = nw_previews_path(picture, nw_previews_is_boss(picture) ? NW_PREVIEW_FIGHTER : NW_PREVIEW_LEVEL);
    nw_menupics.loading = s;
    SDL_SetAtomicInt(&nw_menupics.done, 0);
    nw_menupics.thread = nw_menupics.path ? SDL_CreateThread(nw_menupics_load, "menu pictures", NULL) : NULL;
    if (!nw_menupics.thread) {
        SDL_free(nw_menupics.path);
        nw_menupics.path = NULL;
        nw_menupics_drop(s);
    }
}

static void nw_menupics_end(void)
{
    SDL_WaitThread(nw_menupics.thread, NULL);
    nw_menupics.thread = NULL;
    SDL_free(nw_menupics.path);
    nw_menupics.path = NULL;
}

static void nw_menupics_poll(void)
{
    if (!nw_menupics.thread || !SDL_GetAtomicInt(&nw_menupics.done)) {
        return;
    }
    nw_menupics_end();
    NwMenuPicSlot *s = nw_menupics.loading;
    NwGpuTex *gpu = nw_menupics.gpu;
    nw_menupics.gpu = NULL;
    if (gpu && !s->pic.tid) {
        struct nutex_s spec = { 3, 128, 128, 1, NULL, NULL };
        s->pic.tid = NuTexCreate(&spec);
    }
    if (!gpu || !s->pic.tid) {
        if (gpu) {
            nw_tex_free(&gpu->tex);
        }
        SDL_free(gpu);
        nw_menupics_drop(s);
        return;
    }
    struct nups2tex_s *t = &tinfo[s->pic.tid - 1].ps2tex;
    t->mipcount = (int)gpu->tex.nlevels;
    t->psm = t->uppsm = 0;
    t->tcc = 1;
    s->pic.width = (int)gpu->tex.levels[0].width;
    s->pic.height = (int)gpu->tex.levels[0].height;
    s->ready = true;
    nw_ps2tx_set(t, gpu);
}

static NwMenuPicSlot *nw_menupics_oldest(void)
{
    NwMenuPicSlot *s = &nw_menupics.slot[0];
    for (int i = 1; i < NW_MENUPICS; i++) {
        s = nw_menupics.slot[i].used < s->used ? &nw_menupics.slot[i] : s;
    }
    return s->used != nw_menupics.clock ? s : NULL;
}

void nw_menupics_want(const NwPaint *p)
{
    int next = -1;
    nw_menupics_poll();
    nw_menupics.clock++;
    for (int k = 0; k < p->n; k++) {
        const NwPaintItem *i = &p->item[k];
        if (i->kind != NW_PAINT_RECT || i->layer != NW_LAYER_PICTURE) {
            continue;
        }
        NwMenuPicSlot *s = nw_menupics_find(i->picture);
        if (s) {
            s->used = nw_menupics.clock;
        } else if (next < 0 && !(nw_menupics.failed >> i->picture & 1)) {
            next = i->picture;
        }
    }
    NwMenuPicSlot *s = next >= 0 && !nw_menupics.thread ? nw_menupics_oldest() : NULL;
    if (s) {
        nw_menupics_start(s, next);
    }
}

void nw_menupics_retry(void)
{
    nw_menupics.failed = 0;
}

uint64_t nw_menupics_ready(void)
{
    uint64_t ready = 0;
    for (int i = 0; i < NW_MENUPICS; i++) {
        const NwMenuPicSlot *s = &nw_menupics.slot[i];
        ready |= s->used && s->ready ? UINT64_C(1) << s->picture : 0;
    }
    return ready;
}

bool nw_menupics_get(int picture, NwMenuPic *pic)
{
    const NwMenuPicSlot *s = nw_menupics_find(picture);
    if (!s || !s->ready) {
        return false;
    }
    *pic = s->pic;
    return true;
}

void nw_menupics_release(void)
{
    if (nw_menupics.thread) {
        nw_menupics_end();
    }
    if (nw_menupics.gpu) {
        nw_tex_free(&nw_menupics.gpu->tex);
        SDL_free(nw_menupics.gpu);
        nw_menupics.gpu = NULL;
    }
    SDL_zeroa(nw_menupics.slot);
    nw_menupics.failed = 0;
}
