#include "gameplay/hubdisc.h"

#include <string.h>

#include <SDL3/SDL.h>

#include "gfx/gsc.h"
#include "gfx/packet.h"
#include "gfx/rndr.h"
#include "gfx/tex.h"
#include "gfx/vif.h"
#include "nu3d/nuanim.h"
#include "nu3d/nugobj.h"
#include "nu3d/nuhgobj.h"
#include "nu3d/numtl.h"
#include "numath/numtx.h"
#include "platform/log.h"
#include "port/heap.h"
#include "shim/shim.h"
#include "vfs/rnc.h"
#include "vfs/vfs.h"

void *NuDatOpen(char *name, char **mem, s32 *used);
void NuDatSet(void *dat);
void NuDatClose(void *dat);
void NuHGobjEval(struct NUHGOBJ_s *hobj, int njanims, struct NUJOINTANIM_s *janim, struct numtx_s *mtx_array);
void NuMtxMulVU0(struct numtx_s *dst, struct numtx_s *a, struct numtx_s *b);

#define NW_HUBDISC_SCENES 12
#define NW_HUBDISC_MTLS 48
#define NW_HUBDISC_JOINTS 256
#define NW_HUBDISC_BYTES 0x140000
#define NW_HUBDISC_SPECIAL 0x50

typedef struct {
    char file[40];
    uint8_t *data;
    NwGsc gsc;
} NwHubScene;

typedef struct {
    NwHubVert *verts;
    uint32_t nverts, cap;
    int scene;
    uint32_t nmtl;
    uint32_t mtl[NW_HUBDISC_MTLS];
    const struct numtl_s *game[NW_HUBDISC_MTLS];
    NwHubPixels pix[NW_HUBDISC_MTLS];
} NwHubModel;

static struct {
    NwHubScene scene[NW_HUBDISC_SCENES];
    int nscenes;
    NwHubModel *model;
    uint32_t nmodels;
} nw_hd;

static uint8_t *nw_hubdisc_read(const char *path, size_t *size)
{
    NwVfsFile *f = nw_vfs_open(nw_shim_file_vfs(), path, NW_VFS_READ);
    int64_t n = f ? nw_vfs_size(f) : 0;
    uint8_t *raw = n > 0 ? SDL_malloc((size_t)n) : NULL;
    bool ok = raw && nw_vfs_read(f, raw, (size_t)n) == n;
    if (f) {
        nw_vfs_close(f);
    }
    uint32_t full, packed;
    *size = (size_t)n;
    if (ok && nw_rnc_header(raw, (size_t)n, &full, &packed)) {
        uint8_t *out = packed <= (size_t)n - NW_RNC_HEADER ? SDL_malloc(full ? full : 1) : NULL;
        const uint8_t *in = raw + NW_RNC_HEADER;
        ok = out && nw_rnc_unpack(in, in + packed, out, out + full) == (int64_t)full;
        SDL_free(raw);
        raw = out;
        *size = full;
    }
    if (!ok) {
        SDL_free(raw);
        return NULL;
    }
    return raw;
}

static int nw_hubdisc_scene(const char *file)
{
    for (int i = 0; i < nw_hd.nscenes; i++) {
        if (SDL_strcmp(nw_hd.scene[i].file, file) == 0) {
            return i;
        }
    }
    if (nw_hd.nscenes == NW_HUBDISC_SCENES) {
        return -1;
    }
    NwHubScene *s = &nw_hd.scene[nw_hd.nscenes];
    size_t size;
    SDL_strlcpy(s->file, file, sizeof(s->file));
    s->data = nw_hubdisc_read(file, &size);
    if (!s->data || !nw_gsc_open(&s->gsc, s->data, size)) {
        SDL_free(s->data);
        s->data = NULL;
        return -1;
    }
    return nw_hd.nscenes++;
}

static const NwGscChunk *nw_hubdisc_chunk(const NwGsc *g, uint32_t id)
{
    for (uint32_t i = g->nchunks; i-- > 0;) {
        if (g->chunks[i].id == id) {
            return &g->chunks[i];
        }
    }
    return NULL;
}

static int nw_hubdisc_named(const NwGsc *g, const char *name)
{
    const NwGscChunk *spec = nw_hubdisc_chunk(g, NW_GSC_ID('S', 'P', 'E', 'C'));
    const NwGscChunk *text = nw_hubdisc_chunk(g, NW_GSC_ID('N', 'T', 'B', 'L'));
    uint32_t n = 0;
    if (!spec || !text || spec->size < 8 || text->size < 4) {
        return -1;
    }
    memcpy(&n, g->data + spec->offset, 4);
    n = SDL_min(n, (spec->size - 8) / NW_HUBDISC_SPECIAL);
    size_t len = SDL_strlen(name) + 1;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t ix[2];
        memcpy(ix, g->data + spec->offset + 8 + i * NW_HUBDISC_SPECIAL + 0x40, 8);
        if (ix[0] < g->ninsts && ix[1] <= text->size - 4 && len <= text->size - 4 - ix[1] &&
            memcmp(g->data + text->offset + 4 + ix[1], name, len) == 0) {
            return nw_gsc_inst(g, ix[0]).objid;
        }
    }
    return -1;
}

static NwHubVert *nw_hubdisc_grow(NwHubModel *m, uint32_t n)
{
    if (m->cap - m->nverts < n) {
        uint32_t cap = SDL_max(m->cap * 2, m->nverts + n);
        NwHubVert *v = SDL_realloc(m->verts, cap * sizeof(*v));
        if (!v) {
            return NULL;
        }
        m->verts = v;
        m->cap = cap;
    }
    m->nverts += n;
    return &m->verts[m->nverts - n];
}

static bool nw_hubdisc_uses(NwHubModel *m, uint32_t mtl, const struct numtl_s *game)
{
    for (uint32_t i = 0; i < m->nmtl; i++) {
        if (m->mtl[i] == mtl && m->game[i] == game) {
            return true;
        }
    }
    if (m->nmtl == NW_HUBDISC_MTLS) {
        return false;
    }
    m->mtl[m->nmtl] = mtl;
    m->game[m->nmtl++] = game;
    return true;
}

static bool nw_hubdisc_place(const NwGsc *g, int object, float m[16])
{
    for (uint32_t i = 0; i < g->ninsts; i++) {
        NwGscInst in = nw_gsc_inst(g, i);
        if (in.objid == object) {
            memcpy(m, in.mtx, sizeof(in.mtx));
            return true;
        }
    }
    return false;
}

static bool nw_hubdisc_object(NwHubModel *m, const NwGsc *g, int object, bool placed)
{
    if (object < 0 || (uint32_t)object >= g->nobjects) {
        return false;
    }
    NwVifMesh mesh = { 0 };
    const NwGscObject *o = &g->objects[object];
    bool ok = true;
    for (uint32_t i = 0; ok && i < o->count; i++) {
        const NwGscBlob *b = &g->blobs[o->first + i];
        if (!b->ot && !b->faceon) {
            ok = nw_hubdisc_uses(m, b->mtl, NULL) && nw_vif_decode(&mesh, g->data + b->offset, b->size);
        }
    }
    float at[16];
    NwHubVert *v = ok && mesh.nverts ? nw_hubdisc_grow(m, mesh.nverts) : NULL;
    ok = ok && (v || !mesh.nverts) && (!placed || !mesh.nverts || nw_hubdisc_place(g, object, at));
    for (uint32_t i = 0; ok && i < mesh.nverts; i++) {
        const NwVifVertex *s = &mesh.verts[i];
        for (int k = 0; k < 3; k++) {
            v[i].pos[k] = !placed ? s->pos[k]
                                  : s->pos[0] * at[k] + s->pos[1] * at[4 + k] + s->pos[2] * at[8 + k] + at[12 + k];
        }
        memcpy(v[i].tex, s->tex, sizeof(v[i].tex));
        memcpy(v[i].col, s->col, sizeof(v[i].col));
    }
    nw_vif_free(&mesh);
    return ok;
}

static bool nw_hubdisc_level(NwHubModel *m, const NwHubPart *part)
{
    m->scene = nw_hubdisc_scene(part->file);
    if (m->scene < 0) {
        return false;
    }
    const NwGsc *g = &nw_hd.scene[m->scene].gsc;
    if (part->name[0]) {
        return nw_hubdisc_object(m, g, nw_hubdisc_named(g, part->name), false);
    }
    for (uint32_t i = 0; i < part->nobjects; i++) {
        uint16_t object;
        memcpy(&object, part->objects + i * 2, 2);
        if (!nw_hubdisc_object(m, g, object, part->nobjects > 1)) {
            return false;
        }
    }
    return true;
}

static bool nw_hubdisc_copy(NwHubPixels *p, const NwTex *t)
{
    if (!t->nlevels) {
        return false;
    }
    p->w = t->levels[0].width;
    p->h = t->levels[0].height;
    p->rgba = SDL_malloc((size_t)p->w * p->h * 4);
    for (uint32_t y = 0; p->rgba && y < p->h; y++) {
        nw_tex_rgba(t, y, p->rgba + (size_t)y * p->w * 4);
    }
    return p->rgba != NULL;
}

static void nw_hubdisc_xform(float out[3], const float v[3], const struct numtx_s *t)
{
    out[0] = v[0] * t->_00 + v[1] * t->_10 + v[2] * t->_20 + t->_30;
    out[1] = v[0] * t->_01 + v[1] * t->_11 + v[2] * t->_21 + t->_31;
    out[2] = v[0] * t->_02 + v[1] * t->_12 + v[2] * t->_22 + t->_32;
}

static bool nw_hubdisc_rigid(NwHubModel *m, struct nugobj_s *gobj, const struct numtx_s *t)
{
    for (; gobj; gobj = gobj->next_gobj) {
        for (struct nugeom_s *geom = gobj->geom; geom; geom = geom->next) {
            const NwGpuMesh *gm = geom->dmastream;
            if (!gm || !geom->mtl || !gm->mesh.nverts) {
                continue;
            }
            NwHubVert *v = nw_hubdisc_uses(m, 0, geom->mtl) ? nw_hubdisc_grow(m, gm->mesh.nverts) : NULL;
            if (!v) {
                return false;
            }
            for (uint32_t i = 0; i < gm->mesh.nverts; i++) {
                const NwVifVertex *s = &gm->mesh.verts[i];
                nw_hubdisc_xform(v[i].pos, s->pos, t);
                memcpy(v[i].tex, s->tex, sizeof(v[i].tex));
                memset(v[i].col, 0x80, sizeof(v[i].col));
            }
        }
    }
    return true;
}

static bool nw_hubdisc_skin(NwHubModel *m, struct nugobj_s *gobj, const struct numtx_s *pal)
{
    for (; gobj; gobj = gobj->next_gobj) {
        for (struct nugeom_s *geom = gobj->geom; geom; geom = geom->next) {
            const NwGpuSkin *gs = (const NwGpuSkin *)geom->skindma;
            if (!gs || !geom->mtl || !gs->skin.nverts) {
                continue;
            }
            NwHubVert *v = nw_hubdisc_uses(m, 0, geom->mtl) ? nw_hubdisc_grow(m, gs->skin.nverts) : NULL;
            if (!v) {
                return false;
            }
            for (uint32_t i = 0; i < gs->skin.nverts; i++) {
                const NwVifSkinVertex *s = &gs->skin.verts[i];
                memset(v[i].pos, 0, sizeof(v[i].pos));
                for (int k = 0; k < 8; k++) {
                    float w = s->weight[k] / 32768.0f, q[3];
                    if (w != 0.0f) {
                        nw_hubdisc_xform(q, s->pos, &pal[s->joint[k]]);
                        v[i].pos[0] += w * q[0];
                        v[i].pos[1] += w * q[1];
                        v[i].pos[2] += w * q[2];
                    }
                }
                v[i].tex[0] = (int16_t)(s->uv[0] * 4096.0f);
                v[i].tex[1] = (int16_t)(s->uv[1] * 4096.0f);
                memset(v[i].col, 0x80, sizeof(v[i].col));
            }
        }
    }
    return true;
}

static bool nw_hubdisc_character(NwHubModel *m, char *buf, const NwHubPart *part)
{
    static struct numtx_s at[NW_HUBDISC_JOINTS], pal[NW_HUBDISC_JOINTS];
    union variptr_u cursor = { .charptr = buf };
    struct NUHGOBJ_s *o = NuGHGRead(&cursor, (char *)part->file);
    if (!o) {
        return false;
    }
    bool ok = o->num_layers > 0;
    if (ok) {
        NuHGobjEval(o, 0, NULL, at);
        for (int j = 0; j < o->num_joints; j++) {
            NuMtxMulVU0(&pal[j], &o->INV_WT[j], &at[j]);
        }
        struct NULAYERDATA_s *l = &o->layers[0];
        for (int set = 0; set < 2; set++) {
            struct nugobj_s **gobjs = set ? l->blend_gobjs : l->gobjs;
            for (int j = 0; ok && gobjs && j < o->num_joints; j++) {
                ok = nw_hubdisc_rigid(m, gobjs[j], &at[j]);
            }
        }
        ok = ok && nw_hubdisc_skin(m, l->skin_gobj, pal) && nw_hubdisc_skin(m, l->blend_skin_gobj, pal);
    }
    for (uint32_t i = 0; ok && i < m->nmtl; i++) {
        const NwGpuTex *t = m->game[i]->tid > 0 ? nw_rndr_texture(m->game[i]->tid) : NULL;
        ok = !t || nw_hubdisc_copy(&m->pix[i], &t->tex);
    }
    NuHGobjDestroy(o);
    nw_heap_release(o);
    return ok;
}

bool nw_hubdisc_open(const NwHubPart *parts, uint32_t count)
{
    nw_hubdisc_close();
    nw_hd.model = SDL_calloc(count ? count : 1, sizeof(*nw_hd.model));
    if (!nw_hd.model) {
        return false;
    }
    nw_hd.nmodels = count;
    bool ok = true;
    char *buf = NULL;
    void *dat = NULL;
    for (uint32_t i = 0; ok && i < count; i++) {
        NwHubModel *m = &nw_hd.model[i];
        if (!parts[i].character) {
            ok = nw_hubdisc_level(m, &parts[i]);
        } else {
            m->scene = -1;
            if (!buf) {
                buf = SDL_malloc(NW_HUBDISC_BYTES);
                if (!buf) {
                    return false;
                }
                nw_load_buffer(buf, NW_HUBDISC_BYTES);
                dat = NuDatOpen("chars.dat", NULL, NULL);
                NuDatSet(dat);
            }
            ok = nw_hubdisc_character(m, buf, &parts[i]);
        }
        if (!ok) {
            nw_log_warn(NW_LOG_GAME, "hub path: %s %s did not load", parts[i].file, parts[i].name);
        }
    }
    if (buf) {
        NuDatSet(NULL);
        if (dat) {
            NuDatClose(dat);
        }
        nw_load_buffer(buf, 0);
        SDL_free(buf);
    }
    return ok;
}

const NwHubVert *nw_hubdisc_verts(uint32_t part, uint32_t *count)
{
    *count = part < nw_hd.nmodels ? nw_hd.model[part].nverts : 0;
    return *count ? nw_hd.model[part].verts : NULL;
}

const NwHubPixels *nw_hubdisc_pixels(uint32_t part, uint32_t material)
{
    if (part >= nw_hd.nmodels || material >= nw_hd.model[part].nmtl) {
        return NULL;
    }
    NwHubModel *m = &nw_hd.model[part];
    NwHubPixels *p = &m->pix[material];
    if (!p->rgba && m->scene >= 0) {
        const NwGsc *g = &nw_hd.scene[m->scene].gsc;
        NwTex t;
        int32_t tid = nw_gsc_mtl(g, m->mtl[material]).tid;
        if (tid >= 0 && nw_gsc_texture(g, (uint32_t)tid, &t)) {
            nw_hubdisc_copy(p, &t);
            nw_tex_free(&t);
        }
    }
    return p->rgba ? p : NULL;
}

void nw_hubdisc_close(void)
{
    for (uint32_t i = 0; i < nw_hd.nmodels; i++) {
        SDL_free(nw_hd.model[i].verts);
        for (uint32_t k = 0; k < nw_hd.model[i].nmtl; k++) {
            SDL_free(nw_hd.model[i].pix[k].rgba);
        }
    }
    SDL_free(nw_hd.model);
    for (int i = 0; i < nw_hd.nscenes; i++) {
        nw_gsc_close(&nw_hd.scene[i].gsc);
        SDL_free(nw_hd.scene[i].data);
    }
    SDL_zero(nw_hd);
}
