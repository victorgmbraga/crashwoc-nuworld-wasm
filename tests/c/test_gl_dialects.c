/* One frame of everything the renderer draws, in each GL dialect: the pictures match, also after a lost context. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "data/image_tables.h"
#include "frontend/debug.h"
#include "gfx/backend.h"
#include "gfx/gl.h"
#include "gfx/packet.h"
#include "platform/platform.h"

#define WIDTH 640
#define HEIGHT 512
#define COLS 8
#define ROWS 6
#define CELL_W (WIDTH / COLS)
#define CELL_H (HEIGHT / ROWS)
#define DEPTH 10.0f
#define FOCAL 400.0f
#define GRID 32 /* a skin of over 2048 deltas, more than a row of the 2D texture that replaces a texture buffer */
#define TARGET 0x100
#define TARGET_Z 0x200
#define VOLUMES 0x300
#define SCRATCH 0x400
#define MENU_BAR 64 /* window rows with the overlay's frame rate */

/* platform.c's window icon */
const unsigned char nw_icon_png[1];
const size_t nw_icon_png_size = 0;

void nw_log_restore(void)
{
}

void nw_crash_phase(const char *what, unsigned i, unsigned n)
{
    (void)what;
    (void)i;
    (void)n;
}

enum { TEX_CLUT, TEX_COLOUR, TEX_ALPHA, TEX_PALETTE, TEXTURES };

typedef struct Objects {
    NwGpuMesh *mesh, *spare;
    NwGpuSkin *skin;
    NwGpuSprites *faceon, *facey;
    NwGpuTex *tex[TEXTURES];
} Objects;

typedef struct Picture {
    SDL_Surface *back;
    uint8_t *window;
    int w, h;
} Picture;

static float wave(int i, int k)
{
    return sinf((float)i * 0.7f + (float)k * 1.3f);
}

/* Half a sphere bulging to the eye; n x n quads. */
static void sphere(int n, int i, int j, float pos[3])
{
    float a = ((float)i / (float)n - 0.5f) * 3.0f, b = ((float)j / (float)n - 0.5f) * 3.0f;
    pos[0] = sinf(a) * cosf(b);
    pos[1] = sinf(b);
    pos[2] = -cosf(a) * cosf(b);
}

static uint32_t *sphere_tris(int n)
{
    uint32_t *tris = SDL_malloc((size_t)(n * n) * 6 * sizeof(*tris)), *t = tris;
    for (int j = 0; j < n; j++) {
        for (int i = 0; i < n; i++) {
            uint32_t v = (uint32_t)(j * (n + 1) + i), d = (uint32_t)n + 1;
            const uint32_t quad[6] = { v, v + 1, v + d, v + 1, v + d + 1, v + d };
            memcpy(t, quad, sizeof(quad));
            t += 6;
        }
    }
    return tris;
}

static NwGpuMesh *make_mesh(void)
{
    enum { N = 10 };
    NwGpuMesh *m = SDL_calloc(1, sizeof(*m));
    m->mesh.nverts = (N + 1) * (N + 1);
    m->mesh.ntris = N * N * 2;
    m->mesh.uvrow = true;
    m->mesh.tris = sphere_tris(N);
    m->mesh.verts = SDL_calloc(m->mesh.nverts, sizeof(*m->mesh.verts));
    for (int j = 0; j <= N; j++) {
        for (int i = 0; i <= N; i++) {
            NwVifVertex *v = &m->mesh.verts[j * (N + 1) + i];
            sphere(N, i, j, v->pos);
            v->pos[3] = v->pos[0];
            v->tex[0] = (int16_t)(i * 8192 / N);
            v->tex[1] = (int16_t)(j * 8192 / N);
            v->tex[2] = (int16_t)(v->pos[1] * 4096.0f);
            v->tex[3] = (int16_t)(v->pos[2] * 4096.0f);
            v->col[0] = (uint8_t)(60 + 19 * i);
            v->col[1] = (uint8_t)(60 + 19 * j);
            v->col[2] = (uint8_t)(200 - 9 * i);
            v->col[3] = (uint8_t)(25 * i);
        }
    }
    return m;
}

static NwGpuSkin *make_skin(void)
{
    NwGpuSkin *s = SDL_calloc(1, sizeof(*s));
    NwVifSkin *k = &s->skin;
    k->nverts = (GRID + 1) * (GRID + 1);
    k->ntris = GRID * GRID * 2;
    k->ndeltas = k->nverts * 2;
    k->tris = sphere_tris(GRID);
    k->verts = SDL_calloc(k->nverts, sizeof(*k->verts));
    k->deltas = SDL_calloc(k->ndeltas, sizeof(*k->deltas));
    for (int j = 0; j <= GRID; j++) {
        for (int i = 0; i <= GRID; i++) {
            uint32_t n = (uint32_t)(j * (GRID + 1) + i);
            NwVifSkinVertex *v = &k->verts[n];
            sphere(GRID, i, j, v->pos);
            memcpy(v->nrm, v->pos, sizeof(v->nrm));
            v->uv[0] = 2.0f * (float)i / GRID;
            v->uv[1] = 2.0f * (float)j / GRID;
            for (int w = 0; w < 8; w++) {
                v->weight[w] = 4096;
                v->joint[w] = (uint8_t)((i / 4 + w) % 8);
            }
            v->nrmjoint = v->joint[0];
            v->ndeltas = 2;
            v->delta = n * 2;
            for (int d = 0; d < 2; d++) {
                float *delta = k->deltas[n * 2 + (uint32_t)d];
                for (int c = 0; c < 3; c++) {
                    delta[c] = 0.25f * v->pos[c] * wave(i + j * d, c);
                }
                delta[3] = (float)d;
            }
        }
    }
    return s;
}

static NwGpuSprites *make_sprites(bool facey)
{
    NwGpuSprites *s = SDL_calloc(1, sizeof(*s));
    s->sprites.facey = facey;
    s->sprites.count = 3;
    s->sprites.sprites = SDL_calloc(3, sizeof(*s->sprites.sprites));
    for (int i = 0; i < 3; i++) {
        NwVifSprite *sp = &s->sprites.sprites[i];
        *sp = (NwVifSprite){ { 0.6f * (float)(i - 1), 0.4f * (float)(i - 1), 0.0f },
                             { facey ? 0.3f : 1900.0f, facey ? 0.4f : 1500.0f },
                             { (uint8_t)(100 + 50 * i), 128, (uint8_t)(200 - 50 * i), 100 } };
    }
    return s;
}

static NwGpuTex *make_tex(int kind)
{
    NwGpuTex *t = SDL_calloc(1, sizeof(*t));
    uint32_t size = kind == TEX_CLUT ? 64 : 32;
    t->tex.tcc = kind != TEX_COLOUR;
    t->tex.ncolours = kind == TEX_CLUT || kind == TEX_PALETTE ? 256 : 0;
    t->tex.nlevels = kind == TEX_CLUT ? 4 : kind != TEX_PALETTE;
    for (int i = 0; i < 256; i++) {
        const uint8_t c[4] = { (uint8_t)i, (uint8_t)(255 - i), (uint8_t)(i * (kind == TEX_CLUT ? 5 : 3)),
                               (uint8_t)(64 + i / 4) };
        memcpy(t->tex.clut[i], c, 4);
    }
    for (uint32_t l = 0; l < t->tex.nlevels; l++) {
        uint32_t w = size >> l, texel = kind == TEX_CLUT ? 1 : 4;
        uint8_t *p = SDL_malloc((size_t)w * w * texel);
        t->tex.levels[l] = (NwTexLevel){ w, w, p };
        for (uint32_t y = 0; y < w; y++) {
            for (uint32_t x = 0; x < w; x++) {
                bool dark = ((x << l) / 8 + (y << l) / 8) & 1;
                if (texel == 1) {
                    *p++ = (uint8_t)((x << l) * 3 + (dark ? 0 : 60) + l * 8);
                } else {
                    *p++ = (uint8_t)(x * 8);
                    *p++ = (uint8_t)(y * 8);
                    *p++ = dark ? 40 : 180;
                    *p++ = (uint8_t)((x + y) * 4);
                }
            }
        }
    }
    return t;
}

static void make_objects(Objects *o)
{
    *o = (Objects){ make_mesh(), make_mesh(), make_skin(), make_sprites(false), make_sprites(true), { NULL } };
    /* The spare one goes before the context is lost: the list of what to upload again closes the gap. */
    nw_gpu_queue(NW_GPU_UPLOAD_MESH, o->spare);
    nw_gpu_queue(NW_GPU_UPLOAD_MESH, o->mesh);
    nw_gpu_queue(NW_GPU_UPLOAD_SKIN, o->skin);
    nw_gpu_queue(NW_GPU_UPLOAD_SPRITES, o->faceon);
    nw_gpu_queue(NW_GPU_UPLOAD_SPRITES, o->facey);
    for (int i = 0; i < TEXTURES; i++) {
        o->tex[i] = make_tex(i);
        nw_gpu_queue(NW_GPU_UPLOAD_TEX, o->tex[i]);
    }
}

/* Two empty packets: a free waits until one after it is drawn. */
static void free_objects(Objects *o)
{
    nw_gpu_queue(NW_GPU_FREE_MESH, o->mesh);
    nw_gpu_queue(NW_GPU_FREE_SKIN, o->skin);
    nw_gpu_queue(NW_GPU_FREE_SPRITES, o->faceon);
    nw_gpu_queue(NW_GPU_FREE_SPRITES, o->facey);
    for (int i = 0; i < TEXTURES; i++) {
        nw_gpu_queue(NW_GPU_FREE_TEX, o->tex[i]);
    }
    for (int i = 0; i < 2; i++) {
        nw_packet_publish(0);
        nw_backend_frame(800, 600, -1.0);
    }
}

static struct {
    NwPacket *p;
    const Objects *o;
    uint32_t view, light, uv, joints, weights;
    int cell;
} at;

static const NwVuProg tri = { "vu_load_tri_mpg", 0, 0 }, tricu = { "vu_load_tricu_mpg", 0, 0 },
                      trica = { "vu_load_trica_mpg", 0, 0 }, tricdv = { "vu_load_tricdv_mpg", 0, 0 },
                      xformuv = { "vu_load_xformuv_mpg", 0, 0 }, water = { "vu_load_water_mpg", 0, 0 },
                      wateruv = { "vu_load_wateruv_mpg", 0, 0 }, glass = { "vu_load_glass_mpg", 0, 0 };

static uint32_t add_view(int width, int height)
{
    uint32_t i;
    NwView *v = nw_packet_view(at.p, &i);
    memset(v, 0, sizeof(*v));
    v->xyoffset[0] = (2048 - width / 2) * 16;
    v->xyoffset[1] = (2048 - height / 2) * 16;
    v->scissor[2] = width - 1;
    v->scissor[3] = height - 1;
    v->vs[0] = FOCAL * 16.0f;
    v->vs[5] = -FOCAL * 16.0f;
    v->vs[8] = v->vs[9] = 2048.0f * 16.0f;
    v->vs[11] = 1.0f;
    v->vs[14] = 8388607.0f; /* Z 2^23 - 1 at a distance of 1 */
    v->faceon[0] = 0.96f;
    v->faceon[2] = -0.28f;
    v->faceon[1] = v->faceon[3] = 1.0f;
    v->cam[0] = v->cam[5] = v->cam[10] = v->cam[15] = 1.0f;
    v->cam[12] = 5.0f; /* not the menus' identity camera */
    return i;
}

static NwMtlSnap *add_mtl(NwCmd *c, int tex)
{
    NwMtlSnap *m = nw_packet_mtl(at.p, &c->mtl);
    memset(m, 0, sizeof(*m));
    m->gs = (NwMtlState){ .alpha = 0x44, .ztst = 2, .atst = 1, .mmag = 1, .mmin = 1 };
    m->diffuse[0] = 90.0f;
    m->diffuse[1] = 110.0f;
    m->diffuse[2] = 128.0f;
    m->diffuse[3] = 100.0f;
    m->tex = tex < 0 ? NULL : at.o->tex[tex];
    return m;
}

/* A command in the next cell, turned a little. */
static NwCmd *add(NwCmdOp op, const NwVuProg *mpg)
{
    NwCmd *c = nw_packet_cmd(at.p);
    float x = ((float)(at.cell % COLS) + 0.5f) * CELL_W - WIDTH / 2, y = ((float)(at.cell / COLS) + 0.5f) * CELL_H;
    c->op = (uint8_t)op;
    c->view = at.view;
    c->light = mpg == &xformuv || mpg == &glass ? at.uv : at.light;
    c->mtl = NW_MTL_NONE;
    c->mpg = mpg;
    c->local[0] = c->local[10] = 0.8f;
    c->local[2] = 0.6f;
    c->local[8] = -0.6f;
    c->local[5] = c->local[15] = 1.0f;
    c->local[12] = x * DEPTH / FOCAL;
    c->local[13] = (HEIGHT / 2 - y) * DEPTH / FOCAL;
    c->local[14] = DEPTH;
    at.cell++;
    return c;
}

static NwMtlSnap *add_mesh(const NwVuProg *mpg, int tex)
{
    NwCmd *c = add(NW_CMD_DRAW, mpg);
    c->mesh = at.o->mesh;
    return add_mtl(c, tex);
}

static NwCmd *add_skin(const NwVuProg *mpg, int tex, bool shapes)
{
    NwCmd *c = add(NW_CMD_SKIN, mpg);
    c->skin = at.o->skin;
    c->first = at.joints;
    c->count = 8;
    c->weights = at.weights;
    c->nweights = shapes ? 2 : 0;
    add_mtl(c, tex);
    return c;
}

static void set_surface(NwMtlSnap *m, int32_t addr, int tw, int th)
{
    m->tex = NULL;
    m->surf = (NwSurf){ .addr = addr, .tw = (uint16_t)tw, .th = (uint16_t)th };
    m->gs.wms = m->gs.wmt = 1;
}

/* What glass and water read at a pixel of the back buffer (VU 0x14-0x15). */
static void set_refraction(NwMtlSnap *m, bool of_water)
{
    set_surface(m, NW_SURF_BACK, 1024, 512);
    m->vu[2] = 0.05f;
    m->vu[4] = 1.0f / (16.0f * 1024.0f);
    m->vu[5] = 1.0f / (16.0f * 512.0f);
    if (of_water) {
        m->vu[6] = WIDTH;
        m->vu[7] = HEIGHT;
    } else {
        m->vu[0] = -(2048.0f - WIDTH / 2) / 1024.0f;
        m->vu[1] = -(2048.0f - HEIGHT / 2) / 512.0f;
        m->vu[6] = (float)WIDTH / 1024.0f;
        m->vu[7] = 1.0f;
    }
}

/* Two triangles across the last cell added, in GS coordinates at Z z. */
static void set_quad(NwCmd *c, uint32_t z, float s, float t)
{
    int cell = at.cell - 1;
    NwVuSpriteVertex *v = nw_packet_verts(at.p, 6, &c->first);
    c->count = 6;
    c->mode = NW_VERTS_GS;
    for (int i = 0; i < 6; i++) {
        static const int corner[6] = { 0, 1, 2, 1, 3, 2 };
        int x = corner[i] & 1, y = corner[i] >> 1;
        v[i] = (NwVuSpriteVertex){
            { (float)((2048 - WIDTH / 2 + cell % COLS * CELL_W + 8 + x * (CELL_W - 16)) * 16),
              (float)((2048 - HEIGHT / 2 + cell / COLS * CELL_H + 8 + y * (CELL_H - 16)) * 16), (float)z, 1.0f },
            { (float)x * s * 4096.0f, (float)y * t * 4096.0f, 0.0f, 0.0f },
            { 128, (uint8_t)(90 + 60 * x), (uint8_t)(90 + 60 * y), (uint8_t)(40 + 160 * x) }
        };
    }
}

static NwCmd *add_quad(int tex, float s)
{
    NwCmd *c = add(NW_CMD_VERTS, NULL);
    set_quad(c, 4000000, s, s);
    add_mtl(c, tex);
    return c;
}

/* A sphere's Z in the last cell, then a quad that reads it through a CLUT. */
static NwZClut *add_zclut(int tex, uint8_t alpha)
{
    add_mesh(&tricu, -1);
    at.cell--;
    NwCmd *c = add_quad(tex, 1.0f);
    NwMtlSnap *m = &at.p->mtls[c->mtl];
    m->gs.ztst = 1;
    m->gs.abe = true;
    m->gs.alpha = alpha;
    NwZClut *z = nw_packet_zclut(at.p, &c->zclut);
    c->zclut++;
    memset(z, 0, sizeof(*z));
    for (int i = 0; i < 256; i++) {
        z->clut[i] = (uint32_t)i | (uint32_t)(255 - i) << 8 | (uint32_t)(i / 2) << 16 | (uint32_t)(i * 7 & 0xFF) << 24;
    }
    z->shift = 11;
    z->base = 700000;
    z->far = NW_ZCLUT_ZERO;
    z->near = NW_ZCLUT_WRAP;
    z->clear_z[0] = 800000;
    z->clear_z[1] = 900000;
    return z;
}

static void add_particles(int tex, uint8_t mmin)
{
    NwCmd *c = add(NW_CMD_PARTICLES, NULL);
    NwMtlSnap *m = add_mtl(c, tex);
    m->gs.abe = m->gs.ate = true;
    m->gs.atst = 6;
    m->gs.aref = 20;
    m->gs.mmin = mmin;
    m->gs.mxl = mmin > 1 ? 3 : 0;
    NwPtlList *l = nw_packet_ptllist(at.p, &c->ptllist);
    memset(l, 0, sizeof(*l));
    l->head[1] = -0.02f;
    l->head[3] = 4.0f;
    int size = tex == TEX_CLUT ? 64 * 16 : 32 * 16;
    memcpy(l->uv, (const int32_t[4][2]){ { 0, 0 }, { 0, size }, { size, 0 }, { size, size } }, sizeof(l->uv));
    for (int i = 0; i < 64; i++) {
        float r = 1000.0f + 40.0f * (float)i;
        const float corner[6] = { -r, -r, 0.0f, 2.0f * r, r, -r };
        for (int k = 0; k < 6; k++) {
            uint32_t bits;
            memcpy(&bits, &corner[k], 4);
            const uint8_t colour[4] = { (uint8_t)(255 - i * 3), 160, (uint8_t)(i * 4), (uint8_t)(120 - i) };
            l->tri[i][k] = (bits & ~255u) | (k < 4 ? colour[k] : 0);
        }
    }
    NwPtl *ptl = nw_packet_ptls(at.p, 12, &c->first);
    c->count = 12;
    for (int i = 0; i < 12; i++) {
        ptl[i] = (NwPtl){ { 0.5f * wave(i, 0), 0.5f * wave(i, 1), 0.2f * wave(i, 2) }, (float)(i % 5),
                          { 0.05f * wave(i, 3), 0.05f * wave(i, 4), 0.0f }, 12.0f };
    }
}

static void add_target(int32_t addr, int width, int height, int tw, int th, bool zback)
{
    NwCmd *c = nw_packet_cmd(at.p);
    c->op = NW_CMD_TARGET;
    c->target.surf = (NwSurf){ .addr = addr, .tw = (uint16_t)tw, .th = (uint16_t)th, .tcc = true };
    c->target.width = width;
    c->target.height = height;
    c->target.zback = zback;
}

static void add_clear(uint32_t view, uint8_t r, uint8_t g, uint8_t b)
{
    NwCmd *c = nw_packet_cmd(at.p);
    c->op = NW_CMD_CLEAR;
    c->view = view;
    c->clear.rgba[0] = r;
    c->clear.rgba[1] = g;
    c->clear.rgba[2] = b;
    c->clear.rgba[3] = 128;
    c->clear.mask = 3;
}

static void add_gem(NwGemKind kind, NwGemRole role, float r, float g, float b, bool skin)
{
    NwMtlSnap *m = skin ? &at.p->mtls[add_skin(&tri, -1, true)->mtl] : add_mesh(&tri, -1);
    m->gem = (NwGemInfo){ (uint8_t)kind, (uint8_t)role, { r, g, b } };
}

/* A target of the same view, shown whole in a cell. */
static void add_shown(int32_t addr, int tw, int th, float s, float t)
{
    NwCmd *c = add_quad(-1, 1.0f);
    NwVuSpriteVertex *v = &at.p->verts[c->first];
    for (int i = 0; i < 6; i++) {
        v[i].tex[0] *= s;
        v[i].tex[1] *= t;
        v[i].col[3] = 128;
    }
    set_surface(&at.p->mtls[c->mtl], addr, tw, th);
}

static NwMtlSnap *add_rect(float s, float t)
{
    NwCmd *c = nw_packet_cmd(at.p);
    c->op = NW_CMD_RECT;
    c->view = at.view;
    c->rect.xy[0] = (2048 - WIDTH / 2) * 16;
    c->rect.xy[1] = (2048 - HEIGHT / 2) * 16;
    c->rect.xy[2] = (2048 + WIDTH / 2) * 16;
    c->rect.xy[3] = (2048 + HEIGHT / 2) * 16;
    c->rect.st[2] = s;
    c->rect.st[3] = t;
    memset(c->rect.rgba, 100, 4);
    return add_mtl(c, TEX_COLOUR);
}

static void add_backdrop(void)
{
    add_target(NW_SURF_BACK, WIDTH, HEIGHT, 1024, 512, true);
    add_clear(at.view, 40, 60, 90);
    add_rect(4.0f, 3.0f)->gs.zmsk = true;
}

static void add_scene(void)
{
    static const uint8_t blends[] = { 0x48, 0x42, 0x49, 0x46, 0x89 };
    add_mesh(&tri, -1);
    NwMtlSnap *m = add_mesh(&tri, TEX_CLUT);
    m->gs.mmin = 5;
    m->gs.mxl = 3;
    m->gs.k = -34;
    m->gs.l = 0;
    m->row[0] = 1000;
    add_mesh(&tricu, TEX_COLOUR);
    add_mesh(&trica, TEX_CLUT);
    add_mesh(&tricdv, TEX_ALPHA)->gs.mmag = 0;
    add_mesh(&xformuv, TEX_CLUT);
    set_refraction(add_mesh(&glass, -1), false);

    NwCmd *c = nw_packet_cmd(at.p);
    c->op = NW_CMD_WAVES;
    NwWaves *w = nw_packet_waves(at.p, &c->first);
    for (int i = 0; i < 32; i++) {
        const float row[4] = { wave(i, 0), wave(i, 1), 1.0f, 0.1f * wave(i, 2) };
        memcpy(w->wave[i], row, sizeof(row));
    }
    set_refraction(add_mesh(&water, -1), true);
    add_mesh(&wateruv, TEX_CLUT)->vu[2] = 0.05f;

    for (uint8_t fail = 1; fail < 4; fail++) {
        m = add_mesh(&tricu, TEX_ALPHA);
        m->gs.abe = m->gs.ate = true;
        m->gs.atst = 5;
        m->gs.aref = 50;
        m->gs.afail = fail;
    }
    for (size_t i = 0; i < SDL_arraysize(blends); i++) {
        m = add_mesh(&tricu, i & 1 ? TEX_ALPHA : -1);
        m->gs.abe = true;
        m->gs.alpha = blends[i];
        m->gs.zmsk = true;
    }

    c = add(NW_CMD_DRAW_OT, &tricdv);
    c->mesh = at.o->mesh;
    c->count = c->mesh->mesh.ntris * 3 / 2;
    uint32_t *idx = nw_packet_idx(at.p, c->count, &c->first);
    for (uint32_t i = 0; i < c->count; i++) {
        idx[i] = c->mesh->mesh.tris[i / 3 * 6 + i % 3];
    }
    add_mtl(c, TEX_CLUT);

    add_skin(&tri, TEX_CLUT, false);
    add_skin(&tri, TEX_CLUT, true);
    add_skin(&xformuv, TEX_COLOUR, true);
    set_refraction(&at.p->mtls[add_skin(&glass, -1, true)->mtl], false);

    c = add(NW_CMD_SPRITES, NULL);
    c->sprites = at.o->faceon;
    add_mtl(c, TEX_CLUT)->gs.abe = true;
    c = add(NW_CMD_SPRITES, NULL);
    c->sprites = at.o->facey;
    add_mtl(c, TEX_COLOUR);
    add_particles(TEX_CLUT, 1);
    add_particles(TEX_CLUT, 5);
    add_particles(TEX_ALPHA, 1);

    c = add_quad(TEX_CLUT, 2.0f);
    c->mode = NW_VERTS_SPRITE;
    for (uint32_t i = 0; i < 6; i++) {
        NwVuSpriteVertex *v = &at.p->verts[c->first + i];
        float x = v->tex[0] / 8192.0f, y = v->tex[1] / 8192.0f;
        const float tex[4] = { x, y, 4000.0f, 3500.0f };
        memset(v->pos, 0, sizeof(v->pos));
        memcpy(v->tex, tex, sizeof(tex));
    }

    add_zclut(-1, 0x44);
    add_zclut(TEX_COLOUR, 0x44)->alpha = true;
    add_zclut(-1, 0x44)->clear = true;
    add_zclut(-1, 0x44)->spot = true;
    add_zclut(TEX_CLUT, 0x54)->ad = 101;
    at.p->cmds[at.p->ncmds - 1].exact = true;
    c = add_quad(TEX_ALPHA, 1.0f);
    c->exact = true;
    at.p->mtls[c->mtl].gs.abe = true;

    /* A frame copy read, one unread; another palette. */
    for (int k = 0; k < 2; k++) {
        add_target(SCRATCH, WIDTH, HEIGHT, 1024, 512, false);
        at.p->cmds[at.p->ncmds - 1].target.surf.scratch = true;
        add_rect(1.0f, 1.0f);
        set_surface(&at.p->mtls[at.p->cmds[at.p->ncmds - 1].mtl], NW_SURF_BACK, 1024, 512);
        add_target(NW_SURF_BACK, WIDTH, HEIGHT, 1024, 512, true);
        if (!k) {
            add_shown(SCRATCH, 1024, 512, 0.625f, 1.0f);
        }
    }
    add_quad(TEX_CLUT, 1.0f)->clut = at.o->tex[TEX_PALETTE];

    /* A shadow volume's front faces counted, the cell darkened where they are. */
    int next = at.cell;
    add_target(VOLUMES, WIDTH / 2, HEIGHT, 512, 512, false);
    uint32_t half = add_view(WIDTH / 2, HEIGHT);
    add_clear(half, 0, 0, 0);
    c = nw_packet_cmd(at.p);
    c->op = NW_CMD_VOLUMES;
    c->volumes.width = WIDTH / 2;
    for (int k = 0; k < 2; k++) {
        at.cell = k ? 27 : 19;
        c = add_quad(-1, 1.0f);
        c->view = half;
        c->stencil = 1;
        set_quad(c, 700000 + 200000 * (uint32_t)k, 1.0f, 1.0f);
    }
    at.cell = 27;
    c = add_quad(-1, 1.0f);
    c->view = half;
    c->stencil = NW_STENCIL_SHADOWED;
    at.p->mtls[c->mtl].gs.ztst = 1;

    /* Under its own Z, then under the back buffer's. */
    add_target(TARGET, 256, 256, 256, 256, false);
    uint32_t small = add_view(256, 256), whole = at.view;
    add_clear(small, 90, 30, 30);
    at.view = small;
    c = add(NW_CMD_DRAW, &tricdv);
    c->mesh = at.o->mesh;
    c->local[12] = c->local[13] = 0.0f;
    c->local[14] = 4.0f;
    add_mtl(c, TEX_CLUT);
    at.view = whole;
    add_target(TARGET_Z, WIDTH, HEIGHT, 1024, 512, true);
    c = add_quad(-1, 1.0f);
    NwVuSpriteVertex *v = &at.p->verts[c->first];
    for (int i = 0; i < 6; i++) {
        v[i].pos[0] = (float)((2048 + (v[i].tex[0] > 0.0f ? WIDTH / 2 : -WIDTH / 2)) * 16);
        v[i].pos[1] = (float)((2048 + (v[i].tex[1] > 0.0f ? HEIGHT / 2 : -HEIGHT / 2)) * 16);
        v[i].pos[2] = 830000.0f;
    }
    add_target(NW_SURF_BACK, WIDTH, HEIGHT, 1024, 512, true);
    at.cell = next;
    add_shown(VOLUMES, 512, 512, 0.625f, 1.0f);
    add_shown(TARGET, 256, 256, 1.0f, 1.0f);
    add_shown(TARGET_Z, 1024, 512, 0.625f, 1.0f);
    add_shown(NW_SURF_FRONT, 1024, 512, 0.625f, 1.0f);

    /* A skin's shadow on a tilted plane. */
    c = add_skin(&tri, -1, true);
    c->silhouette = 7;
    c = add_quad(-1, 1.0f);
    at.cell--;
    c->silhouette = 7;
    c->silhouette_scale = 0.4f;
    c->mode = NW_VERTS_TRIS;
    c->mpg = &tricu;
    memcpy(c->local, at.p->cmds[at.p->ncmds - 2].local, sizeof(c->local));
    c->local[4] = c->local[5] = 0.7f;
    c->local[12] += CELL_W * DEPTH / FOCAL;
    v = &at.p->verts[c->first];
    for (int i = 0; i < 6; i++) {
        float x = v[i].tex[0] / 4096.0f, y = v[i].tex[1] / 4096.0f;
        v[i].pos[0] = x * 2.0f - 1.0f;
        v[i].pos[1] = 0.0f;
        v[i].pos[2] = y * 2.0f - 1.0f;
        v[i].col[3] = 128;
    }
    at.p->mtls[c->mtl].gs.abe = true;
    at.cell++;

    add_gem(NW_GEM_CRYSTAL, NW_GEM_BODY, 0.9f, 0.3f, 0.8f, false);
    add_gem(NW_GEM_CLEAR, NW_GEM_BODY, 1.0f, 1.0f, 1.0f, false);
    add_gem(NW_GEM_COLOUR, NW_GEM_BODY, 0.1f, 0.8f, 0.2f, true);
    add_gem(NW_GEM_RELIC, NW_GEM_METAL, 1.0f, 0.7f, 0.1f, false);
    add_gem(NW_GEM_RELIC, NW_GEM_METAL, 0.2f, 0.4f, 1.0f, true);
}

static void publish(const Objects *o, bool scene)
{
    uint32_t pad;
    at.p = nw_packet_building();
    at.o = o;
    at.cell = 0;
    at.view = add_view(WIDTH, HEIGHT);
    NwLights *l = nw_packet_light(at.p, &at.light);
    *l = (NwLights){ .dir = { { 0.0f, 0.6f, -0.8f }, { 0.8f, 0.0f, -0.6f }, { -1.0f, 0.0f, 0.0f } },
                     .col = { { 1.0f, 0.9f, 0.8f }, { 0.3f, 0.3f, 0.6f }, { 0.4f, 0.1f, 0.1f } },
                     .ambient = { 0.2f, 0.2f, 0.25f } };
    l = nw_packet_light(at.p, &at.uv);
    *l = (NwLights){ .uv = { { 0.5f, 0.0f, 0.0f, 0.0f }, { 0.0f, -0.5f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.5f, 0.0f },
                             { 0.5f, 0.5f, 0.0f, 0.0f } } };
    /* Past the first row of the 2D texture that replaces a texture buffer. */
    memset(nw_packet_joints(at.p, 600, &pad), 0, 600 * 16 * sizeof(float));
    float(*joints)[16] = nw_packet_joints(at.p, 8, &at.joints);
    for (int i = 0; i < 8; i++) {
        float a = 0.15f * (float)(i - 4), c = cosf(a), s = sinf(a);
        const float m[16] = { c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 0, 0.05f * (float)i, 0, 0, 1 };
        memcpy(joints[i], m, sizeof(m));
    }
    memset(nw_packet_weights(at.p, 3000, &pad), 0, 3000 * sizeof(float));
    float *weights = nw_packet_weights(at.p, 2, &at.weights);
    weights[0] = 1.0f;
    weights[1] = 0.7f;
    add_backdrop();
    if (scene) {
        add_scene();
    }
    nw_packet_publish(0);
}

static bool gl_ok(const char *what)
{
    GLenum e = glGetError();
    if (e != GL_NO_ERROR) {
        fprintf(stderr, "gl-dialects: %s, %s: GL error 0x%04X\n", nw_gl_name(), what, e);
    }
    return e == GL_NO_ERROR;
}

static void overlay_panel(void *user)
{
    (void)user;
    nw_debug_text("the overlay's text");
    nw_debug_button("a button");
}

static bool shoot(SDL_Window *window, const char *dir, const char *name, Picture *out)
{
    char path[1024];
    SDL_snprintf(path, sizeof(path), "%s/%s.png", dir, name);
    SDL_GetWindowSizeInPixels(window, &out->w, &out->h);
    for (int i = 0; i < 3; i++) { /* Dear ImGui sizes a new panel over its first frames */
        nw_backend_frame(out->w, out->h, -1.0);
        nw_debug_frame();
    }
    out->window = SDL_calloc((size_t)out->w * (size_t)out->h, 4);
    glPixelStorei(0x0D05 /* GL_PACK_ALIGNMENT */, 1);
    glReadPixels(0, 0, out->w, out->h, GL_RGBA, GL_UNSIGNED_BYTE, out->window);
    bool ok = gl_ok(name) && nw_backend_save(path) && gl_ok("screenshot");
    out->back = ok ? SDL_LoadPNG(path) : NULL;
    if (!out->back) {
        fprintf(stderr, "gl-dialects: %s: %s\n", path, SDL_GetError());
    }
    return out->back != NULL;
}

static bool shoot_general(SDL_Window *window, const char *dir, const char *name, Picture *out)
{
    char general[64];
    SDL_snprintf(general, sizeof(general), "%s-general", name);
    nw_vu_shortcuts(false);
    publish(at.o, false);
    nw_backend_frame(800, 600, -1.0);
    publish(at.o, true);
    bool ok = shoot(window, dir, general, out);
    nw_vu_shortcuts(true);
    return ok;
}

static void picture_free(Picture *p)
{
    SDL_DestroySurface(p->back);
    SDL_free(p->window);
    *p = (Picture){ 0 };
}

/* Colour channels more than two steps apart, and the largest step. */
static unsigned compare_rows(const uint8_t *a, const uint8_t *b, int w, int bpp, int *most)
{
    unsigned n = 0;
    for (int i = 0; i < w * bpp; i++) {
        int d = i % bpp == 3 ? 0 : SDL_abs(a[i] - b[i]);
        *most = SDL_max(*most, d);
        n += d > 2;
    }
    return n;
}

/* The same picture: exact, else apart from rounding, which an edge pixel in 2000 may show more. */
static bool same(const char *name, const Picture *a, const Picture *b, bool exact)
{
    int most = 0, bpp = SDL_BYTESPERPIXEL(a->back->format);
    unsigned far = 0;
    if (a->back->w != b->back->w || a->back->h != b->back->h || a->back->format != b->back->format || a->w != b->w ||
        a->h != b->h) {
        fprintf(stderr, "gl-dialects: %s: another size\n", name);
        return false;
    }
    for (int y = 0; y < a->back->h; y++) {
        far += compare_rows((const uint8_t *)a->back->pixels + y * a->back->pitch,
                            (const uint8_t *)b->back->pixels + y * b->back->pitch, a->back->w, bpp, &most);
    }
    for (int y = 0; y < a->h - MENU_BAR; y++) {
        far += compare_rows(a->window + y * a->w * 4, b->window + y * a->w * 4, a->w, 4, &most);
    }
    bool ok = exact ? most == 0 : far <= (unsigned)(a->back->w * a->back->h + a->w * a->h) / 2000;
    printf("gl-dialects: %-24s largest step %d, %u values over 2%s\n", name, most, far, ok ? "" : ": NOT THE SAME");
    return ok;
}

/* Every cell of the scene shows something over the backdrop. */
static bool cells_drawn(const Picture *scene, const Picture *backdrop)
{
    int n = scene->back->w / WIDTH, bpp = SDL_BYTESPERPIXEL(scene->back->format);
    bool ok = true;
    for (int cell = 0; cell < at.cell; cell++) {
        unsigned drawn = 0;
        for (int y = cell / COLS * CELL_H * n; y < (cell / COLS + 1) * CELL_H * n; y++) {
            size_t at_row = (size_t)y * (size_t)scene->back->pitch + (size_t)(cell % COLS * CELL_W * n * bpp);
            int most = 0;
            drawn += compare_rows((const uint8_t *)scene->back->pixels + at_row,
                                  (const uint8_t *)backdrop->back->pixels + at_row, CELL_W * n, bpp, &most);
        }
        if (drawn < 1000u * (unsigned)(n * n)) {
            fprintf(stderr, "gl-dialects: cell %d is empty (%u values)\n", cell, drawn);
            ok = false;
        }
    }
    return ok;
}

/* Without a GPU, as on the CI, macOS draws the same frame differently from run to run. */
static bool repeats(const char *renderer)
{
    return !renderer || !SDL_strstr(renderer, "Apple Software Renderer");
}

enum { SHOT_BACKDROP, SHOT_PLAIN, SHOT_GENERAL, SHOT_FINE, SHOT_FINE_GENERAL, SHOT_AGAIN, SHOT_2D, SHOTS };

static bool window_open(NwPlatform *p, NwGlDialect dialect)
{
    nw_gl_set_dialect(dialect);
    nw_gl_attributes();
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
    p->window = SDL_CreateWindow("GL dialects", 800, 600, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    p->gl = p->window ? SDL_GL_CreateContext(p->window) : NULL;
    if (p->gl && nw_gl_load()) {
        return true;
    }
    printf("gl-dialects: no %s here: %s\n", nw_gl_name(), SDL_GetError());
    SDL_DestroyWindow(p->window);
    return false;
}

static bool pad_left_alone(void)
{
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) {
        fprintf(stderr, "gl-dialects: %s\n", SDL_GetError());
        return false;
    }
    const SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
    SDL_Event e = { .gdevice = { .type = SDL_EVENT_GAMEPAD_ADDED, .which = id } };
    nw_debug_event(&e);
    nw_debug_frame();
    const bool alone = id && !SDL_GetGamepadFromID(id);
    if (!alone) {
        fprintf(stderr, "gl-dialects: the overlay holds the pad\n");
    }
    SDL_DetachVirtualJoystick(id);
    SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
    return alone;
}

static void window_close(NwPlatform *p)
{
    nw_debug_shutdown();
    nw_backend_shutdown();
    SDL_GL_DestroyContext(p->gl);
    SDL_DestroyWindow(p->window);
}

static bool window_start(NwPlatform *p, const char *dir)
{
    if (!nw_backend_init() || !nw_debug_init(p, dir)) {
        fprintf(stderr, "gl-dialects: %s: %s\n", nw_gl_name(), SDL_GetError());
        return false;
    }
    nw_backend_debug_menu();
    nw_debug_panel("Test", "Panel", overlay_panel, NULL, true);
    nw_debug_show(true);
    return gl_ok("start");
}

static bool auto_scale(int height, int want)
{
    nw_backend_set_options(&(NwRenderOptions){ .scale = 0, .filter = NW_FILTER_RETAIL });
    nw_backend_frame(height * 4 / 3, height, -1.0);
    if (nw_backend_scale() != want) {
        fprintf(stderr, "gl-dialects: auto draws %d rows at %dx, not %dx\n", height, nw_backend_scale(), want);
    }
    return nw_backend_scale() == want;
}

static bool shots(NwPlatform *p, const char *dir, const char *tag, Picture shot[SHOTS])
{
    static const NwRenderOptions plain = { .scale = 1, .filter = NW_FILTER_RETAIL, .gems = true };
    static const NwRenderOptions fine = { .scale = 2, .msaa = 4, .filter = NW_FILTER_BILINEAR, .gems = true };
    char name[64];
    Objects o;
    bool ok = window_start(p, dir);
    make_objects(&o);
    nw_backend_set_options(&plain);
    publish(&o, false);
    SDL_snprintf(name, sizeof(name), "%s-backdrop", tag);
    ok = ok && shoot(p->window, dir, name, &shot[SHOT_BACKDROP]) && pad_left_alone();
    nw_gpu_queue(NW_GPU_FREE_MESH, o.spare);
    publish(&o, true);
    SDL_snprintf(name, sizeof(name), "%s-plain", tag);
    ok = ok && shoot(p->window, dir, name, &shot[SHOT_PLAIN]);
    ok = ok && shoot_general(p->window, dir, name, &shot[SHOT_GENERAL]);
    nw_backend_set_options(&fine);
    publish(&o, false);
    nw_backend_frame(800, 600, -1.0);
    publish(&o, true);
    SDL_snprintf(name, sizeof(name), "%s-fine", tag);
    ok = ok && shoot(p->window, dir, name, &shot[SHOT_FINE]);
    ok = ok && shoot_general(p->window, dir, name, &shot[SHOT_FINE_GENERAL]);

    /* As Android after the app was away. */
    SDL_Event e;
    bool lost = false;
    nw_platform_gl_lose(NULL);
    while (SDL_PollEvent(&e)) {
        lost |= e.type == SDL_EVENT_RENDER_DEVICE_RESET;
    }
    ok = ok && lost && nw_platform_gl_restore(p) && nw_debug_restore() && nw_backend_restore() && gl_ok("new context");
    nw_backend_set_options(&plain);
    publish(&o, false);
    nw_backend_frame(800, 600, -1.0);
    publish(&o, true);
    SDL_snprintf(name, sizeof(name), "%s-again", tag);
    ok = ok && shoot(p->window, dir, name, &shot[SHOT_AGAIN]);
    ok = ok && auto_scale(1200, 3) && auto_scale(3000, SDL_min(6, NW_BACKEND_SCALE_AUTO));

    free_objects(&o);
    ok = ok && gl_ok("frees");
    window_close(p);
    return ok;
}

static bool shot_2d(NwPlatform *p, const char *dir, const char *tag, Picture *shot)
{
    static const NwRenderOptions plain = { .scale = 1, .filter = NW_FILTER_RETAIL, .gems = true };
    char name[64];
    Objects o;
    nw_vu_texel_limit(65536);
    bool ok = window_start(p, dir);
    make_objects(&o);
    nw_backend_set_options(&plain);
    publish(&o, false);
    nw_backend_frame(800, 600, -1.0);
    publish(&o, true);
    SDL_snprintf(name, sizeof(name), "%s-2d", tag);
    ok = ok && shoot(p->window, dir, name, shot);
    nw_gpu_queue(NW_GPU_FREE_MESH, o.spare);
    free_objects(&o);
    ok = ok && gl_ok("frees");
    window_close(p);
    nw_vu_texel_limit(0);
    return ok;
}

int main(int argc, char **argv)
{
    static const char *const tags[NW_GL_DIALECTS] = { "gl33", "gl41", "es32" };
    static const char *const names[SHOTS] = { "backdrop", "plain", "general shaders", "2x, 4 samples",
                                              "2x, general shaders", "after a lost context", "no large buffers" };
    static Picture shot[NW_GL_DIALECTS][SHOTS];
    const char *dir = argc > 1 ? argv[1] : ".";
    int first = -1, compared = 0;
    bool ok = true;
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        printf("gl-dialects skipped: %s\n", SDL_GetError());
        return 77;
    }
    SDL_CreateDirectory(dir);
    for (int d = 0; d < NW_GL_DIALECTS && ok; d++) {
        NwPlatform p = { 0 };
        if (!window_open(&p, (NwGlDialect)d)) {
            continue;
        }
        printf("gl-dialects: %s: %s, %s\n", nw_gl_name(), (const char *)glGetString(GL_VERSION),
               (const char *)glGetString(GL_RENDERER));
        bool compare = repeats((const char *)glGetString(GL_RENDERER));
        ok = shots(&p, dir, tags[d], shot[d]);
        ok = ok && window_open(&p, (NwGlDialect)d) && shot_2d(&p, dir, tags[d], &shot[d][SHOT_2D]);
        ok = ok && cells_drawn(&shot[d][SHOT_PLAIN], &shot[d][SHOT_BACKDROP]);
        if (ok && !compare) {
            printf("gl-dialects: drawn without errors, not compared\n");
            continue;
        }
        ok = ok && same(names[SHOT_GENERAL], &shot[d][SHOT_PLAIN], &shot[d][SHOT_GENERAL], true);
        ok = ok && same(names[SHOT_FINE_GENERAL], &shot[d][SHOT_FINE], &shot[d][SHOT_FINE_GENERAL], false);
        ok = ok && same(names[SHOT_AGAIN], &shot[d][SHOT_PLAIN], &shot[d][SHOT_AGAIN], true);
        ok = ok && same(names[SHOT_2D], &shot[d][SHOT_PLAIN], &shot[d][SHOT_2D], true);
        for (int s = 0; ok && first >= 0 && s < SHOTS; s++) {
            ok = same(names[s], &shot[first][s], &shot[d][s], false);
        }
        compared += ok && first >= 0;
        first = first < 0 ? d : first;
    }
    for (int i = 0; i < NW_GL_DIALECTS * SHOTS; i++) {
        picture_free(&shot[i / SHOTS][i % SHOTS]);
    }
    SDL_Quit();
    return !ok ? 1 : compared ? 0 : 77;
}
