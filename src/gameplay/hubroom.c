#include "gameplay/hubroom.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "gamelib/terrain.h"
#include "gameplay/hubdisc.h"
#include "gfx/packet.h"
#include "gfx/vif.h"
#include "nu3d/nugobj.h"
#include "nu3d/nugscn.h"
#include "nu3d/numtl.h"
#include "nu3d/nutex.h"
#include "numath/numtx.h"
#include "platform/log.h"

int NuRndrGScnObj(struct nugobj_s *gobj, struct numtx_s *wm);

extern struct nugscn_s *world_scene[];

#define NW_HUBROOM_TEX 160
#define NW_HUBROOM_MAT 320
#define NW_HUBROOM_MODELS 48
#define NW_HUBROOM_PARTS 160
#define NW_HUBROOM_CELL 8.0f
#define NW_HUBROOM_STEP (1.0f / 4096.0f)
#define NW_HUBROOM_FIGURE 42

enum { NW_HUBROOM_COPY, NW_HUBROOM_GREY, NW_HUBROOM_PANE, NW_HUBROOM_STRETCH, NW_HUBROOM_REHUE, NW_HUBROOM_MASK,
       NW_HUBROOM_OWN };
enum { NW_HUBROOM_FULL = 1, NW_HUBROOM_LIGHT = 2 };
enum { NW_HUBROOM_COLOURS = 1, NW_HUBROOM_COORDS = 2, NW_HUBROOM_MOVED = 4, NW_HUBROOM_HARD = 8 };

extern const unsigned char nw_hubroom_png[];
extern const size_t nw_hubroom_png_size;

typedef struct {
    float p[9];
    int key;
} NwHubRoomTri;

typedef struct {
    const uint8_t *vid, *pos, *col, *tex, *moved, *tris, *hard;
    float mtx[12], tint[4];
    const NwHubVert *src;
    uint32_t nsrc, nverts, ntris;
} NwHubRoomRun;

typedef struct {
    int hub, like, tex;
    float alpha;
    uint8_t umode, vmode, kind;
    float su, sv;
} NwHubRoomMat;

typedef struct {
    char name[32];
    int nparts;
    int *mat;
    NwGpuMesh **mesh;
    struct nugeom_s *geom, *depth;
    struct nugobj_s gobj;
    struct nuvec_s min, max;
} NwHubRoomModel;

static struct {
    bool tried, ok;
    NwHubRoomTri *floor;
    uint32_t nfloor, floorcap;
    int ntex;
    struct {
        uint32_t w, h;
        uint8_t *bits;
    } tex[NW_HUBROOM_TEX];
    int tid[NW_HUBROOM_TEX];
    int nmat;
    NwHubRoomMat mat[NW_HUBROOM_MAT];
    struct numtl_s *mtl[NW_HUBROOM_MAT], *depth;
    int nmodels;
    NwHubRoomModel model[NW_HUBROOM_MODELS];
    NwHubRoom room;
} nw_hr;

static uint16_t nw_hubroom_u16(const uint8_t *p, size_t i)
{
    uint16_t v;
    memcpy(&v, p + i * 2, 2);
    return v;
}

static uint32_t nw_hubroom_u32(const uint8_t **p)
{
    uint32_t v;
    memcpy(&v, *p, 4);
    *p += 4;
    return v;
}

static float nw_hubroom_f32(const uint8_t **p)
{
    float v;
    memcpy(&v, *p, 4);
    *p += 4;
    return v;
}

static struct nuvec_s nw_hubroom_vec(const uint8_t **p)
{
    struct nuvec_s v;
    v.x = nw_hubroom_f32(p);
    v.y = nw_hubroom_f32(p);
    v.z = nw_hubroom_f32(p);
    return v;
}

static float nw_hubroom_dist(struct nuvec_s a, struct nuvec_s b)
{
    float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return sqrtf(x * x + y * y + z * z);
}

static void nw_hubroom_grow(struct nuvec_s *mn, struct nuvec_s *mx, float x, float y, float z)
{
    mn->x = SDL_min(mn->x, x);
    mn->y = SDL_min(mn->y, y);
    mn->z = SDL_min(mn->z, z);
    mx->x = SDL_max(mx->x, x);
    mx->y = SDL_max(mx->y, y);
    mx->z = SDL_max(mx->z, z);
}

static NwGpuMesh *nw_hubroom_mesh_new(uint32_t nverts, uint32_t ntris)
{
    NwGpuMesh *gm = SDL_calloc(1, sizeof(*gm));
    NwVifVertex *verts = gm ? SDL_calloc(nverts ? nverts : 1, sizeof(*verts)) : NULL;
    uint32_t *tris = verts ? SDL_calloc(ntris ? ntris * 3 : 1, sizeof(*tris)) : NULL;
    if (!tris) {
        SDL_free(gm);
        SDL_free(verts);
        return NULL;
    }
    gm->mesh = (NwVifMesh){ .verts = verts, .tris = tris, .nverts = nverts, .ntris = ntris, .nbatches = 1,
                            .vcap = nverts, .tcap = ntris * 3 };
    return gm;
}

static void nw_hubroom_poly(tertype *t, const float *p)
{
    float e1[3] = { p[6] - p[0], p[7] - p[1], p[8] - p[2] };
    float e2[3] = { p[3] - p[0], p[4] - p[1], p[5] - p[2] };
    float n[3] = { e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0] };
    float len = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    SDL_zerop(t);
    for (int k = 0; k < 4; k++) {
        const float *q = &p[3 * SDL_min(k, 2)];
        t->pnts[k].x = q[0];
        t->pnts[k].y = q[1];
        t->pnts[k].z = q[2];
    }
    t->minx = SDL_min(p[0], SDL_min(p[3], p[6]));
    t->maxx = SDL_max(p[0], SDL_max(p[3], p[6]));
    t->miny = SDL_min(p[1], SDL_min(p[4], p[7]));
    t->maxy = SDL_max(p[1], SDL_max(p[4], p[7]));
    t->minz = SDL_min(p[2], SDL_min(p[5], p[8]));
    t->maxz = SDL_max(p[2], SDL_max(p[5], p[8]));
    t->norm[0].x = n[0] / len;
    t->norm[0].y = n[1] / len;
    t->norm[0].z = n[2] / len;
    t->norm[1].y = 65536.0f;
    t->info[2] = 2;
}

static int nw_hubroom_cmp(const void *a, const void *b)
{
    return ((const NwHubRoomTri *)a)->key - ((const NwHubRoomTri *)b)->key;
}

static bool nw_hubroom_terrain_model(NwHubRoomTri *tris, uint32_t n)
{
    qsort(tris, n, sizeof(*tris), nw_hubroom_cmp);
    uint32_t groups = 0;
    for (uint32_t i = 0; i < n; i++) {
        groups += i == 0 || tris[i].key != tris[i - 1].key;
    }
    uint8_t *buf = SDL_calloc(1, (groups + 1) * sizeof(TerrainGroupType) + n * sizeof(tertype));
    if (!buf) {
        return false;
    }
    nw_hr.room.min = (struct nuvec_s){ 1e9f, 1e9f, 1e9f };
    nw_hr.room.max = (struct nuvec_s){ -1e9f, -1e9f, -1e9f };
    uint8_t *w = buf;
    for (uint32_t i = 0; i < n;) {
        TerrainGroupType *g = (TerrainGroupType *)w;
        tertype *ter = (tertype *)(g + 1);
        struct nuvec_s gmin = { 1e9f, 1e9f, 1e9f }, gmax = { -1e9f, -1e9f, -1e9f };
        uint32_t j = i;
        for (; j < n && tris[j].key == tris[i].key; j++, ter++) {
            nw_hubroom_poly(ter, tris[j].p);
            for (int k = 0; k < 3; k++) {
                const float *q = &tris[j].p[3 * k];
                nw_hubroom_grow(&gmin, &gmax, q[0], q[1], q[2]);
                nw_hr.room.radius = SDL_max(nw_hr.room.radius, q[0] * q[0] + q[1] * q[1] + q[2] * q[2]);
            }
        }
        g->start = 0;
        g->count = (s16)(j - i);
        g->bounds[0] = gmin.x;
        g->bounds[1] = gmax.x;
        g->bounds[2] = gmin.z;
        g->bounds[3] = gmax.z;
        nw_hubroom_grow(&nw_hr.room.min, &nw_hr.room.max, gmin.x, gmin.y, gmin.z);
        nw_hubroom_grow(&nw_hr.room.min, &nw_hr.room.max, gmax.x, gmax.y, gmax.z);
        w = (uint8_t *)ter;
        i = j;
    }
    ((TerrainGroupType *)w)->start = -1;
    nw_hr.room.terrain = buf;
    return true;
}

#define NW_HUBROOM_NEED(n)             \
    if ((size_t)(end - p) < (size_t)(n)) { \
        return false;                      \
    }

static bool nw_hubroom_take(const uint8_t **pp, const uint8_t *end, size_t n, const uint8_t **at)
{
    const uint8_t *p = *pp;
    n = (n + 3) & ~(size_t)3;
    NW_HUBROOM_NEED(n);
    *at = p;
    *pp = p + n;
    return true;
}

static bool nw_hubroom_floor(const float *p)
{
    float e1[3] = { p[6] - p[0], p[7] - p[1], p[8] - p[2] };
    float e2[3] = { p[3] - p[0], p[4] - p[1], p[5] - p[2] };
    float x = e1[1] * e2[2] - e1[2] * e2[1], y = e1[2] * e2[0] - e1[0] * e2[2], z = e1[0] * e2[1] - e1[1] * e2[0];
    if (x * x + y * y + z * z < 1e-10f) {
        return true;
    }
    if (nw_hr.nfloor == nw_hr.floorcap) {
        uint32_t cap = nw_hr.floorcap ? nw_hr.floorcap * 2 : 4096;
        NwHubRoomTri *t = SDL_realloc(nw_hr.floor, cap * sizeof(*t));
        if (!t) {
            return false;
        }
        nw_hr.floor = t;
        nw_hr.floorcap = cap;
    }
    NwHubRoomTri *t = &nw_hr.floor[nw_hr.nfloor++];
    memcpy(t->p, p, sizeof(t->p));
    int ix = (int)floorf((p[0] + p[3] + p[6]) / 3.0f / NW_HUBROOM_CELL) + 512;
    int iz = (int)floorf((p[2] + p[5] + p[8]) / 3.0f / NW_HUBROOM_CELL) + 512;
    t->key = ix + iz * 1024;
    return true;
}

static bool nw_hubroom_run(NwHubRoomRun *r, const uint8_t **pp, const uint8_t *end)
{
    const uint8_t *p = *pp;
    SDL_zerop(r);
    NW_HUBROOM_NEED(12);
    bool ref = p[0] != 0;
    uint8_t flags = p[1];
    r->nverts = nw_hubroom_u16(p, 1);
    p += 4;
    uint32_t part = nw_hubroom_u32(&p);
    r->ntris = nw_hubroom_u32(&p);
    if (r->ntris > 1000000) {
        return false;
    }
    if (ref) {
        r->src = nw_hubdisc_verts(part, &r->nsrc);
        NW_HUBROOM_NEED(64);
        for (int i = 0; i < 12; i++) {
            r->mtx[i] = nw_hubroom_f32(&p);
        }
        for (int i = 0; i < 4 && !(flags & NW_HUBROOM_COLOURS); i++) {
            r->tint[i] = nw_hubroom_f32(&p);
        }
    }
    bool ok = (!ref || r->src) && (ref ? nw_hubroom_take(&p, end, r->nverts * 2, &r->vid)
                                       : nw_hubroom_take(&p, end, r->nverts * 12, &r->pos));
    ok = ok && ((ref && !(flags & NW_HUBROOM_COLOURS)) || nw_hubroom_take(&p, end, r->nverts * 4, &r->col));
    ok = ok && ((ref && !(flags & NW_HUBROOM_COORDS)) || nw_hubroom_take(&p, end, r->nverts * 4, &r->tex));
    ok = ok && (!(flags & NW_HUBROOM_MOVED) || nw_hubroom_take(&p, end, r->nverts * 6, &r->moved));
    ok = ok && nw_hubroom_take(&p, end, r->ntris * 6, &r->tris);
    ok = ok && (!(flags & NW_HUBROOM_HARD) || nw_hubroom_take(&p, end, (r->ntris + 7) / 8, &r->hard));
    *pp = p;
    return ok;
}

static bool nw_hubroom_fill(const NwHubRoomRun *r, NwVifVertex *v, uint32_t *tris, uint32_t base)
{
    uint16_t at = 0;
    for (uint32_t i = 0; i < r->nverts; i++) {
        if (!r->src) {
            memcpy(v[i].pos, r->pos + i * 12, 12);
        } else {
            at = (uint16_t)(at + nw_hubroom_u16(r->vid, i));
            if (at >= r->nsrc) {
                return false;
            }
            const NwHubVert *s = &r->src[at];
            for (int k = 0; k < 3; k++) {
                const float *m = &r->mtx[4 * k];
                v[i].pos[k] = m[0] * s->pos[0] + m[1] * s->pos[1] + m[2] * s->pos[2] + m[3];
                if (r->moved) {
                    v[i].pos[k] += (float)(int16_t)nw_hubroom_u16(r->moved, i * 3 + (uint32_t)k) * NW_HUBROOM_STEP;
                }
            }
            memcpy(v[i].tex, s->tex, 4);
            for (int k = 0; k < 4 && !r->col; k++) {
                v[i].col[k] = (uint8_t)SDL_clamp(lrintf((float)s->col[k] * r->tint[k]), 0, 255);
            }
        }
        if (r->col) {
            memcpy(v[i].col, r->col + i * 4, 4);
        }
        if (r->tex) {
            memcpy(v[i].tex, r->tex + i * 4, 4);
        }
    }
    at = 0;
    for (uint32_t i = 0; i < r->ntris * 3; i++) {
        at = (uint16_t)(at + nw_hubroom_u16(r->tris, i));
        if (at >= r->nverts) {
            return false;
        }
        tris[i] = base + at;
    }
    for (uint32_t i = 0; r->hard && i < r->ntris; i++) {
        if (r->hard[i / 8] >> (i % 8) & 1) {
            float q[9];
            for (int k = 0; k < 3; k++) {
                memcpy(&q[3 * k], v[tris[3 * i + (uint32_t)k] - base].pos, 12);
            }
            if (!nw_hubroom_floor(q)) {
                return false;
            }
        }
    }
    return true;
}

static bool nw_hubroom_parse_model(NwHubRoomModel *m, const uint8_t **pp, const uint8_t *end)
{
    const uint8_t *p = *pp;
    NW_HUBROOM_NEED(36);
    memcpy(m->name, p, 32);
    m->name[31] = '\0';
    p += 32;
    uint32_t nparts = nw_hubroom_u32(&p);
    if (nparts > 1024) {
        return false;
    }
    m->mat = SDL_calloc(nparts ? nparts : 1, sizeof(*m->mat));
    m->mesh = SDL_calloc(nparts ? nparts : 1, sizeof(*m->mesh));
    m->geom = SDL_calloc(nparts ? nparts : 1, sizeof(*m->geom));
    m->depth = SDL_calloc(nparts ? nparts : 1, sizeof(*m->depth));
    if (!m->mat || !m->mesh || !m->geom || !m->depth) {
        return false;
    }
    m->min = (struct nuvec_s){ 1e9f, 1e9f, 1e9f };
    m->max = (struct nuvec_s){ -1e9f, -1e9f, -1e9f };
    for (uint32_t k = 0; k < nparts; k++) {
        NW_HUBROOM_NEED(8);
        uint32_t mat = nw_hubroom_u32(&p), nruns = nw_hubroom_u32(&p), nv = 0, nt = 0;
        if (mat >= (uint32_t)nw_hr.nmat || nruns > 4096) {
            return false;
        }
        NwHubRoomRun r;
        const uint8_t *from = p;
        for (uint32_t i = 0; i < nruns; i++) {
            if (!nw_hubroom_run(&r, &p, end)) {
                return false;
            }
            nv += r.nverts;
            nt += r.ntris;
        }
        NwGpuMesh *gm = nw_hubroom_mesh_new(nv, nt);
        if (!gm) {
            return false;
        }
        p = from;
        nv = nt = 0;
        for (uint32_t i = 0; i < nruns; i++) {
            if (!nw_hubroom_run(&r, &p, end) ||
                !nw_hubroom_fill(&r, &gm->mesh.verts[nv], &gm->mesh.tris[nt * 3], nv)) {
                return false;
            }
            nv += r.nverts;
            nt += r.ntris;
        }
        for (uint32_t i = 0; i < nv; i++) {
            const float *q = gm->mesh.verts[i].pos;
            nw_hubroom_grow(&m->min, &m->max, q[0], q[1], q[2]);
        }
        nw_gpu_queue(NW_GPU_UPLOAD_MESH, gm);
        m->mat[k] = (int)mat;
        m->mesh[k] = gm;
        m->nparts = (int)k + 1;
    }
    *pp = p;
    return true;
}

static uint8_t nw_hubroom_byte(float v)
{
    return (uint8_t)SDL_clamp(lrintf(v * 255.0f), 0, 255);
}

static void nw_hubroom_paint(uint8_t *bits, const uint8_t *src, uint32_t n, int op, int flags, const float par[2],
                             const uint8_t *mask, const uint8_t *add)
{
    float low = 1.0f, high = 0.0f;
    for (uint32_t i = 0; i < n && op == NW_HUBROOM_STRETCH; i++) {
        float t = (float)SDL_max(src[i * 4], SDL_max(src[i * 4 + 1], src[i * 4 + 2])) / 255.0f;
        low = SDL_min(low, t);
        high = SDL_max(high, t);
    }
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t *s = &src[i * 4];
        float c[3] = { s[0] / 255.0f, s[1] / 255.0f, s[2] / 255.0f };
        float top = SDL_max(c[0], SDL_max(c[1], c[2])), bot = SDL_min(c[0], SDL_min(c[1], c[2]));
        for (int k = 0; k < 3; k++) {
            float v = c[k];
            switch (op) {
            case NW_HUBROOM_GREY:
                v = top * par[0];
                break;
            case NW_HUBROOM_PANE:
                v = 0.8f * top + 0.4f * bot;
                break;
            case NW_HUBROOM_STRETCH:
                v = par[0] + (par[1] - par[0]) * (top - low) / SDL_max(high - low, 1e-6f);
                break;
            case NW_HUBROOM_REHUE:
                v = k == 0 ? top : k == 1 ? bot + (top - bot) * 6.0f * par[0] : bot;
                break;
            case NW_HUBROOM_MASK:
                v = (flags & NW_HUBROOM_LIGHT ? top : v) * (mask[i] / 255.0f * par[0]);
                v += add[i * 3 + (uint32_t)k] / 255.0f;
                break;
            default:
                break;
            }
            bits[i * 4 + 3 - (uint32_t)k] = nw_hubroom_byte(v);
        }
        bits[i * 4] = flags & NW_HUBROOM_FULL ? 255 : s[3];
    }
}

static bool nw_hubroom_texture(int i, const uint8_t **pp, const uint8_t *end)
{
    const uint8_t *p = *pp;
    NW_HUBROOM_NEED(20);
    uint32_t w = nw_hubroom_u16(p, 0), h = nw_hubroom_u16(p, 1), n = w * h;
    int part = (int16_t)nw_hubroom_u16(p, 2), mtl = nw_hubroom_u16(p, 3), op = p[8], flags = p[9];
    p += 12;
    float par[2];
    par[0] = nw_hubroom_f32(&p);
    par[1] = nw_hubroom_f32(&p);
    if (w < 8 || h < 8 || w > 512 || h > 512 || (w & (w - 1)) || (h & (h - 1))) {
        return false;
    }
    uint8_t *bits = SDL_malloc((size_t)n * 4);
    nw_hr.tex[i].w = w;
    nw_hr.tex[i].h = h;
    nw_hr.tex[i].bits = bits;
    const uint8_t *own = NULL;
    size_t more = op == NW_HUBROOM_OWN ? n : op == NW_HUBROOM_MASK ? (size_t)n * 4 : 0;
    if (!bits || !nw_hubroom_take(&p, end, more, &own)) {
        return false;
    }
    *pp = p;
    if (op == NW_HUBROOM_OWN) {
        for (uint32_t k = 0; k < n; k++) {
            bits[k * 4] = 255;
            memset(&bits[k * 4 + 1], own[k], 3);
        }
        return true;
    }
    const NwHubPixels *src = part >= 0 ? nw_hubdisc_pixels((uint32_t)part, (uint32_t)mtl) : NULL;
    if (!src || src->w != w || src->h != h) {
        return false;
    }
    nw_hubroom_paint(bits, src->rgba, n, op, flags, par, own, own + n);
    return true;
}

static bool nw_hubroom_parts(const uint8_t **pp, const uint8_t *end)
{
    static NwHubPart part[NW_HUBROOM_PARTS];
    const uint8_t *p = *pp;
    NW_HUBROOM_NEED(4);
    uint32_t n = nw_hubroom_u32(&p);
    if (n > NW_HUBROOM_PARTS) {
        return false;
    }
    for (uint32_t i = 0; i < n; i++) {
        NW_HUBROOM_NEED(64);
        part[i].character = nw_hubroom_u32(&p) != 0;
        memcpy(part[i].file, p, 40);
        memcpy(part[i].name, p + 40, 16);
        part[i].file[39] = part[i].name[15] = '\0';
        p += 56;
        part[i].nobjects = nw_hubroom_u32(&p);
        if (part[i].nobjects > 1024 || !nw_hubroom_take(&p, end, part[i].nobjects * 2, &part[i].objects)) {
            return false;
        }
    }
    *pp = p;
    return nw_hubdisc_open(part, n);
}

static bool nw_hubroom_own(const uint8_t **p, int *model)
{
    *model = (int)nw_hubroom_u32(p);
    return *model == -1 || (*model > 0 && *model < nw_hr.nmodels);
}

static void nw_hubroom_name(char name[8], const uint8_t **p)
{
    memcpy(name, *p, 8);
    name[7] = '\0';
    *p += 8;
}

static bool nw_hubroom_points(const uint8_t **pp, const uint8_t *end, struct nuvec_s *v, uint32_t max, int *n)
{
    const uint8_t *p = *pp;
    NW_HUBROOM_NEED(4);
    uint32_t count = nw_hubroom_u32(&p);
    if (count > max) {
        return false;
    }
    NW_HUBROOM_NEED((size_t)count * 12);
    for (uint32_t i = 0; i < count; i++) {
        struct nuvec_s q = nw_hubroom_vec(&p);
        v[i] = (struct nuvec_s){ q.x, q.z, q.y };
    }
    *n = (int)count;
    *pp = p;
    return true;
}

static bool nw_hubroom_parse_path(const uint8_t **pp, const uint8_t *end)
{
    const uint8_t *p = *pp;
    NW_HUBROOM_NEED(4);
    uint32_t n = nw_hubroom_u32(&p);
    if (n == 0 || n > NW_HUBROOM_PLATS) {
        return false;
    }
    NW_HUBROOM_NEED((size_t)n * 24);
    for (uint32_t i = 0; i < n; i++) {
        NwHubPlat *t = &nw_hr.room.plat[i];
        nw_hubroom_name(t->gem, &p);
        if (!nw_hubroom_own(&p, &t->solid) || !nw_hubroom_own(&p, &t->wire) || t->solid < 0 || t->wire < 0) {
            return false;
        }
        t->radius = nw_hubroom_f32(&p);
        t->height = nw_hubroom_f32(&p);
    }
    nw_hr.room.nplats = (int)n;
    NW_HUBROOM_NEED(4);
    n = nw_hubroom_u32(&p);
    if (n < 2 || n > NW_HUBROOM_PLACES) {
        return false;
    }
    NW_HUBROOM_NEED((size_t)n * 84);
    for (uint32_t i = 0; i < n; i++) {
        NwHubPlace *a = &nw_hr.room.place[i];
        nw_hubroom_name(a->name, &p);
        a->arrive = nw_hubroom_vec(&p);
        a->leave = nw_hubroom_vec(&p);
        for (int k = 0; k < 2; k++) {
            a->cam[k].pos = nw_hubroom_vec(&p);
            a->cam[k].look = nw_hubroom_vec(&p);
        }
        a->side = nw_hubroom_f32(&p);
    }
    nw_hr.room.nplaces = (int)n;
    NW_HUBROOM_NEED(4);
    n = nw_hubroom_u32(&p);
    if (n == 0 || n > NW_HUBROOM_RIDES) {
        return false;
    }
    for (uint32_t i = 0; i < n; i++) {
        NwHubRide *r = &nw_hr.room.ride[i];
        NW_HUBROOM_NEED(36);
        nw_hubroom_name(r->name, &p);
        r->plat = (int)nw_hubroom_u32(&p);
        r->upper = (int)nw_hubroom_u32(&p);
        r->lower = (int)nw_hubroom_u32(&p);
        int gem[2];
        bool ok = nw_hubroom_own(&p, &r->rail) && nw_hubroom_own(&p, &gem[0]) && nw_hubroom_own(&p, &gem[1]);
        r->npts = (int)nw_hubroom_u32(&p);
        if (!ok || r->plat < 0 || r->plat >= nw_hr.room.nplats || r->upper < 0 || r->upper >= r->lower ||
            r->lower >= nw_hr.room.nplaces || r->npts < 2 || r->npts > NW_HUBROOM_WAY) {
            return false;
        }
        NW_HUBROOM_NEED((size_t)r->npts * 36);
        float length = 0.0f;
        for (int k = 0; k < r->npts; k++) {
            r->pts[k].top = nw_hubroom_vec(&p);
            r->pts[k].cam.pos = nw_hubroom_vec(&p);
            r->pts[k].cam.look = nw_hubroom_vec(&p);
            length += k ? nw_hubroom_dist(r->pts[k].top, r->pts[k - 1].top) : 0.0f;
        }
        r->duration = SDL_clamp(length * 0.2f, 5.0f, 10.0f);
    }
    nw_hr.room.nrides = (int)n;
    *pp = p;
    return true;
}

static bool nw_hubroom_parse(const uint8_t *p, size_t size)
{
    const uint8_t *end = p + size;
    NW_HUBROOM_NEED(12);
    if (memcmp(p, "NWHR", 4) != 0) {
        return false;
    }
    p += 4;
    size_t length = nw_hubroom_u32(&p);
    if (length > (size_t)(end - p)) {
        return false;
    }
    end = p + length;
    NW_HUBROOM_NEED(4);
    if (nw_hubroom_u32(&p) != 6 || !nw_hubroom_parts(&p, end)) {
        return false;
    }
    NW_HUBROOM_NEED(4);
    uint32_t n = nw_hubroom_u32(&p);
    if (n > NW_HUBROOM_TEX) {
        return false;
    }
    for (uint32_t i = 0; i < n; i++) {
        if (!nw_hubroom_texture((int)i, &p, end)) {
            return false;
        }
    }
    nw_hr.ntex = (int)n;
    NW_HUBROOM_NEED(4);
    n = nw_hubroom_u32(&p);
    if (n > NW_HUBROOM_MAT) {
        return false;
    }
    NW_HUBROOM_NEED((size_t)n * 28);
    for (uint32_t i = 0; i < n; i++) {
        NwHubRoomMat *m = &nw_hr.mat[i];
        m->hub = (int)nw_hubroom_u32(&p);
        m->like = (int)nw_hubroom_u32(&p);
        m->tex = (int)nw_hubroom_u32(&p);
        m->alpha = nw_hubroom_f32(&p);
        m->umode = p[0];
        m->vmode = p[1];
        m->kind = p[2];
        p += 4;
        m->su = nw_hubroom_f32(&p);
        m->sv = nw_hubroom_f32(&p);
        if (m->tex >= nw_hr.ntex) {
            return false;
        }
    }
    nw_hr.nmat = (int)n;
    NW_HUBROOM_NEED(4);
    n = nw_hubroom_u32(&p);
    if (n == 0 || n > NW_HUBROOM_MODELS) {
        return false;
    }
    for (uint32_t i = 0; i < n; i++) {
        if (!nw_hubroom_parse_model(&nw_hr.model[i], &p, end)) {
            return false;
        }
        nw_hr.nmodels = (int)i + 1;
    }
    NW_HUBROOM_NEED(4);
    uint32_t nc = nw_hubroom_u32(&p);
    NW_HUBROOM_NEED((size_t)nc * 36);
    for (uint32_t i = 0; i < nc; i++, p += 36) {
        float q[9];
        memcpy(q, p, sizeof(q));
        if (!nw_hubroom_floor(q)) {
            return false;
        }
    }
    if (nw_hr.nfloor == 0 || !nw_hubroom_terrain_model(nw_hr.floor, nw_hr.nfloor)) {
        return false;
    }
    if (!nw_hubroom_parse_path(&p, end)) {
        return false;
    }
    NW_HUBROOM_NEED(4);
    n = nw_hubroom_u32(&p);
    if (n > NW_HUBROOM_FX) {
        return false;
    }
    NW_HUBROOM_NEED((size_t)n * 40 + 4);
    for (uint32_t i = 0; i < n; i++) {
        NwHubFx *f = &nw_hr.room.fx[i];
        memcpy(f->ptl, p, 16);
        f->ptl[15] = '\0';
        p += 16;
        f->mid = nw_hubroom_vec(&p);
        f->half = nw_hubroom_vec(&p);
    }
    nw_hr.room.nfx = (int)n;
    n = nw_hubroom_u32(&p);
    if (n > NW_HUBROOM_GATES) {
        return false;
    }
    for (uint32_t i = 0; i < n; i++) {
        NwHubGate *g = &nw_hr.room.gate[i];
        NW_HUBROOM_NEED(44);
        nw_hubroom_name(g->name, &p);
        g->foot = nw_hubroom_vec(&p);
        g->out[0] = nw_hubroom_f32(&p);
        g->out[1] = nw_hubroom_f32(&p);
        for (int k = 0; k < 3; k++) {
            g->rgb[k] = nw_hubroom_f32(&p);
        }
        if (!nw_hubroom_points(&p, end, g->row, NW_HUBROOM_ROWS, &g->nrows) ||
            !nw_hubroom_points(&p, end, g->line, NW_HUBROOM_LINE, &g->nline) || g->nline < 2) {
            return false;
        }
    }
    nw_hr.room.ngates = (int)n;
    return p == end;
}

const NwHubRoom *nw_hubroom_load(void)
{
    if (nw_hr.tried) {
        return nw_hr.ok ? &nw_hr.room : NULL;
    }
    nw_hr.tried = true;
    SDL_IOStream *io = SDL_IOFromConstMem(nw_hubroom_png, nw_hubroom_png_size);
    SDL_Surface *png = io ? SDL_LoadPNG_IO(io, true) : NULL;
    SDL_Surface *img = png ? SDL_ConvertSurface(png, SDL_PIXELFORMAT_RGBA32) : NULL;
    SDL_DestroySurface(png);
    if (img && img->pitch == img->w * 4) {
        nw_hr.ok = nw_hubroom_parse(img->pixels, (size_t)img->pitch * (size_t)img->h);
    }
    SDL_DestroySurface(img);
    nw_hubdisc_close();
    SDL_free(nw_hr.floor);
    nw_hr.floor = NULL;
    if (!nw_hr.ok) {
        nw_log_warn(NW_LOG_GAME, "hub path: bad data");
        return NULL;
    }
    nw_log_debug(NW_LOG_GAME, "hub path: %d textures, %d materials, %d models, %d rides", nw_hr.ntex, nw_hr.nmat,
                 nw_hr.nmodels, nw_hr.room.nrides);
    return &nw_hr.room;
}

static struct numtl_s *nw_hubroom_depth_material(void)
{
    struct numtl_s *mtl = NuMtlCreate(1);
    mtl->diffuse.r = mtl->diffuse.g = mtl->diffuse.b = 1.0f;
    mtl->alpha = 0.0f;
    mtl->attrib.cull = 2;
    mtl->attrib.alpha = 1;
    mtl->attrib.atst = 1;
    mtl->attrib.lighting = 2;
    mtl->attrib.colour = 1;
    mtl->sort_pri = NW_HUBROOM_PRI_DEPTH;
    NuMtlUpdate(mtl);
    return mtl;
}

static struct numtl_s *nw_hubroom_material(const NwHubRoomMat *m)
{
    struct nugscn_s *sc = world_scene[0];
    int from = m->hub >= 0 ? m->hub : m->like;
    const struct numtl_s *src = sc && from >= 0 && from < sc->nummtl ? sc->mtls[from] : NULL;
    struct numtl_s *mtl = NuMtlCreate(1);
    bool blend = src && src->attrib.alpha != 0;
    if (src) {
        mtl->attrib = src->attrib;
        mtl->K = src->K;
        mtl->L = src->L;
    }
    mtl->diffuse.r = 1.0f;
    mtl->diffuse.g = 1.0f;
    mtl->diffuse.b = 1.0f;
    mtl->alpha = !blend ? 1.0f : m->hub >= 0 ? src->alpha : m->alpha;
    mtl->attrib.cull = 2;
    if (!blend) {
        mtl->attrib.zmode = 0;
        mtl->attrib.alpha = 0;
    }
    mtl->attrib.lighting = 2;
    mtl->attrib.colour = 1;
    mtl->attrib.fx = 0;
    mtl->sort_pri = !blend                   ? NW_HUBROOM_PRI_SOLID :
                    mtl->attrib.alpha == 2 ? NW_HUBROOM_PRI_ADD :
                                               NW_HUBROOM_PRI_BLEND;
    if (m->hub >= 0 && src) {
        mtl->tid = src->tid;
        mtl->uanmmode = src->uanmmode;
        mtl->vanmmode = src->vanmmode;
        mtl->du = src->du;
        mtl->dv = src->dv;
        mtl->su = src->su;
        mtl->sv = src->sv;
    } else {
        mtl->tid = m->tex >= 0 ? nw_hr.tid[m->tex] : 0;
        mtl->uanmmode = m->umode;
        mtl->vanmmode = m->vmode;
        mtl->su = m->su;
        mtl->sv = m->sv;
    }
    NuMtlUpdate(mtl);
    return mtl;
}

static struct nugeom_s **nw_hubroom_geom(NwHubRoomModel *m, struct nugeom_s *geom, int k, struct numtl_s *mtl,
                                         struct nugeom_s **next)
{
    SDL_zerop(geom);
    geom->mtl = mtl;
    geom->dmastream = m->mesh[k];
    m->gobj.tricount += (int)m->mesh[k]->mesh.ntris;
    *next = geom;
    return &geom->next;
}

void nw_hubroom_scene(void)
{
    for (int i = 0; i < nw_hr.ntex; i++) {
        struct nutex_s spec = { .type = 3, .width = (int)nw_hr.tex[i].w, .height = (int)nw_hr.tex[i].h, .mmcnt = 0,
                                .bits = (void *)nw_hr.tex[i].bits, .pal = NULL };
        nw_hr.tid[i] = NuTexCreate(&spec);
    }
    for (int i = 0; i < nw_hr.nmat; i++) {
        nw_hr.mtl[i] = nw_hubroom_material(&nw_hr.mat[i]);
    }
    nw_hr.depth = nw_hubroom_depth_material();
    for (int i = 0; i < nw_hr.nmodels; i++) {
        NwHubRoomModel *m = &nw_hr.model[i];
        struct nugeom_s **next = &m->gobj.geom;
        SDL_zerop(&m->gobj);
        for (int k = 0; k < m->nparts; k++) {
            if (nw_hr.mat[m->mat[k]].like == NW_HUBROOM_FIGURE) {
                next = nw_hubroom_geom(m, &m->depth[k], k, nw_hr.depth, next);
            }
            next = nw_hubroom_geom(m, &m->geom[k], k, nw_hr.mtl[m->mat[k]], next);
        }
        m->gobj.type = 0;
        m->gobj.ngobjs = 1;
        m->gobj.min = m->min;
        m->gobj.max = m->max;
    }
}

void nw_hubroom_draw(int model, struct numtx_s *mtx)
{
    NuRndrGScnObj(&nw_hr.model[model].gobj, mtx);
}
