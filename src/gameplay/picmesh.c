#include "gameplay/picmesh.h"

#include <string.h>

#include <SDL3/SDL.h>

#include "gfx/gem.h"
#include "gfx/packet.h"
#include "gfx/rndr.h"
#include "gfx/tex.h"
#include "nu3d/nuanim.h"
#include "nu3d/nugobj.h"
#include "nu3d/nuhgobj.h"
#include "nu3d/numtl.h"
#include "nu3d/nutexanm.h"
#include "nu_port.h"
#include "nucore/nucoretypes.h"
#include "numath/numtx.h"

/* Declared by no header. */
void NuHGobjEval(struct NUHGOBJ_s *hobj, int njanims, struct NUJOINTANIM_s *janim, struct numtx_s *mtx_array);
void NuMtxMulVU0(struct numtx_s *dst, struct numtx_s *a, struct numtx_s *b);

static bool nw_pic_grow(void **p, uint32_t *cap, uint32_t need, size_t each)
{
    if (need <= *cap) {
        return true;
    }
    uint32_t n = *cap ? *cap : 256;
    while (n < need) {
        n *= 2;
    }
    void *grown = SDL_realloc(*p, (size_t)n * each);
    if (!grown) {
        return false;
    }
    *p = grown;
    *cap = n;
    return true;
}

void nw_pic_free(NwPicMesh *m)
{
    for (uint32_t i = 0; i < m->m.nsurf; i++) {
        SDL_free(m->m.surf[i].rgba);
    }
    SDL_free(m->m.v);
    SDL_free(m->m.tri);
    SDL_free(m->m.surf);
    SDL_free(m->mtl);
    memset(m, 0, sizeof(*m));
}

static int nw_pic_tid(const struct NUHGOBJ_s *o, const struct numtl_s *mtl, bool water)
{
    for (int i = 0; water && i < o->numtexanims; i++) {
        const struct nutexanim_s *a = &o->texanims[i];
        if (a->mtl == mtl && a->numtids > 0) {
            return a->tids[a->numtids - 1];
        }
    }
    return mtl->tid;
}

int nw_pic_surface(NwPicMesh *m, const struct NUHGOBJ_s *o, const struct numtl_s *mtl, bool water)
{
    const NwGemInfo gem = nw_gem_find(mtl);
    const bool stone = gem.role == NW_GEM_BODY || gem.role == NW_GEM_METAL;
    const bool plain = gem.kind == NW_GEM_NONE ? mtl->attrib.alpha < 2 : !mtl->attrib.alpha;
    if (gem.role == NW_GEM_HIDE || (!stone && !plain)) {
        return -1;
    }
    for (uint32_t i = 0; i < m->m.nsurf; i++) {
        if (m->mtl[i] == mtl) {
            return (int)i;
        }
    }
    if (!nw_pic_grow((void **)&m->m.surf, &m->scap, m->m.nsurf + 1, sizeof(*m->m.surf)) ||
        !nw_pic_grow((void **)&m->mtl, &m->mcap, m->m.nsurf + 1, sizeof(*m->mtl))) {
        m->failed = true;
        return -1;
    }
    m->mtl[m->m.nsurf] = mtl;
    NwPortraitSurface *s = &m->m.surf[m->m.nsurf];
    memset(s, 0, sizeof(*s));
    s->gem = gem;
    const NwGpuTex *g = mtl->tid ? nw_rndr_texture(nw_pic_tid(o, mtl, water)) : NULL;
    /* 0x80 = 1.0 on a texel */
    float scale = g ? 2.0f : 1.0f;
    s->tint[0] = SDL_min(mtl->diffuse.r * scale, 1.0f);
    s->tint[1] = SDL_min(mtl->diffuse.g * scale, 1.0f);
    s->tint[2] = SDL_min(mtl->diffuse.b * scale, 1.0f);
    s->cutout = mtl->attrib.alpha != 0;
    if (g && g->tex.nlevels) {
        s->w = (int)g->tex.levels[0].width;
        s->h = (int)g->tex.levels[0].height;
        s->rgba = SDL_malloc((size_t)s->w * (size_t)s->h * 4);
        if (!s->rgba) {
            m->failed = true;
            return -1;
        }
        for (int y = 0; y < s->h; y++) {
            nw_tex_rgba(&g->tex, (uint32_t)y, s->rgba + (size_t)y * (size_t)s->w * 4);
        }
    }
    return (int)m->m.nsurf++;
}

static void nw_pic_xform(float out[3], const float v[3], const struct numtx_s *t)
{
    out[0] = v[0] * t->_00 + v[1] * t->_10 + v[2] * t->_20 + t->_30;
    out[1] = v[0] * t->_01 + v[1] * t->_11 + v[2] * t->_21 + t->_31;
    out[2] = v[0] * t->_02 + v[1] * t->_12 + v[2] * t->_22 + t->_32;
}

static bool nw_pic_under(const struct NUHGOBJ_s *o, int j, int root)
{
    for (int n = 0; j >= 0 && n <= o->num_joints; j = o->joints[j].parent_ix, n++) {
        if (j == root) {
            return true;
        }
    }
    return root < 0;
}

static int nw_pic_joint(const struct NUHGOBJ_s *o, const char *name)
{
    for (int j = 0; j < o->num_joints; j++) {
        const char *n = o->joints[j].name;
        const char *bar = n ? SDL_strrchr(n, '|') : NULL;
        if (n && SDL_strcasecmp(bar ? bar + 1 : n, name) == 0) {
            return j;
        }
    }
    return -1;
}

static bool nw_pic_tri(NwPicMesh *m, uint32_t a, uint32_t b, uint32_t c, int surf)
{
    if (!nw_pic_grow((void **)&m->m.tri, &m->tcap, m->m.ntri + 1, sizeof(*m->m.tri))) {
        return false;
    }
    m->m.tri[m->m.ntri][0] = a;
    m->m.tri[m->m.ntri][1] = b;
    m->m.tri[m->m.ntri][2] = c;
    m->m.tri[m->m.ntri][3] = (uint32_t)surf;
    m->m.ntri++;
    return true;
}

void nw_pic_rigid(NwPicMesh *m, const struct NUHGOBJ_s *o, struct nugobj_s *gobj, const struct numtx_s *t, bool water)
{
    for (; gobj; gobj = gobj->next_gobj) {
        for (struct nugeom_s *geom = gobj->geom; geom; geom = geom->next) {
            const NwGpuMesh *mesh = geom->dmastream;
            int surf = mesh ? nw_pic_surface(m, o, geom->mtl, water) : -1;
            if (surf < 0 ||
                !nw_pic_grow((void **)&m->m.v, &m->vcap, m->m.nv + mesh->mesh.nverts, sizeof(*m->m.v))) {
                continue;
            }
            uint32_t base = m->m.nv;
            for (uint32_t i = 0; i < mesh->mesh.nverts; i++) {
                const NwVifVertex *s = &mesh->mesh.verts[i];
                NwPortraitVert *v = &m->m.v[m->m.nv++];
                nw_pic_xform(v->p, s->pos, t);
                v->uv[0] = s->tex[0] / 4096.0f;
                v->uv[1] = s->tex[1] / 4096.0f;
            }
            for (uint32_t k = 0; k < mesh->mesh.ntris; k++) {
                const uint32_t *x = &mesh->mesh.tris[k * 3];
                if (!nw_pic_tri(m, base + x[0], base + x[1], base + x[2], surf)) {
                    m->failed = true;
                    return;
                }
            }
        }
    }
}

static int nw_pic_heaviest(const NwVifSkinVertex *v)
{
    int best = 0;
    for (int k = 1; k < 8; k++) {
        if (v->weight[k] > v->weight[best]) {
            best = k;
        }
    }
    return v->joint[best];
}

static void nw_pic_skin(NwPicMesh *m, const struct NUHGOBJ_s *o, struct nugobj_s *gobj, const struct numtx_s *pal,
                        int root, bool water)
{
    for (; gobj; gobj = gobj->next_gobj) {
        for (struct nugeom_s *geom = gobj->geom; geom; geom = geom->next) {
            const NwGpuSkin *skin = (const NwGpuSkin *)geom->skindma;
            int surf = skin ? nw_pic_surface(m, o, geom->mtl, water) : -1;
            if (surf < 0 ||
                !nw_pic_grow((void **)&m->m.v, &m->vcap, m->m.nv + skin->skin.nverts, sizeof(*m->m.v))) {
                continue;
            }
            const NwVifSkin *s = &skin->skin;
            uint32_t base = m->m.nv;
            for (uint32_t i = 0; i < s->nverts; i++) {
                const NwVifSkinVertex *sv = &s->verts[i];
                NwPortraitVert *v = &m->m.v[m->m.nv++];
                memset(v, 0, sizeof(*v));
                for (int k = 0; k < 8; k++) {
                    float w = sv->weight[k] / 32768.0f, q[3];
                    if (w != 0.0f) {
                        nw_pic_xform(q, sv->pos, &pal[sv->joint[k]]);
                        v->p[0] += w * q[0];
                        v->p[1] += w * q[1];
                        v->p[2] += w * q[2];
                    }
                }
                v->uv[0] = sv->uv[0];
                v->uv[1] = sv->uv[1];
            }
            for (uint32_t k = 0; k < s->ntris; k++) {
                const uint32_t *x = &s->tris[k * 3];
                bool in = true;
                for (int c = 0; c < 3; c++) {
                    in = in && nw_pic_under(o, nw_pic_heaviest(&s->verts[x[c]]), root);
                }
                if (in && !nw_pic_tri(m, base + x[0], base + x[1], base + x[2], surf)) {
                    m->failed = true;
                    return;
                }
            }
        }
    }
}

void nw_pic_collect(NwPicMesh *m, struct NUHGOBJ_s *o, const char *part, bool water)
{
    static struct numtx_s tmtx[256], pal[256];
    int root = part ? nw_pic_joint(o, part) : -1;
    if ((part && root < 0) || o->num_layers < 1) {
        m->failed = true;
        return;
    }
    NuHGobjEval(o, 0, NULL, tmtx);
    for (int j = 0; j < o->num_joints; j++) {
        NuMtxMulVU0(&pal[j], &o->INV_WT[j], &tmtx[j]);
    }
    struct NULAYERDATA_s *l = &o->layers[0];
    for (int set = 0; set < 2; set++) {
        struct nugobj_s **gobjs = set ? l->blend_gobjs : l->gobjs;
        for (int j = 0; gobjs && j < o->num_joints; j++) {
            if (gobjs[j] && nw_pic_under(o, j, root)) {
                nw_pic_rigid(m, o, gobjs[j], &tmtx[j], water);
            }
        }
    }
    if (l->skin_gobj) {
        nw_pic_skin(m, o, l->skin_gobj, pal, root, water);
    }
    if (l->blend_skin_gobj) {
        nw_pic_skin(m, o, l->blend_skin_gobj, pal, root, water);
    }
}
