#include "gfx/batch21.h"

#include <math.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "gfx/gl.h"
#include "data/image_tables.h"
#include "gfx/vu.h"

#define NW_BATCH_VERTS 65535 /* 16-bit indices */
#define NW_BATCH_KEPT 256
#define NW_BATCH_IDLE 90 /* packets a kept batch outlives its last use by */
#define NW_BATCH_NONE UINT32_MAX

typedef struct NwBatchVertex {
    float pos[3];
    int16_t tex[2];
    uint8_t col[4];
} NwBatchVertex;

typedef float NwVec4 __attribute__((ext_vector_type(4), aligned(4)));

typedef struct NwKept {
    uint64_t key;
    uint64_t seen;
    GLuint vao, vbo, ibo; /* vao 0: seen once, not made yet */
} NwKept;

static struct {
    NwBatch *batch;
    uint32_t nbatch, batchcap;
    uint32_t *of; /* per command */
    uint32_t ofcap, ncmds;
    NwBatchVertex *verts;
    uint16_t *idx;
    uint32_t vcap, icap;
    GLuint vao, vbo, ibo;
    NwKept kept[NW_BATCH_KEPT];
    uint64_t run;
    uint32_t draws, worked;
} nw_bt;

void nw_batches_reset(void)
{
    nw_bt.vao = nw_bt.vbo = nw_bt.ibo = 0;
    memset(nw_bt.kept, 0, sizeof(nw_bt.kept));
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
        const NwVuProg *mpg = c->mpg;
        if (!c->mesh || !c->mesh->vao || !c->mesh->mesh.ntris || c->mesh->mesh.nverts > NW_BATCH_VERTS ||
            nw_vu_program(mpg ? mpg->name : NULL) != NW_VU_TRICU) {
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

static inline void nw_batch_put(NwBatchVertex *v, NwVec4 at)
{
    v->pos[0] = at.x;
    v->pos[1] = at.y;
    v->pos[2] = at.z;
}

static uint32_t nw_batch_mesh(const NwCmd *c, NwBatchVertex *out, uint16_t *idx, uint32_t base)
{
    const NwVifMesh *m = &c->mesh->mesh;
    NwVec4 row[4];
    memcpy(row, c->local, sizeof(row));
    for (uint32_t i = 0; i < m->nverts; i++) {
        const NwVifVertex *v = &m->verts[i];
        nw_batch_put(&out[i], row[0] * v->pos[0] + row[1] * v->pos[1] + row[2] * v->pos[2] + row[3]);
        memcpy(out[i].tex, v->tex, sizeof(out[i].tex));
        memcpy(out[i].col, v->col, sizeof(out[i].col));
    }
    uint32_t n = m->ntris * 3;
    for (uint32_t i = 0; i < n; i++) {
        idx[i] = (uint16_t)(m->tris[i] + base);
    }
    return m->nverts;
}

static uint32_t nw_batch_sprites(const NwPacket *p, const NwCmd *c, NwBatchVertex *out, uint16_t *idx, uint32_t base)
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
            nw_batch_put(v, at + x1 * (x * sp->size[0]) + y1 * (y * sp->size[1]));
            v->tex[0] = (int16_t)((k & 1) * 4096);
            v->tex[1] = (int16_t)((k >> 1) * 4096);
            memcpy(v->col, sp->col, 4);
        }
        for (int k = 0; k < 6; k++) {
            idx[i * 6 + (uint32_t)k] = (uint16_t)(base + i * 4 + quad[k]);
        }
    }
    return s->count * 4;
}

/* ptl.vsm: the age in 64ths picks the corners' offsets (GS units) and the colour; dead before birth or past 62.9.
 * Returns the vertices made, six indices to every four. */
static uint32_t nw_batch_particles(const NwPacket *p, const NwCmd *c, NwBatchVertex *out, uint16_t *idx, uint32_t base)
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
            nw_batch_put(v, pos + span[0] * x + span[1] * y);
            memcpy(v->tex, tex[k], sizeof(v->tex));
            for (int j = 0; j < 4; j++) {
                v->col[j] = (uint8_t)tri[j];
            }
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

static bool nw_batch_fill(const NwPacket *p, uint32_t b, uint32_t vat, uint32_t iat)
{
    NwBatch *t = &nw_bt.batch[b];
    if (vat + t->nverts > nw_bt.vcap) {
        uint32_t cap = (vat + t->nverts) * 3 / 2;
        NwBatchVertex *v = SDL_realloc(nw_bt.verts, (size_t)cap * sizeof(*v));
        if (!v) {
            return false;
        }
        nw_bt.verts = v;
        nw_bt.vcap = cap;
    }
    if (iat + t->nidx > nw_bt.icap) {
        uint32_t cap = (iat + t->nidx) * 3 / 2;
        uint16_t *x = SDL_realloc(nw_bt.idx, (size_t)cap * sizeof(*x));
        if (!x) {
            return false;
        }
        nw_bt.idx = x;
        nw_bt.icap = cap;
    }
    uint32_t v = 0, n = 0;
    for (uint32_t i = t->first; i < t->end; i++) {
        const NwCmd *c = &p->cmds[i];
        if (nw_bt.of[i] == b) {
            uint32_t nv, ni;
            nw_batch_sizes(c, &nv, &ni);
            if (c->op == NW_CMD_PARTICLES) {
                nv = nw_batch_particles(p, c, nw_bt.verts + vat + v, nw_bt.idx + iat + n, v);
                ni = nv / 4 * 6;
            } else if (c->op == NW_CMD_DRAW) {
                nw_batch_mesh(c, nw_bt.verts + vat + v, nw_bt.idx + iat + n, v);
            } else {
                nw_batch_sprites(p, c, nw_bt.verts + vat + v, nw_bt.idx + iat + n, v);
            }
            v += nv;
            n += ni;
        }
    }
    t->nverts = v;
    t->nidx = n;
    nw_bt.worked += v;
    return true;
}

static void nw_batch_attribs(size_t offset)
{
    const GLsizei stride = sizeof(NwBatchVertex);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, (const void *)(offset + offsetof(NwBatchVertex, pos)));
    glVertexAttribPointer(1, 2, GL_SHORT, GL_FALSE, stride, (const void *)(offset + offsetof(NwBatchVertex, tex)));
    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_FALSE, stride,
                          (const void *)(offset + offsetof(NwBatchVertex, col)));
}

static void nw_batch_names(GLuint *vao, GLuint *vbo, GLuint *ibo)
{
    glGenVertexArrays(1, vao);
    glBindVertexArray(*vao);
    glGenBuffers(1, vbo);
    glGenBuffers(1, ibo);
    glBindBuffer(GL_ARRAY_BUFFER, *vbo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, *ibo);
    for (GLuint i = 0; i < 3; i++) {
        glEnableVertexAttribArray(i);
    }
}

static void nw_batch_upload(uint32_t vat, uint32_t nverts, uint32_t iat, uint32_t nidx, GLenum usage)
{
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)nverts * (GLsizeiptr)sizeof(NwBatchVertex), nw_bt.verts + vat, usage);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)nidx * 2, nw_bt.idx + iat, usage);
}

static void nw_batch_drop(NwKept *k)
{
    if (k->vao) {
        glDeleteVertexArrays(1, &k->vao);
        glDeleteBuffers(1, &k->vbo);
        glDeleteBuffers(1, &k->ibo);
    }
    *k = (NwKept){ 0 };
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
    nw_batch_drop(oldest);
    oldest->key = key;
    oldest->seen = nw_bt.run;
    return oldest;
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
    static int off = -1;
    if (off < 0) {
        off = SDL_getenv("NW_SEM_LOTES") != NULL; /* to compare */
    }
    if (off) {
        return;
    }
    if (p->ncmds > nw_bt.ofcap) {
        uint32_t *of = SDL_realloc(nw_bt.of, p->cmdcap * sizeof(*of));
        if (!of) {
            return;
        }
        nw_bt.of = of;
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
        if (c->op == NW_CMD_SPRITES) {
            b->key = nw_batch_mix(b->key, p->views[c->view].faceon, sizeof(p->views[c->view].faceon));
            b->key = nw_batch_mix(b->key, p->views[c->view].vs, c->sprites->sprites.facey ? 0 : sizeof(p->views[0].vs));
        }
    }
    nw_bt.ncmds = p->ncmds;

    uint32_t vat = 0, iat = 0;
    for (uint32_t i = 0; i < nw_bt.nbatch; i++) {
        bool again = false;
        b = &nw_bt.batch[i];
        NwKept *k = b->key ? nw_batch_kept(b->key, &again) : NULL;
        if (again && !k->vao && nw_batch_fill(p, i, vat, iat)) {
            nw_batch_names(&k->vao, &k->vbo, &k->ibo);
            nw_batch_upload(vat, b->nverts, iat, b->nidx, GL_STATIC_DRAW);
            nw_batch_attribs(0);
        }
        if (again && k->vao) {
            b->vao = k->vao;
        } else if (nw_batch_fill(p, i, vat, iat)) {
            b->vat = vat;
            b->iat = iat;
            vat += b->nverts;
            iat += b->nidx;
        } else {
            b->nidx = 0;
        }
    }
    for (uint32_t i = 0; i < NW_BATCH_KEPT; i++) {
        if (nw_bt.kept[i].key && nw_bt.kept[i].seen + NW_BATCH_IDLE < nw_bt.run) {
            nw_batch_drop(&nw_bt.kept[i]);
        }
    }
    if (iat) {
        if (!nw_bt.vao) {
            nw_batch_names(&nw_bt.vao, &nw_bt.vbo, &nw_bt.ibo);
        }
        glBindVertexArray(nw_bt.vao);
        glBindBuffer(GL_ARRAY_BUFFER, nw_bt.vbo);
        nw_batch_upload(0, vat, 0, iat, GL_STREAM_DRAW);
    }
}

const void *nw_batch_bind(const NwBatch *b)
{
    if (b->vao) {
        glBindVertexArray(b->vao);
        return NULL;
    }
    glBindVertexArray(nw_bt.vao);
    glBindBuffer(GL_ARRAY_BUFFER, nw_bt.vbo);
    nw_batch_attribs((size_t)b->vat * sizeof(NwBatchVertex));
    return (const void *)(uintptr_t)((size_t)b->iat * 2);
}
