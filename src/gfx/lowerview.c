#include "gfx/lowerview.h"

#include <math.h>

#include <SDL3/SDL.h>
#ifdef SDL_PLATFORM_ANDROID
#include <sys/resource.h>
#endif

#define NW_LOWER_LETTERS 256
#define NW_LOWER_MODELS 24
#define NW_LOWER_TONES (NW_TONE_DIM + 1)
#define NW_LOWER_SPRITES 256
#define NW_LOWER_REST 40
#define NW_LOWER_NICE 10
#define NW_LOWER_SS 3
#define NW_LOWER_CELL (48.0f / 90.0f)
#define NW_LOWER_FIT 0.96f
#define NW_LOWER_LIT (-1)
#define NW_LOWER_UNLIT (-2)

typedef struct NwLowerArt {
    NwPortraitMesh mesh;
    NwPortraitLook look;
    uint32_t face, dark;
    int model;
    float mid[2], side;
} NwLowerArt;

typedef struct NwLowerSprite {
    uint32_t key;
    int px;
    NwSoftImage image;
} NwLowerSprite;

static struct {
    NwLowerShow show;
    void *user;
    SDL_AtomicInt size, view, used;
    SDL_Mutex *lock;
    SDL_Condition *wake;
    SDL_Thread *thread;
    bool fresh, quit, ready_letters;
    int ready_models;
    NwPaint next;
    NwLowerArt letter[NW_LOWER_LETTERS], model[NW_LOWER_MODELS];
    int models;
    bool lettered;
    NwPortraitSurface tone[NW_LOWER_TONES];
} nw_lower;

static struct {
    NwPaint paint;
    NwSoftImage picture;
    NwLowerSprite sprite[NW_LOWER_SPRITES];
    int sprites, models;
    bool lettered;
} nw_lower_own;

void nw_lowerview_start(NwLowerShow show, void *user)
{
    nw_lower.show = show;
    nw_lower.user = user;
}

void nw_lowerview_size(int w, int h)
{
    const bool on = w > 0 && h > 0 && w <= NW_LOWER_SIDE && h <= NW_LOWER_SIDE;
    SDL_SetAtomicInt(&nw_lower.size, on ? w << 16 | h : 0);
    SDL_AddAtomicInt(&nw_lower.view, 1);
    if (on) {
        SDL_SetAtomicInt(&nw_lower.used, 1);
    }
}

bool nw_lowerview_used(void)
{
    return SDL_GetAtomicInt(&nw_lower.used) != 0;
}

bool nw_lowerview_wanted(uint32_t *view, float *width)
{
    *view = (uint32_t)SDL_GetAtomicInt(&nw_lower.view);
    const int size = SDL_GetAtomicInt(&nw_lower.size);
    if (!nw_lower.show || !size) {
        return false;
    }
    *width = NW_PAINT_HEIGHT * (float)(size >> 16) / (float)(size & 0xFFFF);
    return true;
}

static void nw_lower_bounds(NwLowerArt *a)
{
    float lo[2] = { 1e30f, 1e30f }, hi[2] = { -1e30f, -1e30f };
    for (uint32_t t = 0; t < a->mesh.ntri; t++) {
        for (int k = 0; k < 3; k++) {
            const float *p = a->mesh.v[a->mesh.tri[t][k]].p;
            for (int i = 0; i < 2; i++) {
                lo[i] = SDL_min(lo[i], p[i]);
                hi[i] = SDL_max(hi[i], p[i]);
            }
        }
    }
    a->mid[0] = (lo[0] + hi[0]) * 0.5f;
    a->mid[1] = (lo[1] + hi[1]) * 0.5f;
    a->side = SDL_max(hi[0] - lo[0], hi[1] - lo[1]);
}

static void nw_lower_mesh_free(NwPortraitMesh *m)
{
    for (uint32_t i = 0; i < m->nsurf; i++) {
        SDL_free(m->surf[i].rgba);
    }
    SDL_free(m->v);
    SDL_free(m->tri);
    SDL_free(m->surf);
    SDL_zerop(m);
}

static void nw_lower_take(NwLowerArt *a, NwPortraitMesh *m)
{
    a->mesh = *m;
    nw_lower_bounds(a);
    SDL_zerop(m);
}

void nw_lowerview_tone(NwTone tone, NwPortraitSurface *s)
{
    if (!nw_lower.lettered) {
        SDL_free(nw_lower.tone[tone].rgba);
        nw_lower.tone[tone] = *s;
        SDL_zerop(s);
    }
    SDL_free(s->rgba);
    SDL_zerop(s);
}

void nw_lowerview_letter(uint8_t letter, NwPortraitMesh *m, uint32_t face)
{
    NwLowerArt *a = &nw_lower.letter[letter];
    if (!nw_lower.lettered && m->ntri && !a->mesh.ntri) {
        a->look = (NwPortraitLook){ .fit = NW_LOWER_FIT, .flat = true };
        a->face = face;
        nw_lower_take(a, m);
    }
    nw_lower_mesh_free(m);
}

void nw_lowerview_lettered(void)
{
    nw_lower.lettered = true;
}

void nw_lowerview_model(int model, NwPortraitMesh *m, const NwPortraitLook *look, uint32_t dark)
{
    if (m->ntri && nw_lower.models < NW_LOWER_MODELS && !nw_lowerview_has_model(model)) {
        NwLowerArt *a = &nw_lower.model[nw_lower.models++];
        a->look = *look;
        a->model = model;
        a->dark = dark;
        nw_lower_take(a, m);
    }
    nw_lower_mesh_free(m);
}

bool nw_lowerview_has_model(int model)
{
    for (int i = 0; i < nw_lower.models; i++) {
        if (nw_lower.model[i].model == model) {
            return true;
        }
    }
    return false;
}

bool nw_lowerview_has_letters(void)
{
    return nw_lower.lettered;
}

static void nw_lower_forget(void)
{
    for (int i = 0; i < nw_lower_own.sprites; i++) {
        nw_soft_free(&nw_lower_own.sprite[i].image);
    }
    nw_lower_own.sprites = 0;
}

static bool nw_lower_render(NwSoftImage *to, const NwPortraitMesh *m, const NwPortraitLook *look, int px)
{
    uint8_t *abgr = nw_portrait_render(m, look, px, NW_LOWER_SS);
    if (!abgr || !nw_soft_make(to, px, px)) {
        SDL_free(abgr);
        return false;
    }
    for (size_t i = 0; i < (size_t)px * (size_t)px * 4; i += 4) {
        const unsigned a = abgr[i];
        for (int k = 0; k < 3; k++) {
            to->rgba[i + (size_t)k] = (uint8_t)((abgr[i + 3 - (size_t)k] * a + 127) / 255);
        }
        to->rgba[i + 3] = (uint8_t)a;
    }
    SDL_free(abgr);
    return true;
}

static bool nw_lower_dress(NwSoftImage *to, const NwLowerArt *a, int tone, int px)
{
    NwPortraitMesh m = a->mesh;
    m.surf = SDL_calloc(SDL_max(m.nsurf, 1), sizeof(*m.surf));
    if (!m.surf) {
        return false;
    }
    for (uint32_t i = 0; i < m.nsurf; i++) {
        const bool face = i < 32 && a->face >> i & 1;
        m.surf[i] = tone >= 0 && face ? nw_lower.tone[tone] : a->mesh.surf[i];
        if (tone == NW_LOWER_UNLIT) {
            m.surf[i] = (NwPortraitSurface){ .cutout = a->mesh.surf[i].cutout };
            for (int k = 0; k < 3; k++) {
                m.surf[i].tint[k] = (float)(a->dark >> (16 - 8 * k) & 0xFF) / 255.0f;
            }
        }
    }
    const bool ok = nw_lower_render(to, &m, &a->look, px);
    SDL_free(m.surf);
    return ok;
}

static const NwSoftImage *nw_lower_sprite(uint32_t key, const NwLowerArt *a, int tone, float side)
{
    const int px = SDL_clamp((int)ceilf(side), 1, NW_LOWER_SIDE / 4);
    for (int i = 0; i < nw_lower_own.sprites; i++) {
        if (nw_lower_own.sprite[i].key == key && nw_lower_own.sprite[i].px == px) {
            return &nw_lower_own.sprite[i].image;
        }
    }
    if (nw_lower_own.sprites == NW_LOWER_SPRITES) {
        nw_lower_forget();
    }
    NwLowerSprite *s = &nw_lower_own.sprite[nw_lower_own.sprites];
    s->key = key;
    s->px = px;
    if (!nw_lower_dress(&s->image, a, tone, px)) {
        return NULL;
    }
    nw_lower_own.sprites++;
    return &s->image;
}

static void nw_lower_text(NwSoftImage *to, const NwPaintItem *i, float px)
{
    const float cell = i->size * NW_LOWER_CELL * px;
    float x = i->x * px;
    const float y = (i->y + i->h * 0.5f) * px;
    for (const char *c = i->text; *c; c++) {
        const NwLowerArt *a = &nw_lower.letter[(uint8_t)*c];
        const float wide = (*c == ':' || *c == '.' ? 0.5f : 1.0f) * cell * i->narrow;
        const float side = a->side * cell / NW_LOWER_FIT;
        const NwSoftImage *s = a->mesh.ntri && side > 0.0f
                                   ? nw_lower_sprite(0x20000u | (uint32_t)i->tone << 8 | (uint8_t)*c, a, i->tone, side)
                                   : NULL;
        if (s) {
            nw_soft_draw(to, s, x + wide * 0.5f + (a->mid[0] * cell - side * 0.5f) * i->narrow,
                         y - a->mid[1] * cell - side * 0.5f, side * i->narrow, side);
        }
        x += wide;
    }
}

static void nw_lower_model(NwSoftImage *to, const NwPaintItem *i, float px)
{
    for (int k = 0; k < nw_lower_own.models; k++) {
        const NwLowerArt *a = &nw_lower.model[k];
        const NwSoftImage *s = a->model == i->model
                                   ? nw_lower_sprite((uint32_t)i->dark << 16 | (uint32_t)a->model, a,
                                                     i->dark ? NW_LOWER_UNLIT : NW_LOWER_LIT, i->w * px)
                                   : NULL;
        if (s) {
            nw_soft_draw(to, s, i->x * px, i->y * px, i->w * px, i->h * px);
            return;
        }
    }
}

static void nw_lower_picture(NwSoftImage *to, const NwPaint *p)
{
    const float px = (float)to->h / NW_PAINT_HEIGHT;
    const uint32_t black[4] = { 0xFF, 0xFF, 0xFF, 0xFF };
    nw_soft_rect(to, 0.0f, 0.0f, (float)to->w, (float)to->h, black);
    for (int layer = 0; layer < NW_LAYER_COUNT; layer++) {
        for (int k = 0; k < p->n; k++) {
            const NwPaintItem *i = &p->item[k];
            if (i->kind == NW_PAINT_RECT && i->layer == layer) {
                nw_soft_rect(to, i->x * px, i->y * px, i->w * px, i->h * px, i->rgba);
            }
        }
    }
    for (int k = 0; k < p->n; k++) {
        const NwPaintItem *i = &p->item[k];
        if (i->kind == NW_PAINT_MODEL) {
            nw_lower_model(to, i, px);
        } else if (i->kind == NW_PAINT_TEXT && nw_lower_own.lettered) {
            nw_lower_text(to, i, px);
        }
    }
}

static void nw_lower_step(void)
{
    const int size = SDL_GetAtomicInt(&nw_lower.size), w = size >> 16, h = size & 0xFFFF;
    NwSoftImage *to = &nw_lower_own.picture;
    if (!size) {
        return;
    }
    if (to->w != w || to->h != h) {
        nw_lower_forget();
        nw_soft_free(to);
        if (!nw_soft_make(to, w, h)) {
            return;
        }
    }
    nw_lower_picture(to, &nw_lower_own.paint);
    nw_lower.show(nw_lower.user, to);
}

static int SDLCALL nw_lower_run(void *user)
{
    (void)user;
#ifdef SDL_PLATFORM_ANDROID
    setpriority(PRIO_PROCESS, 0, NW_LOWER_NICE);
#else
    SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
#endif
    SDL_LockMutex(nw_lower.lock);
    while (nw_lower.fresh || !nw_lower.quit) {
        if (!nw_lower.fresh) {
            SDL_WaitCondition(nw_lower.wake, nw_lower.lock);
            continue;
        }
        nw_lower_own.paint = nw_lower.next;
        nw_lower_own.models = nw_lower.ready_models;
        nw_lower_own.lettered = nw_lower.ready_letters;
        nw_lower.fresh = false;
        SDL_UnlockMutex(nw_lower.lock);
        nw_lower_step();
        SDL_Delay(NW_LOWER_REST);
        SDL_LockMutex(nw_lower.lock);
    }
    SDL_UnlockMutex(nw_lower.lock);
    return 0;
}

static bool nw_lower_ready(void)
{
    if (!nw_lower.lock) {
        nw_lower.lock = SDL_CreateMutex();
        nw_lower.wake = SDL_CreateCondition();
    }
    return nw_lower.lock && nw_lower.wake;
}

void nw_lowerview_draw(const NwPaint *p)
{
    if (!nw_lower_ready()) {
        return;
    }
    SDL_LockMutex(nw_lower.lock);
    nw_lower.next = *p;
    nw_lower.ready_models = nw_lower.models;
    nw_lower.ready_letters = nw_lower.lettered;
    nw_lower.fresh = true;
    SDL_SignalCondition(nw_lower.wake);
    SDL_UnlockMutex(nw_lower.lock);
    if (!nw_lower.thread) {
        nw_lower.thread = SDL_CreateThread(nw_lower_run, "lower screen", NULL);
    }
}

void nw_lowerview_stop(void)
{
    if (nw_lower.thread) {
        SDL_LockMutex(nw_lower.lock);
        nw_lower.quit = true;
        SDL_SignalCondition(nw_lower.wake);
        SDL_UnlockMutex(nw_lower.lock);
        SDL_WaitThread(nw_lower.thread, NULL);
    }
    SDL_DestroyMutex(nw_lower.lock);
    SDL_DestroyCondition(nw_lower.wake);
    for (int i = 0; i < NW_LOWER_LETTERS; i++) {
        nw_lower_mesh_free(&nw_lower.letter[i].mesh);
    }
    for (int i = 0; i < NW_LOWER_MODELS; i++) {
        nw_lower_mesh_free(&nw_lower.model[i].mesh);
    }
    for (int i = 0; i < NW_LOWER_TONES; i++) {
        SDL_free(nw_lower.tone[i].rgba);
    }
    nw_lower_forget();
    nw_soft_free(&nw_lower_own.picture);
    SDL_zero(nw_lower);
    SDL_zero(nw_lower_own);
}
