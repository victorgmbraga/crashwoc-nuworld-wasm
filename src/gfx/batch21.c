#include "gfx/batch21.h"

#include <math.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "gfx/gl.h"
#include "data/image_tables.h"
#include "gfx/share21.h"
#include "gfx/vu.h"

#define NW_BATCH_VERTS 65535 /* 16-bit indices */
#define NW_BATCH_KEPT 256
#define NW_BATCH_IDLE 90 /* packets a kept batch outlives its last use by */
#define NW_BATCH_NONE UINT32_MAX
/* The driver and its kernel side pay for each buffer that a frame reads, and Mesa for each change of vertex array: what
 * stays the same lives in a few large ones. A segment is filled from its start, and emptied whole when its turn comes. */
#define NW_SEGS 6
#define NW_SEG_VERTS 65536
#define NW_SEG_IDX (3 * 65536)
#define NW_MESH_VERTS 65536
#define NW_SKIN_IDX (4 * 65536)

typedef struct NwBatchVertex {
    float pos[3];
    int16_t tex[2];
    uint8_t col[4];
} NwBatchVertex;

typedef float NwVec4 __attribute__((ext_vector_type(4), aligned(4)));

typedef struct NwKept {
    uint64_t key;
    uint64_t seen;
    int seg; /* -1: seen once, not made yet */
    uint32_t vat, iat;
    float box[2][3];
    uint8_t alpha_min;
} NwKept;

typedef struct NwSeg {
    GLuint vao, vbo, ibo;
    uint32_t nverts, nidx;
    uint32_t turn; /* what was put in before it was emptied has another */
} NwSeg;

static struct {
    NwBatch *batch;
    uint32_t nbatch, batchcap;
    uint32_t *of; /* per command */
    uint8_t *lit; /* whether it is one of TRIC with lights */
    uint32_t ofcap, ncmds;
    NwBatchVertex *verts;
    uint16_t *idx;
    uint32_t vcap, icap;
    GLuint vao, vbo, ibo;
    NwKept kept[NW_BATCH_KEPT];
    NwSeg seg[NW_SEGS], meshes, skins;
    int at; /* the segment being filled */
    uint64_t run;
    uint32_t draws, worked;
} nw_bt;

int nw_batches_off = -1;

void nw_batches_reset(void)
{
    uint32_t meshes = nw_bt.meshes.turn, skins = nw_bt.skins.turn;
    nw_bt.vao = nw_bt.vbo = nw_bt.ibo = 0;
    memset(nw_bt.kept, 0, sizeof(nw_bt.kept));
    memset(nw_bt.seg, 0, sizeof(nw_bt.seg));
    nw_bt.meshes = (NwSeg){ .turn = meshes + 1 };
    nw_bt.skins = (NwSeg){ .turn = skins + 1 };
    nw_bt.at = 0;
}

const NwBatch *nw_batch_of(uint32_t i)
{
    return i < nw_bt.ncmds && nw_bt.of[i] != NW_BATCH_NONE ? &nw_bt.batch[nw_bt.of[i]] : NULL;
}

void nw_batches_stats(uint32_t *batches, uint32_t *draws, uint32_t *verts)
{
    *batches = nw_bt.nbatch;
    *draws = nw_bt.draws;
    *verts = nw_bt.worked;
}

/* The world's directions that move a point by a face-on quad's unit of x and of y on the screen and leave its depth:
 * d with d x vs = (x, 0, 0, 0), then (0, y, 0, 0). False when the view has none. */
static bool nw_batch_faceon(const NwView *v, float x, float y, NwVec4 span[2])
{
    float a[3][3], cof[3][3], det = 0.0f;
    static const int col[3] = { 0, 1, 3 };
    for (int r = 0; r < 3; r++) {
        for (int k = 0; k < 3; k++) {
            a[r][k] = v->vs[r * 4 + col[k]];
        }
    }
    for (int r = 0; r < 3; r++) {
        for (int k = 0; k < 3; k++) {
            int r1 = (r + 1) % 3, r2 = (r + 2) % 3, k1 = (k + 1) % 3, k2 = (k + 2) % 3;
            cof[r][k] = a[r1][k1] * a[r2][k2] - a[r1][k2] * a[r2][k1];
        }
        det += a[r][0] * cof[r][0];
    }
    if (det == 0.0f) {
        return false;
    }
    for (int i = 0; i < 2; i++) {
        float f = (i ? y : x) / det;
        float d[3] = { cof[0][i] * f, cof[1][i] * f, cof[2][i] * f }, z = 0.0f, size = 0.0f;
        for (int r = 0; r < 3; r++) {
            z += d[r] * v->vs[r * 4 + 2];
            size += fabsf(d[r] * v->vs[r * 4 + 2]);
        }
        if (fabsf(z) > 1e-3f * size) {
            return false;
        }
        span[i] = (NwVec4){ d[0], d[1], d[2], 0.0f };
    }
    return true;
}

static NwVuProgram nw_batch_program(const NwCmd *c)
{
    static struct {
        const void *mpg;
        NwVuProgram program;
    } last[8];
    static uint32_t next;
    for (uint32_t i = 0; i < SDL_arraysize(last); i++) {
        if (last[i].mpg == c->mpg && c->mpg) {
            return last[i].program;
        }
    }
    const NwVuProg *mpg = c->mpg;
    NwVuProgram program = nw_vu_program(mpg ? mpg->name : NULL);
    last[next].mpg = c->mpg;
    last[next].program = program;
    next = (next + 1) % SDL_arraysize(last);
    return program;
}

/* The matrices of the draws that stay in their object's space. A mesh that such a draw may go over, for its shine, has
 * to stay there too: the same corners give the same depth only by the same sums. */
static struct {
    uint64_t local[256];
    uint32_t n;
} nw_bt_apart;

static uint64_t nw_batch_mix(uint64_t h, const void *data, size_t n);

static bool nw_batch_apart(const NwCmd *c)
{
    uint64_t h = nw_batch_mix(1, c->local, sizeof(c->local));
    for (uint32_t i = 0; i < nw_bt_apart.n; i++) {
        if (nw_bt_apart.local[i] == h) {
            return true;
        }
    }
    return nw_bt_apart.n == SDL_arraysize(nw_bt_apart.local);
}

static void nw_batch_find_apart(const NwPacket *p)
{
    nw_bt_apart.n = 0;
    for (uint32_t i = 0; i < p->ncmds && nw_bt_apart.n < SDL_arraysize(nw_bt_apart.local); i++) {
        const NwCmd *c = &p->cmds[i];
        if (c->op == NW_CMD_DRAW_OT ||
            (c->op == NW_CMD_DRAW && nw_batch_program(c) != NW_VU_TRICU && nw_batch_program(c) != NW_VU_TRIC)) {
            uint64_t h = nw_batch_mix(1, c->local, sizeof(c->local));
            if (!nw_bt_apart.n || nw_bt_apart.local[nw_bt_apart.n - 1] != h) {
                nw_bt_apart.local[nw_bt_apart.n++] = h;
            }
        }
    }
}

static bool nw_batch_fits(const NwPacket *p, const NwCmd *c)
{
    const float *l = c->local;
    if (c->op == NW_CMD_SPRITES) {
        NwVec4 span[2];
        if (!c->sprites || !c->sprites->vao || !c->sprites->sprites.count ||
            (!c->sprites->sprites.facey && 
             !nw_batch_faceon(&p->views[c->view], p->views[c->view].faceon[1], p->views[c->view].faceon[3], span))) {
            return false;
        }
    } else if (c->op == NW_CMD_DRAW) {
        NwVuProgram program = nw_batch_program(c);
        if (!c->mesh || !c->mesh->vao || !c->mesh->mesh.ntris || c->mesh->mesh.nverts > NW_BATCH_VERTS ||
            (program != NW_VU_TRICU && (program != NW_VU_TRIC || nw_batches_off == 2 || nw_batch_apart(c)))) {
            return false;
        }
    } else if (c->op == NW_CMD_PARTICLES) {
        NwVec4 span[2];
        const NwGpuTex *tex = c->mtl != NW_MTL_NONE ? p->mtls[c->mtl].tex : NULL;
        if (!tex || !tex->tex.nlevels || c->ptllist >= p->nptllists || c->first + c->count > p->nptls || !c->count ||
            c->count > NW_BATCH_VERTS / 4 || !nw_batch_faceon(&p->views[c->view], 1.0f, 1.0f, span)) {
            return false;
        }
    } else {
        return false;
    }
    if (c->mtl != NW_MTL_NONE && p->mtls[c->mtl].surf.addr) {
        return false;
    }
    return l[3] == 0.0f && l[7] == 0.0f && l[11] == 0.0f && l[15] == 1.0f;
}

/* Of the material, what a vertex-coloured draw reads. */
static bool nw_batch_same(const NwPacket *p, const NwCmd *a, const NwCmd *b)
{
    if (a->view != b->view || (a->op == NW_CMD_PARTICLES) != (b->op == NW_CMD_PARTICLES)) {
        return false;
    }
    bool ra = a->op == NW_CMD_DRAW && a->mesh->mesh.uvrow, rb = b->op == NW_CMD_DRAW && b->mesh->mesh.uvrow;
    if (a->mtl == b->mtl) {
        return ra == rb;
    }
    if (a->mtl == NW_MTL_NONE || b->mtl == NW_MTL_NONE) {
        return false;
    }
    const NwMtlSnap *x = &p->mtls[a->mtl], *y = &p->mtls[b->mtl];
    int32_t zero[2] = { 0, 0 };
    return x->tex == y->tex && memcmp(&x->gs, &y->gs, sizeof(x->gs)) == 0 &&
           memcmp(ra ? x->row : zero, rb ? y->row : zero, sizeof(zero)) == 0;
}

static uint64_t nw_batch_mix(uint64_t h, const void *data, size_t n)
{
    const uint8_t *d = data;
    for (size_t i = 0; i + 8 <= n; i += 8) {
        uint64_t w;
        memcpy(&w, d + i, 8);
        h = (h ^ w) * 0x9E3779B97F4A7C15u;
        h ^= h >> 32;
    }
    return h;
}

/* A facey quad's half-width direction in the object's space (VF15). */
static void nw_batch_facey(const NwPacket *p, const NwCmd *c, float dir[4])
{
    const float *f = p->views[c->view].faceon;
    float len = 0.0f;
    for (int r = 0; r < 3; r++) {
        dir[r] = c->local[r * 4] * f[0] + c->local[r * 4 + 2] * f[2];
        len += dir[r] * dir[r];
    }
    for (int r = 0; r < 3; r++) {
        dir[r] /= sqrtf(len);
    }
    dir[3] = 0.0f;
}

static const float nw_batch_black[4]; /* the diffuse without a material */

/* What a batch's vertices span. */
typedef struct NwBatchSpan {
    NwVec4 lo, hi;
    uint8_t alpha;
} NwBatchSpan;

static void nw_batch_span_end(const NwBatchSpan *s, float box[2][3], uint8_t *alpha)
{
    for (int k = 0; k < 3; k++) {
        box[0][k] = s->lo[k];
        box[1][k] = s->hi[k];
    }
    *alpha = s->alpha;
}

static const NwBatchSpan nw_batch_empty = { { 1e30f, 1e30f, 1e30f, 1e30f }, { -1e30f, -1e30f, -1e30f, -1e30f }, 0xFF };

/* One that the GPU's memory takes in two writes. */
static inline void nw_batch_store(NwBatchVertex *out, NwVec4 at, const int16_t tex[2], const uint8_t col[4], NwBatchSpan *s)
{
    float t;
    s->lo = at < s->lo ? at : s->lo;
    s->hi = at > s->hi ? at : s->hi;
    s->alpha = SDL_min(s->alpha, col[3]);
    memcpy(&t, tex, 4);
    at.w = t;
    memcpy(out, &at, 16);
    memcpy(out->col, col, 4);
}

static uint32_t nw_batch_mesh(const NwPacket *p, const NwCmd *c, bool lit, NwBatchVertex *out, uint16_t *idx, uint32_t base,
                              NwBatchSpan *span)
{
    const NwVifMesh *m = &c->mesh->mesh;
    NwVec4 row[4];
    memcpy(row, c->local, sizeof(row));
    if (lit) { /* TRIC's colours: each vertex's own and the lit diffuse, whole numbers as the VU gives the GS */
        const float *diffuse = c->mtl != NW_MTL_NONE ? p->mtls[c->mtl].diffuse : nw_batch_black;
        NwVuObject o = { 0 };
        nw_vu1init_lights(&o, c->local, &p->lights[c->light]);
        NwVec4 dir[3], col[3], all = { 0 };
        for (int k = 0; k < 3; k++) { /* by the normal's x, y and z */
            dir[k] = (NwVec4){ o.lightdir[0][k], o.lightdir[1][k], o.lightdir[2][k], 0.0f };
            col[k] = (NwVec4){ o.lightcol[k][0] * diffuse[0], o.lightcol[k][1] * diffuse[1], o.lightcol[k][2] * diffuse[2], 0.0f };
            all[k] = o.ambient[k] * diffuse[k] + 0.5f;
        }
        for (uint32_t i = 0; i < m->nverts; i++) {
            const NwVifVertex *v = &m->verts[i];
            NwVec4 nl = dir[0] * v->pos[3] + dir[1] * ((float)v->tex[2] * (1.0f / 4096.0f)) +
                        dir[2] * ((float)v->tex[3] * (1.0f / 4096.0f));
            NwVec4 rgb = all + (NwVec4){ (float)v->col[0], (float)v->col[1], (float)v->col[2], 0.0f };
            for (int k = 0; k < 3; k++) {
                rgb += col[k] * (nl[k] > 0.0f ? nl[k] : 0.0f);
            }
            uint8_t to[4] = { 0, 0, 0, v->col[3] };
            for (int k = 0; k < 3; k++) {
                to[k] = rgb[k] > 0.0f ? rgb[k] < 255.0f ? (uint8_t)rgb[k] : 255 : 0;
            }
            nw_batch_store(&out[i], row[0] * v->pos[0] + row[1] * v->pos[1] + row[2] * v->pos[2] + row[3], v->tex, to, span);
        }
    } else {
        for (uint32_t i = 0; i < m->nverts; i++) {
            const NwVifVertex *v = &m->verts[i];
            nw_batch_store(&out[i], row[0] * v->pos[0] + row[1] * v->pos[1] + row[2] * v->pos[2] + row[3], v->tex, v->col, span);
        }
    }
    uint32_t n = m->ntris * 3;
    for (uint32_t i = 0; i < n; i++) {
        idx[i] = (uint16_t)(m->tris[i] + base);
    }
    return m->nverts;
}

static uint32_t nw_batch_sprites(const NwPacket *p, const NwCmd *c, NwBatchVertex *out, uint16_t *idx, uint32_t base,
                                 NwBatchSpan *span)
{
    static const uint16_t quad[6] = { 0, 1, 2, 1, 3, 2 };
    const NwVifSprites *s = &c->sprites->sprites;
    float dir[4];
    NwVec4 row[4], x1, y1; /* the corner at (1, 1) of a sprite of size 1 */
    memcpy(row, c->local, sizeof(row));
    if (s->facey) {
        nw_batch_facey(p, c, dir);
        x1 = -(row[0] * dir[0] + row[1] * dir[1] + row[2] * dir[2]);
        y1 = row[1];
    } else {
        NwVec4 span[2];
        nw_batch_faceon(&p->views[c->view], p->views[c->view].faceon[1], p->views[c->view].faceon[3], span);
        x1 = span[0];
        y1 = span[1];
    }
    for (uint32_t i = 0; i < s->count; i++) {
        const NwVifSprite *sp = &s->sprites[i];
        NwVec4 at = row[0] * sp->pos[0] + row[1] * sp->pos[1] + row[2] * sp->pos[2] + row[3];
        for (int k = 0; k < 4; k++) {
            float x = 1.0f - 2.0f * (float)(k & 1), y = 1.0f - 2.0f * (float)(k >> 1);
            NwBatchVertex *v = &out[i * 4 + (uint32_t)k];
            const int16_t tex[2] = { (int16_t)((k & 1) * 4096), (int16_t)((k >> 1) * 4096) };
            nw_batch_store(v, at + x1 * (x * sp->size[0]) + y1 * (y * sp->size[1]), tex, sp->col, span);
        }
        for (int k = 0; k < 6; k++) {
            idx[i * 6 + (uint32_t)k] = (uint16_t)(base + i * 4 + quad[k]);
        }
    }
    return s->count * 4;
}

/* ptl.vsm: the age in 64ths picks the corners' offsets (GS units) and the colour; dead before birth or past 62.9.
 * Returns the vertices made, six indices to every four. */
static uint32_t nw_batch_particles(const NwPacket *p, const NwCmd *c, NwBatchVertex *out, uint16_t *idx, uint32_t base,
                                   NwBatchSpan *over)
{
    static const uint16_t quad[6] = { 0, 1, 2, 1, 2, 3 };
    static const int corner[4] = { 0, 2, 1, 3 };
    const NwPtlList *list = &p->ptllists[c->ptllist];
    const NwTexLevel *level = &p->mtls[c->mtl].tex->tex.levels[0];
    NwVec4 row[4], span[2];
    int16_t tex[4][2];
    uint32_t n = 0;
    memcpy(row, c->local, sizeof(row));
    nw_batch_faceon(&p->views[c->view], 1.0f, 1.0f, span);
    for (int k = 0; k < 4; k++) {
        float u = (float)(list->uv[corner[k]][0] & 0x3FFF) / (16.0f * (float)level->width);
        float v = (float)(list->uv[corner[k]][1] & 0x3FFF) / (16.0f * (float)level->height);
        tex[k][0] = (int16_t)SDL_min(u * 4096.0f + 0.5f, 32767.0f);
        tex[k][1] = (int16_t)SDL_min(v * 4096.0f + 0.5f, 32767.0f);
    }
    for (uint32_t i = 0; i < c->count; i++) {
        const NwPtl *ptl = &p->ptls[c->first + i];
        float t = list->head[3] - ptl->birth, age = ptl->rate * t;
        if (!(t >= 0.0f) || !(age <= 62.9f)) {
            continue;
        }
        int at = (int)age & 63, next = SDL_min(at + 1, 63);
        const uint32_t *tri = list->tri[at];
        if (!(tri[3] & 0xFF)) { /* no alpha: it adds nothing */
            continue;
        }
        float f = age - (float)(int)age, a[6], b[6];
        memcpy(a, tri, sizeof(a));
        memcpy(b, list->tri[next], sizeof(b));
        for (int k = 0; k < 6; k++) {
            a[k] += (b[k] - a[k]) * f;
        }
        NwVec4 pos = row[0] * (ptl->pos[0] + ptl->mom[0] * t) +
                     row[1] * (ptl->pos[1] + ptl->mom[1] * t + list->head[1] * t * t) +
                     row[2] * (ptl->pos[2] + ptl->mom[2] * t) + row[3];
        for (int k = 0; k < 4; k++) {
            float x = k & 1 ? a[4] : a[0], y = k & 1 ? a[5] : a[1];
            if (k >= 2) {
                x += a[2];
                y += a[3];
            }
            NwBatchVertex *v = &out[n + (uint32_t)k];
            const uint8_t col[4] = { (uint8_t)tri[0], (uint8_t)tri[1], (uint8_t)tri[2], (uint8_t)tri[3] };
            nw_batch_store(v, pos + span[0] * x + span[1] * y, tex[k], col, over);
        }
        for (int k = 0; k < 6; k++) {
            *idx++ = (uint16_t)(base + n + quad[k]);
        }
        n += 4;
    }
    return n;
}

static void nw_batch_sizes(const NwCmd *c, uint32_t *nverts, uint32_t *nidx)
{
    if (c->op == NW_CMD_PARTICLES) {
        *nverts = c->count * 4;
        *nidx = c->count * 6;
        return;
    }
    *nverts = c->op == NW_CMD_DRAW ? c->mesh->mesh.nverts : c->sprites->sprites.count * 4;
    *nidx = c->op == NW_CMD_DRAW ? c->mesh->mesh.ntris * 3 : c->sprites->sprites.count * 6;
}

/* Where batch b goes: this packet's buffer, mapped, or until it is put in a segment the processor's own memory. */
static struct {
    NwBatchVertex *verts;
    uint16_t *idx;
} nw_bt_to[2];

static void nw_batch_fill(const void *packet, uint32_t b)
{
    const NwPacket *p = packet;
    NwBatch *t = &nw_bt.batch[b];
    NwBatchVertex *verts = nw_bt_to[t->keep].verts + t->fv;
    uint16_t *idx = nw_bt_to[t->keep].idx + t->fi;
    uint32_t v = 0, n = 0;
    NwBatchSpan span = nw_batch_empty;
    for (uint32_t i = t->first; i < t->end; i++) {
        const NwCmd *c = &p->cmds[i];
        if (nw_bt.of[i] == b) {
            uint32_t nv, ni;
            nw_batch_sizes(c, &nv, &ni);
            if (c->op == NW_CMD_PARTICLES) {
                nv = nw_batch_particles(p, c, verts + v, idx + n, v, &span);
                ni = nv / 4 * 6;
            } else if (c->op == NW_CMD_DRAW) {
                nw_batch_mesh(p, c, nw_bt.lit[i], verts + v, idx + n, v, &span);
            } else {
                nw_batch_sprites(p, c, verts + v, idx + n, v, &span);
            }
            v += nv;
            n += ni;
        }
    }
    t->nverts = v;
    t->nidx = n;
    nw_batch_span_end(&span, t->box, &t->alpha_min);
}

/* Memory of the processor's for the batches that go into segments. */
static bool nw_batch_room(uint32_t nverts, uint32_t nidx)
{
    if (nverts > nw_bt.vcap) {
        NwBatchVertex *v = SDL_realloc(nw_bt.verts, (size_t)nverts * 3 / 2 * sizeof(*v));
        if (!v) {
            return false;
        }
        nw_bt.verts = v;
        nw_bt.vcap = nverts * 3 / 2;
    }
    if (nidx > nw_bt.icap) {
        uint16_t *x = SDL_realloc(nw_bt.idx, (size_t)nidx * 3 / 2 * sizeof(*x));
        if (!x) {
            return false;
        }
        nw_bt.idx = x;
        nw_bt.icap = nidx * 3 / 2;
    }
    return true;
}

static void nw_batch_attribs(void)
{
    const GLsizei stride = sizeof(NwBatchVertex);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, (const void *)offsetof(NwBatchVertex, pos));
    glVertexAttribPointer(1, 2, GL_SHORT, GL_FALSE, stride, (const void *)offsetof(NwBatchVertex, tex));
    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_FALSE, stride, (const void *)offsetof(NwBatchVertex, col));
}

static void nw_batch_names(GLuint *vao, GLuint *vbo, GLuint *ibo, GLuint attribs)
{
    glGenVertexArrays(1, vao);
    glBindVertexArray(*vao);
    glGenBuffers(1, vbo);
    glGenBuffers(1, ibo);
    glBindBuffer(GL_ARRAY_BUFFER, *vbo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, *ibo);
    for (GLuint i = 0; i < attribs; i++) {
        glEnableVertexAttribArray(i);
    }
}

/* Into a part that no draw has read yet, so that nothing has to be waited for. */
static bool nw_seg_put(GLenum target, size_t at, const void *data, size_t size)
{
    void *to = glMapBufferRange(target, (GLintptr)at, (GLsizeiptr)size,
                                GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_RANGE_BIT | GL_MAP_UNSYNCHRONIZED_BIT);
    if (!to) {
        return false;
    }
    memcpy(to, data, size);
    return glUnmapBuffer(target);
}

/* Empty again, in new memory while the GPU may still read the old. */
static void nw_seg_empty(NwSeg *s, size_t vsize, uint32_t idx)
{
    bool made = s->vao;
    if (!made) {
        nw_batch_names(&s->vao, &s->vbo, &s->ibo, vsize ? 3 : 2);
    }
    glBindVertexArray(s->vao);
    if (vsize) {
        glBindBuffer(GL_ARRAY_BUFFER, s->vbo);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)vsize, NULL, GL_STATIC_DRAW);
    }
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)idx * 2, NULL, GL_STATIC_DRAW);
    s->nverts = s->nidx = 0;
    s->turn++;
}

/* Room for a batch; -1: all is in use. */
static int nw_seg_room(uint32_t nverts, uint32_t nidx)
{
    if (nverts > NW_SEG_VERTS || nidx > NW_SEG_IDX) {
        return -1;
    }
    NwSeg *s = &nw_bt.seg[nw_bt.at];
    if (s->vao && s->nverts + nverts <= NW_SEG_VERTS && s->nidx + nidx <= NW_SEG_IDX) {
        return nw_bt.at;
    }
    int next = s->vao ? (nw_bt.at + 1) % NW_SEGS : nw_bt.at;
    for (uint32_t i = 0; i < NW_BATCH_KEPT; i++) {
        if (nw_bt.kept[i].key && nw_bt.kept[i].seg == next && nw_bt.kept[i].seen + 1 >= nw_bt.run) {
            return -1;
        }
    }
    for (uint32_t i = 0; i < NW_BATCH_KEPT; i++) {
        if (nw_bt.kept[i].key && nw_bt.kept[i].seg == next) {
            nw_bt.kept[i] = (NwKept){ 0 };
        }
    }
    nw_seg_empty(&nw_bt.seg[next], NW_SEG_VERTS * sizeof(NwBatchVertex), NW_SEG_IDX);
    nw_batch_attribs();
    return nw_bt.at = next;
}

/* Its place in a segment, taken now. */
static bool nw_seg_take(NwKept *k, const NwBatch *b)
{
    int at = nw_seg_room(b->nverts, b->nidx);
    if (at < 0) {
        return false;
    }
    NwSeg *s = &nw_bt.seg[at];
    k->seg = at;
    k->vat = s->nverts;
    k->iat = s->nidx;
    s->nverts += b->nverts;
    s->nidx += b->nidx + (b->nidx & 1);
    return true;
}

static bool nw_seg_fill(const NwBatch *b)
{
    glBindVertexArray(b->vao);
    for (int i = 0; i < NW_SEGS; i++) {
        if (nw_bt.seg[i].vao == b->vao) {
            glBindBuffer(GL_ARRAY_BUFFER, nw_bt.seg[i].vbo);
        }
    }
    return nw_seg_put(GL_ARRAY_BUFFER, b->vat * sizeof(NwBatchVertex), nw_bt.verts + b->fv, b->nverts * sizeof(NwBatchVertex)) &&
           nw_seg_put(GL_ELEMENT_ARRAY_BUFFER, (size_t)b->iat * 2, nw_bt.idx + b->fi, (size_t)b->nidx * 2);
}

/* The slot of a key, made when new; NULL: every one is in use. */
static NwKept *nw_batch_kept(uint64_t key, bool *again)
{
    NwKept *oldest = NULL;
    for (uint32_t i = 0; i < NW_BATCH_KEPT; i++) {
        NwKept *k = &nw_bt.kept[i];
        if (k->key == key) {
            *again = true;
            k->seen = nw_bt.run;
            return k;
        }
        if (!oldest || k->seen < oldest->seen) {
            oldest = k;
        }
    }
    *again = false;
    if (oldest->seen == nw_bt.run) {
        return NULL;
    }
    *oldest = (NwKept){ .key = key, .seen = nw_bt.run, .seg = -1 };
    return oldest;
}

bool nw_batch_mesh_put(NwGpuMesh *mesh)
{
    const NwVifMesh *m = &mesh->mesh;
    NwSeg *s = &nw_bt.meshes;
    if (nw_batches_off == 1 || m->nverts > NW_MESH_VERTS / 8 || m->ntris * 3 > NW_SEG_IDX / 8 || !m->ntris) {
        return false;
    }
    if (!s->vao || mesh->arena != s->turn) {
        if (!s->vao || s->nverts + m->nverts > NW_MESH_VERTS || s->nidx + m->ntris * 3 > NW_SEG_IDX) {
            nw_seg_empty(s, NW_MESH_VERTS * sizeof(NwVifVertex), NW_SEG_IDX);
            nw_vu_attribs();
        }
        uint32_t n = m->ntris * 3;
        uint16_t *idx = SDL_malloc((size_t)n * 2);
        for (uint32_t i = 0; idx && i < n; i++) {
            idx[i] = (uint16_t)m->tris[i];
        }
        glBindVertexArray(s->vao);
        glBindBuffer(GL_ARRAY_BUFFER, s->vbo);
        bool put = idx && nw_seg_put(GL_ARRAY_BUFFER, s->nverts * sizeof(NwVifVertex), m->verts, m->nverts * sizeof(NwVifVertex)) &&
                   nw_seg_put(GL_ELEMENT_ARRAY_BUFFER, (size_t)s->nidx * 2, idx, (size_t)n * 2);
        SDL_free(idx);
        if (!put) {
            return false;
        }
        NwBatchSpan span = nw_batch_empty;
        for (uint32_t i = 0; i < m->nverts; i++) {
            const NwVifVertex *v = &m->verts[i];
            NwVec4 at = { v->pos[0], v->pos[1], v->pos[2], 0.0f };
            span.lo = at < span.lo ? at : span.lo;
            span.hi = at > span.hi ? at : span.hi;
            span.alpha = SDL_min(span.alpha, v->col[3]);
        }
        nw_batch_span_end(&span, mesh->box, &mesh->alpha_min);
        mesh->arena = s->turn;
        mesh->vat = s->nverts;
        mesh->iat = s->nidx;
        s->nverts += m->nverts;
        s->nidx += n + (n & 1);
    }
    return true;
}

bool nw_batch_mesh_draw(NwGpuMesh *mesh)
{
    const NwVifMesh *m = &mesh->mesh;
    if (!nw_batch_mesh_put(mesh)) {
        return false;
    }
    glBindVertexArray(nw_bt.meshes.vao);
    glDrawRangeElementsBaseVertex(GL_TRIANGLES, 0, m->nverts - 1, (GLsizei)(m->ntris * 3), GL_UNSIGNED_SHORT,
                                  (const void *)((uintptr_t)mesh->iat * 2), (GLint)mesh->vat);
    return true;
}

void nw_batch_skin_bind(unsigned int pose_vbo)
{
    NwSeg *s = &nw_bt.skins;
    if (!s->vao) {
        nw_seg_empty(s, 0, NW_SKIN_IDX);
        glBindBuffer(GL_ARRAY_BUFFER, pose_vbo);
        nw_vu21_skin_attribs(0);
    }
    glBindVertexArray(s->vao);
}

bool nw_batch_skin_draw(NwGpuSkin *skin, uint32_t base)
{
    const NwVifSkin *k = &skin->skin;
    NwSeg *s = &nw_bt.skins;
    uint32_t n = k->ntris * 3;
    if (k->nverts > 65536 || n > NW_SKIN_IDX / 8 || !n) {
        return false;
    }
    if (skin->arena != s->turn) {
        if (s->nidx + n > NW_SKIN_IDX) {
            nw_seg_empty(s, 0, NW_SKIN_IDX);
        }
        uint16_t *idx = SDL_malloc((size_t)n * 2);
        for (uint32_t i = 0; idx && i < n; i++) {
            idx[i] = (uint16_t)k->tris[i];
        }
        bool put = idx && nw_seg_put(GL_ELEMENT_ARRAY_BUFFER, (size_t)s->nidx * 2, idx, (size_t)n * 2);
        SDL_free(idx);
        if (!put) {
            return false;
        }
        skin->arena = s->turn;
        skin->iat = s->nidx;
        s->nidx += n + (n & 1);
    }
    glDrawRangeElementsBaseVertex(GL_TRIANGLES, 0, k->nverts - 1, (GLsizei)n, GL_UNSIGNED_SHORT,
                                  (const void *)((uintptr_t)skin->iat * 2), (GLint)base);
    return true;
}

/* Draws nothing here and changes no state that a batch reads. */
static bool nw_batch_through(const NwCmd *c)
{
    return c->op == NW_CMD_PARTICLES || c->op == NW_CMD_VOLUMES || c->op == NW_CMD_WAVES;
}

void nw_batches_build(const NwPacket *p)
{
    nw_bt.run++;
    nw_bt.nbatch = nw_bt.draws = nw_bt.worked = nw_bt.ncmds = 0;
    if (nw_batches_off < 0) {
        const char *e = SDL_getenv("NW_SEM_LOTES");
        nw_batches_off = e ? SDL_atoi(e) : 0;
    }
    if (nw_batches_off == 1) {
        return;
    }
    nw_batch_find_apart(p);
    if (p->ncmds > nw_bt.ofcap) {
        uint32_t *of = SDL_realloc(nw_bt.of, p->cmdcap * sizeof(*of));
        if (!of) {
            return;
        }
        nw_bt.of = of;
        uint8_t *lit = SDL_realloc(nw_bt.lit, p->cmdcap);
        if (!lit) {
            return;
        }
        nw_bt.lit = lit;
        nw_bt.ofcap = p->cmdcap;
    }
    if (p->ncmds > nw_bt.batchcap) {
        NwBatch *batch = SDL_realloc(nw_bt.batch, p->cmdcap * sizeof(*batch));
        if (!batch) {
            return;
        }
        nw_bt.batch = batch;
        nw_bt.batchcap = p->cmdcap;
    }
    NwBatch *b = NULL;
    for (uint32_t i = 0; i < p->ncmds; i++) {
        const NwCmd *c = &p->cmds[i];
        nw_bt.of[i] = NW_BATCH_NONE;
        if (!nw_batch_fits(p, c)) {
            b = nw_batch_through(c) ? b : NULL;
            continue;
        }
        uint32_t nv, ni;
        nw_batch_sizes(c, &nv, &ni);
        if (!b || b->nverts + nv > NW_BATCH_VERTS || !nw_batch_same(p, &p->cmds[b->first], c)) {
            b = &nw_bt.batch[nw_bt.nbatch++];
            *b = (NwBatch){ .key = 1, .first = i };
        }
        b->end = i + 1;
        b->nverts += nv;
        b->nidx += ni;
        nw_bt.of[i] = nw_bt.nbatch - 1;
        nw_bt.draws++;
        if (c->op == NW_CMD_PARTICLES) {
            b->key = 0; /* never the same twice */
            continue;
        }
        b->key = nw_batch_mix(b->key, c->op == NW_CMD_DRAW ? &c->mesh->serial : &c->sprites->serial, 8);
        b->key = nw_batch_mix(b->key, c->local, sizeof(c->local));
        nw_bt.lit[i] = c->op == NW_CMD_DRAW && c->light != NW_LIGHT_NONE && nw_batch_program(c) == NW_VU_TRIC;
        if (nw_bt.lit[i]) {
            const NwLights *l = &p->lights[c->light];
            b->key = nw_batch_mix(b->key, l, offsetof(NwLights, ambient) + 2 * sizeof(float)); /* by eights */
            b->key = nw_batch_mix(b->key, &l->ambient[1], 2 * sizeof(float));
            b->key = nw_batch_mix(b->key, c->mtl != NW_MTL_NONE ? p->mtls[c->mtl].diffuse : nw_batch_black, 4 * sizeof(float));
        }
        if (c->op == NW_CMD_SPRITES) {
            b->key = nw_batch_mix(b->key, p->views[c->view].faceon, sizeof(p->views[c->view].faceon));
            b->key = nw_batch_mix(b->key, p->views[c->view].vs, c->sprites->sprites.facey ? 0 : sizeof(p->views[0].vs));
        }
    }
    nw_bt.ncmds = p->ncmds;

    uint32_t vat[2] = { 0 }, iat[2] = { 0 }; /* by keep */
    for (uint32_t i = 0; i < nw_bt.nbatch; i++) {
        bool again = false;
        b = &nw_bt.batch[i];
        NwKept *k = b->key ? nw_batch_kept(b->key, &again) : NULL;
        bool made = again && k->seg >= 0;
        b->keep = again && !made && nw_seg_take(k, b);
        if (made || b->keep) {
            b->vao = nw_bt.seg[k->seg].vao;
            b->vat = k->vat;
            b->iat = k->iat;
        }
        if (made) {
            memcpy(b->box, k->box, sizeof(b->box));
            b->alpha_min = k->alpha_min;
            continue;
        }
        b->slot = k;
        b->fv = vat[b->keep];
        b->fi = iat[b->keep];
        vat[b->keep] += b->nverts;
        iat[b->keep] += b->nidx;
    }
    for (uint32_t i = 0; i < NW_BATCH_KEPT; i++) {
        if (nw_bt.kept[i].key && nw_bt.kept[i].seen + NW_BATCH_IDLE < nw_bt.run) {
            nw_bt.kept[i] = (NwKept){ 0 };
        }
    }
    bool keeps = !vat[1] || nw_batch_room(vat[1], iat[1]);
    nw_bt_to[1].verts = nw_bt.verts;
    nw_bt_to[1].idx = nw_bt.idx;
    nw_bt_to[0].verts = NULL;
    nw_bt_to[0].idx = NULL;
    if (vat[0]) {
        const GLbitfield how = GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT;
        if (!nw_bt.vao) {
            nw_batch_names(&nw_bt.vao, &nw_bt.vbo, &nw_bt.ibo, 3);
            nw_batch_attribs();
        }
        glBindVertexArray(nw_bt.vao);
        glBindBuffer(GL_ARRAY_BUFFER, nw_bt.vbo);
        GLsizeiptr vsize = (GLsizeiptr)vat[0] * (GLsizeiptr)sizeof(NwBatchVertex), isize = (GLsizeiptr)iat[0] * 2;
        glBufferData(GL_ARRAY_BUFFER, vsize, NULL, GL_STREAM_DRAW);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, isize, NULL, GL_STREAM_DRAW);
        nw_bt_to[0].verts = glMapBufferRange(GL_ARRAY_BUFFER, 0, vsize, how);
        nw_bt_to[0].idx = glMapBufferRange(GL_ELEMENT_ARRAY_BUFFER, 0, isize, how);
    }
    for (uint32_t i = 0; i < nw_bt.nbatch; i++) {
        b = &nw_bt.batch[i];
        if (b->vao && !b->keep) {
            continue;
        }
        nw_bt.worked += b->nverts;
        if (b->keep ? keeps : nw_bt_to[0].verts && nw_bt_to[0].idx) {
            nw_share_add(nw_batch_fill, p, i);
        } else {
            b->nidx = 0;
        }
    }
    nw_share_run();
    if (vat[0]) {
        glBindVertexArray(nw_bt.vao);
        glBindBuffer(GL_ARRAY_BUFFER, nw_bt.vbo);
        glUnmapBuffer(GL_ARRAY_BUFFER);
        glUnmapBuffer(GL_ELEMENT_ARRAY_BUFFER);
    }
    for (uint32_t i = 0; i < nw_bt.nbatch; i++) {
        b = &nw_bt.batch[i];
        if (!b->vao) {
            b->vao = nw_bt.vao;
            b->vat = b->fv;
            b->iat = b->fi;
        } else if (b->keep && (!keeps || !nw_seg_fill(b))) {
            memset(nw_bt.kept, 0, sizeof(nw_bt.kept)); /* out of memory: all of them anew */
        } else if (b->keep) {
            memcpy(b->slot->box, b->box, sizeof(b->box));
            b->slot->alpha_min = b->alpha_min;
        }
    }
}

void nw_batch_draw(const NwBatch *b)
{
    glBindVertexArray(b->vao);
    glDrawRangeElementsBaseVertex(GL_TRIANGLES, 0, b->nverts - 1, (GLsizei)b->nidx, GL_UNSIGNED_SHORT,
                                  (const void *)((uintptr_t)b->iat * 2), (GLint)b->vat);
}
