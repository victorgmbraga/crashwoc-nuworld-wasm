#include "gfx/backend.h"
#ifdef NW_GL21
#include "gfx/batch21.h"
#include "gfx/share21.h"
#endif

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "app.h"
#include "data/image_tables.h"
#include "frontend/debug.h"
#include "gfx/gem.h"
#include "gfx/gl.h"
#include "gfx/interp.h"
#include "gfx/vu.h"
#include "platform/audio.h"
#include "platform/crash.h"
#include "platform/log.h"
#include "platform/paths.h"

#define NW_BE_SURFS 16
#define NW_BE_SILHOUETTES 64
#define NW_BE_SILHOUETTE_SIZES 4

/* A target's pixels from (x0, y0) to before (x1, y1), rows as GL's; none when x0 >= x1. */
typedef struct NwBeArea {
    int x0, y0, x1, y1;
} NwBeArea;

/* A GS surface as a power-of-two texture at scale n, GS row y at rows from n * (th - 1 - y). */
typedef struct NwBeSurf {
    int32_t addr; /* NW_SURF_BACK, NW_SURF_FRONT, a GS address, 0 for the targets the port does not draw */
    int tw, th;   /* GS pixels */
    int n;
    float nx, ny; /* pixels to a GS pixel: n, but for nw_be_whole */
    GLuint tex, depth, fbo;
    GLuint ms_fbo, ms_col, ms_depth; /* MSAA: where the draws go, resolved into tex and depth before a read */
    int ms_w, ms_h, samples;
    bool ms;
    bool dirty;                      /* ms_fbo holds draws tex and depth lack */
} NwBeSurf;

static struct {
    NwBeSurf surf[NW_BE_SURFS];
    uint32_t nsurf;
    NwBeSurf copy;
    NwBeSurf zcopy;
    GLuint zclut;
    NwBeSurf *target;
    bool alpha;            /* the target keeps alpha (not PSMCT24) */
    int width, height;
    int shown_w, shown_h;  /* the back buffer's size */
    uint64_t drawn;
    float drawn_t;
    NwGpuJob *jobs;
    uint32_t jobcap;
    GLuint rect_vao, rect_vbo, rect_ibo;
    GLuint ot_ibo;
    NwVuTexels pool, weights;
    GLuint verts_vao, verts_vbo;
    GLuint ptl_vao, ptl_vbo;
    NwVifVertex *rect_verts;
    uint32_t rect_cap;
    bool wireframe;
    NwRenderOptions opts;
    uint64_t runs;
    const NwBeSurf *copy_of;
    uint64_t copy_run;
    uint32_t held[512];      /* the world's [video] gems draws, in NwPacket.cmds, till the scene behind them is drawn */
    uint32_t nheld;
    bool flushing;
    int scale;
    float nx, ny;
    int samples;
    GLint max_tex;      /* GL_MAX_TEXTURE_SIZE */
    GLint max_samples;  /* GL_MAX_SAMPLES */
    GLuint present_prog, present_vao;
    GLint present_rect, present_level;
    bool checked; /* glGetError after the first packet run */
    GLuint sil_tex[NW_BE_SILHOUETTES][NW_BE_SILHOUETTE_SIZES], sil_fbo[NW_BE_SILHOUETTES][NW_BE_SILHOUETTE_SIZES];
    uint32_t sil_id[NW_BE_SILHOUETTES];
    int sil_level[NW_BE_SILHOUETTES];
    uint32_t nsil;
    NwGpuJob *live;     /* the uploads whose objects are not freed yet, for a new context */
    uint32_t nlive, livecap;
#ifdef NW_GL21
    float (*posebox)[2][3];
    uint32_t *pose;     /* GL 2.1: per command, its skin's first vertex in pose_vbo; UINT32_MAX none */
    uint32_t posecap, posevcap;
    NwVu21SkinVertex *posed;
    GLuint pose_vbo;
    struct NwBeGlass *glass; /* the commands that draw from a surface, in their order */
    uint32_t nglass, glasscap;
    const struct NwBeGlass *through; /* that of the command being drawn */
#endif
} nw_be;

#ifdef NW_GL21
/* Snow and rain: NW_VERTS_SPRITE's points, thousands a frame and most of them out of view. */
typedef struct NwBeFlakeVertex {
    float pos[3];
    uint8_t tex[4]; /* the corner, 1, 1: the size goes in u_sprite */
    uint8_t col[4];
} NwBeFlakeVertex;

typedef struct NwBeFlakes {
    uint32_t cmd, at, n; /* points: in the buffer from at on, n of them once it is filled */
    float lv[16], half[2];
    bool cull;
} NwBeFlakes;

static struct {
    NwBeFlakes *of;
    uint32_t n, cap;
    NwBeFlakeVertex *to;
    GLuint vao, vbo, ibo;
} nw_be_flakes;
#endif

/* Where GS column x, and GS row y from the bottom, start. */
static int nw_be_col(const NwBeSurf *s, int x)
{
    return (int)((float)x * s->nx + 0.5f);
}

static int nw_be_row(const NwBeSurf *s, int y)
{
    return (int)((float)y * s->ny + 0.5f);
}

/* Where the ordering tables' indices go up: the element binding is a vertex array's, and a core context has none to begin
 * with. WebGL has a default one, and keeps a buffer that was bound elsewhere from ever holding indices. */
#ifdef __EMSCRIPTEN__
#define NW_BE_OT_UPLOAD GL_ELEMENT_ARRAY_BUFFER
#else
#define NW_BE_OT_UPLOAD GL_ARRAY_BUFFER
#endif

static const NwVuMaterial nw_be_default = { .state = { .ztst = 2 } };

static void nw_be_resolve(NwBeSurf *s);

bool nw_backend_save(const char *path)
{
    NwBeSurf *back = NULL;
    for (uint32_t i = 0; i < nw_be.nsurf && !back; i++) {
        back = nw_be.surf[i].addr == NW_SURF_BACK ? &nw_be.surf[i] : NULL;
    }
    SDL_Surface *shot = NULL;
    if (!back) {
        SDL_SetError("nothing drawn yet");
    } else if ((shot = SDL_CreateSurface(nw_be_col(back, nw_be.shown_w), nw_be_row(back, nw_be.shown_h), SDL_PIXELFORMAT_RGBX32))) {
        nw_be_resolve(back);
        glFinish(); /* llvmpipe could otherwise read tiles the last draws had not reached */
        glBindFramebuffer(GL_READ_FRAMEBUFFER, back->fbo);
        for (int y = 0; y < shot->h; y++) {
            glReadPixels(0, nw_be_row(back, back->th) - 1 - y, shot->w, 1, GL_RGBA, GL_UNSIGNED_BYTE,
                         (uint8_t *)shot->pixels + (size_t)y * (size_t)shot->pitch);
        }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }
    bool ok = shot && SDL_SavePNG(shot, path);
    SDL_DestroySurface(shot);
    return ok;
}

static void nw_be_screenshot(void *user)
{
    (void)user;
    char *path = nw_debug_file(NW_PATHS_SCREENSHOTS, "png");
    if (path && nw_backend_save(path)) {
        nw_log_info(NW_LOG_GFX, "screenshot: %s", path);
    } else {
        nw_log_warn(NW_LOG_GFX, "screenshot: %s", SDL_GetError());
    }
    SDL_free(path);
}


#ifdef NW_GL21
static const char nw_be_present_vs[] =
    "attribute vec2 a_pos;\n"
    "uniform vec4 u_rect;\n" /* in texture coordinates */
    "varying vec2 v_uv;\n"
    "void main()\n"
    "{\n"
    "    v_uv = mix(u_rect.xy, u_rect.zw, a_pos);\n"
    "    gl_Position = vec4(a_pos * 2.0 - 1.0, 0.0, 1.0);\n"
    "}\n";

static const char nw_be_present_fs[] =
    "uniform sampler2D u_surf;\n"
    "varying vec2 v_uv;\n"
    "void main()\n"
    "{\n"
    "    gl_FragColor = texture2D(u_surf, v_uv);\n" /* one instruction; the window's alpha stays as it was cleared */
    "}\n";
#else
static const char nw_be_present_vs[] =
    "uniform vec4 u_rect;\n"
    "out vec2 v_pos;\n"
    "void main()\n"
    "{\n"
    "    vec2 c = vec2(gl_VertexID & 1, gl_VertexID >> 1);\n"
    "    v_pos = mix(u_rect.xy, u_rect.zw, c);\n"
    "    gl_Position = vec4(c * 2.0 - 1.0, 0.0, 1.0);\n"
    "}\n";

static const char nw_be_present_fs[] =
    "uniform sampler2D u_surf;\n"
    "uniform vec4 u_rect;\n"
    "uniform int u_level;\n"
    "in vec2 v_pos;\n"
    "out vec4 o_col;\n"
    "vec3 texel(ivec2 p)\n"
    "{\n"
    "    return texelFetch(u_surf, clamp(p, ivec2(u_rect.xy), ivec2(u_rect.zw) - 1), u_level).rgb;\n"
    "}\n"
    "void main()\n"
    "{\n"
    "    vec2 p = v_pos - 0.5;\n"
    "    ivec2 i = ivec2(floor(p));\n"
    "    vec2 f = p - vec2(i);\n"
    "    o_col = vec4(mix(mix(texel(i), texel(i + ivec2(1, 0)), f.x),\n"
    "                     mix(texel(i + ivec2(0, 1)), texel(i + ivec2(1, 1)), f.x), f.y), 1.0);\n"
    "}\n";
#endif

static bool nw_be_present_init(void)
{
    static const char *const src[2] = { nw_be_present_vs, nw_be_present_fs };
    static const GLenum type[2] = { GL_VERTEX_SHADER, GL_FRAGMENT_SHADER };
    char log[1024] = "";
    GLint ok = 1;
    GLuint p = nw_be.present_prog = glCreateProgram();
    for (int i = 0; i < 2 && ok; i++) {
        GLuint s = glCreateShader(type[i]);
        glShaderSource(s, 2, (const GLchar *const[]){ nw_gl_glsl(), src[i] }, NULL);
        glCompileShader(s);
        glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            glGetShaderInfoLog(s, sizeof(log), NULL, log);
        }
        glAttachShader(p, s);
        glDeleteShader(s);
    }
    if (ok) {
#ifdef NW_GL21
        glBindAttribLocation(p, 0, "a_pos");
#endif
        glLinkProgram(p);
        glGetProgramiv(p, GL_LINK_STATUS, &ok);
        if (!ok) {
            glGetProgramInfoLog(p, sizeof(log), NULL, log);
        }
    }
    if (!ok) {
        return SDL_SetError("present: %s", log);
    }
    nw_be.present_rect = glGetUniformLocation(p, "u_rect");
    nw_be.present_level = glGetUniformLocation(p, "u_level");
    glUseProgram(p);
    glUniform1i(glGetUniformLocation(p, "u_surf"), 2);
    glGenVertexArrays(1, &nw_be.present_vao);
#ifdef NW_GL21
    static const float corner[8] = { 0, 0, 1, 0, 0, 1, 1, 1 };
    GLuint vbo;
    glUniform1i(glGetUniformLocation(p, "u_surf"), 0);
    glGenBuffers(1, &vbo);
    glBindVertexArray(nw_be.present_vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(corner), corner, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, NULL);
#endif
    return true;
}

static bool nw_be_init(void)
{
#if defined(__EMSCRIPTEN__) || defined(NW_GL21)
    nw_glc_reset();
#endif
#ifdef NW_GL21
    nw_batches_reset();
#endif
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &nw_be.max_tex);
    glGetIntegerv(GL_MAX_SAMPLES, &nw_be.max_samples);
    return nw_vu_init() && nw_be_present_init();
}

bool nw_backend_init(void)
{
    nw_be.opts.scale = 1;
    return nw_be_init();
}

void nw_backend_debug_menu(void)
{
    if (!nw_gl_es()) {
        nw_debug_toggle("Debug", "Wireframe", &nw_be.wireframe);
    }
    nw_debug_action("Debug", "Screenshot", SDL_SCANCODE_F12, nw_be_screenshot, NULL);
}

static void nw_be_ms_free(NwBeSurf *s)
{
    glDeleteFramebuffers(1, &s->ms_fbo);
    glDeleteRenderbuffers(1, &s->ms_col);
    glDeleteRenderbuffers(1, &s->ms_depth);
    s->ms_fbo = s->ms_col = s->ms_depth = 0;
    s->ms_w = s->ms_h = s->samples = 0;
}

static void nw_be_surf_free(NwBeSurf *s)
{
    glDeleteFramebuffers(1, &s->fbo);
    glDeleteTextures(1, &s->tex);
    glDeleteTextures(1, &s->depth);
    nw_be_ms_free(s);
    memset(s, 0, sizeof(*s));
}

static GLuint nw_be_fbo(const NwBeSurf *s)
{
    return s->ms ? s->ms_fbo : s->fbo;
}

/* Same-size blit, as a resolving blit needs; rebinds the target's framebuffer after. */
static void nw_be_resolve(NwBeSurf *s)
{
    if (!s->dirty) {
        return;
    }
    int w = nw_be_col(s, s->tw), h = nw_be_row(s, s->th);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, s->ms_fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, s->fbo);
    glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT,
                      GL_NEAREST);
    s->dirty = false;
    glBindFramebuffer(GL_FRAMEBUFFER, nw_be.target ? nw_be_fbo(nw_be.target) : 0);
}

/* s's multisampled buffers, black, under its own Z or shared's (the back buffer's); leaves them bound. */
static void nw_be_ms(NwBeSurf *s, const NwBeSurf *shared)
{
    int w = nw_be_col(s, s->tw), h = nw_be_row(s, s->th);
    if (!s->ms_fbo) {
        glGenFramebuffers(1, &s->ms_fbo);
        glGenRenderbuffers(1, &s->ms_col);
        glGenRenderbuffers(1, &s->ms_depth);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, s->ms_fbo);
    if (s->ms_w != w || s->ms_h != h || s->samples != nw_be.samples) {
        glBindRenderbuffer(GL_RENDERBUFFER, s->ms_col);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, nw_be.samples, GL_RGBA8, w, h);
        glBindRenderbuffer(GL_RENDERBUFFER, s->ms_depth);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, nw_be.samples, GL_DEPTH24_STENCIL8, w, h);
        glBindRenderbuffer(GL_RENDERBUFFER, 0);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, s->ms_col);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, s->ms_depth);
        s->ms_w = w;
        s->ms_h = h;
        s->samples = nw_be.samples;
        s->dirty = false;
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glDepthMask(GL_TRUE);
        glStencilMask(0xFF);
        nw_vu_dirty();
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    }
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER,
                              shared ? shared->ms_depth : s->ms_depth);
}

void nw_backend_shutdown(void)
{
    for (uint32_t i = 0; i < nw_be.nsurf; i++) {
        nw_be_surf_free(&nw_be.surf[i]);
    }
    nw_be_surf_free(&nw_be.copy);
    nw_be_surf_free(&nw_be.zcopy);
    glDeleteTextures(1, &nw_be.zclut);
    glDeleteVertexArrays(1, &nw_be.rect_vao);
    glDeleteBuffers(1, &nw_be.rect_vbo);
    glDeleteBuffers(1, &nw_be.rect_ibo);
    glDeleteBuffers(1, &nw_be.ot_ibo);
    nw_vu_texels_free(&nw_be.pool);
    nw_vu_texels_free(&nw_be.weights);
    glDeleteVertexArrays(1, &nw_be.verts_vao);
    glDeleteBuffers(1, &nw_be.verts_vbo);
    glDeleteVertexArrays(1, &nw_be.ptl_vao);
    glDeleteBuffers(1, &nw_be.ptl_vbo);
    glDeleteProgram(nw_be.present_prog);
    glDeleteVertexArrays(1, &nw_be.present_vao);
    glDeleteFramebuffers(NW_BE_SILHOUETTES * NW_BE_SILHOUETTE_SIZES, nw_be.sil_fbo[0]);
    glDeleteTextures(NW_BE_SILHOUETTES * NW_BE_SILHOUETTE_SIZES, nw_be.sil_tex[0]);
#ifdef NW_GL21
    glDeleteVertexArrays(1, &nw_be_flakes.vao);
    glDeleteBuffers(1, &nw_be_flakes.vbo);
    glDeleteBuffers(1, &nw_be_flakes.ibo);
    SDL_free(nw_be_flakes.of);
    memset(&nw_be_flakes, 0, sizeof(nw_be_flakes));
#endif
    nw_vu_shutdown();
    SDL_free(nw_be.jobs);
    SDL_free(nw_be.live);
    SDL_free(nw_be.rect_verts);
    memset(&nw_be, 0, sizeof(nw_be));
}

/* Each sprite as a quad of two triangles, s and t from (0, 0) to (1, 1), its size in tex.zw. */
static void nw_be_sprites_upload(NwGpuSprites *s)
{
    uint32_t n = s->sprites.count;
    NwVuSpriteVertex *v = SDL_malloc((size_t)n * 4 * sizeof(*v) + 1);
    uint32_t *idx = SDL_malloc((size_t)n * 6 * sizeof(*idx) + 1);
    if (!v || !idx) {
        SDL_free(v);
        SDL_free(idx);
        return;
    }
    for (uint32_t i = 0; i < n; i++) {
        static const uint32_t quad[6] = { 0, 1, 2, 1, 3, 2 };
        const NwVifSprite *sp = &s->sprites.sprites[i];
        for (int k = 0; k < 4; k++) {
            NwVuSpriteVertex *c = &v[i * 4 + k];
            const float pos[4] = { sp->pos[0], sp->pos[1], sp->pos[2], 0.0f };
            const float tex[4] = { (float)(k & 1), (float)(k >> 1), sp->size[0], sp->size[1] };
            memcpy(c->pos, pos, sizeof(pos));
            memcpy(c->tex, tex, sizeof(tex));
            memcpy(c->col, sp->col, 4);
        }
        for (int k = 0; k < 6; k++) {
            idx[i * 6 + k] = i * 4 + quad[k];
        }
    }
    glGenVertexArrays(1, &s->vao);
    glBindVertexArray(s->vao);
    glGenBuffers(1, &s->vbo);
    glBindBuffer(GL_ARRAY_BUFFER, s->vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)n * 4 * (GLsizeiptr)sizeof(*v), v, GL_STATIC_DRAW);
    glGenBuffers(1, &s->ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s->ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)n * 6 * (GLsizeiptr)sizeof(*idx), idx, GL_STATIC_DRAW);
    nw_vu_sprite_attribs();
    SDL_free(v);
    SDL_free(idx);
}

static void nw_be_skin_upload(NwGpuSkin *s)
{
    glGenVertexArrays(1, &s->vao);
    glBindVertexArray(s->vao);
    glGenBuffers(1, &s->vbo);
    glBindBuffer(GL_ARRAY_BUFFER, s->vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)s->skin.nverts * (GLsizeiptr)sizeof(NwVifSkinVertex), s->skin.verts,
                 GL_STATIC_DRAW);
    glGenBuffers(1, &s->ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s->ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)s->skin.ntris * 12, s->skin.tris, GL_STATIC_DRAW);
    nw_vu_skin_attribs();
    if (s->skin.ndeltas) {
        nw_vu_texels(&s->deltas, NW_VU_DELTAS, s->skin.deltas[0], s->skin.ndeltas, false);
    }
}

static const char *const nw_be_job_names[] = { "upload mesh",  "upload texture", "upload sprites",
                                               "upload skin",  "free mesh",      "free texture",
                                               "free sprites", "free skin",      "free host memory" };
_Static_assert(SDL_arraysize(nw_be_job_names) == NW_GPU_FREE_HOST + 1, "a name per NwGpuOp");
static const char *const nw_be_cmd_names[] = { "draw",  "draw ordering table", "clear",     "rect",
                                               "sprites", "target",            "skin",      "verts",
                                               "particles", "volumes",         "waves" };
_Static_assert(SDL_arraysize(nw_be_cmd_names) == NW_CMD_WAVES + 1, "a name per NwCmdOp");

static uint32_t *nw_be_live(const NwGpuJob *upload)
{
    switch (upload->op) {
    case NW_GPU_UPLOAD_MESH:
        return &((NwGpuMesh *)upload->obj)->live;
    case NW_GPU_UPLOAD_TEX:
        return &((NwGpuTex *)upload->obj)->live;
    case NW_GPU_UPLOAD_SPRITES:
        return &((NwGpuSprites *)upload->obj)->live;
    case NW_GPU_UPLOAD_SKIN:
        return &((NwGpuSkin *)upload->obj)->live;
    default:
        return NULL;
    }
}

static void nw_be_live_add(const NwGpuJob *upload)
{
    if (nw_be.nlive == nw_be.livecap) {
        uint32_t cap = nw_be.livecap ? nw_be.livecap * 2 : 256;
        NwGpuJob *live = SDL_realloc(nw_be.live, cap * sizeof(*live));
        if (!live) {
            return;
        }
        nw_be.live = live;
        nw_be.livecap = cap;
    }
    nw_be.live[nw_be.nlive++] = *upload;
    *nw_be_live(upload) = nw_be.nlive;
}

/* The last one takes its place. */
static void nw_be_live_remove(uint32_t live)
{
    if (live) {
        nw_be.live[live - 1] = nw_be.live[--nw_be.nlive];
        *nw_be_live(&nw_be.live[live - 1]) = live;
    }
}

static uint64_t nw_be_serial;

static void nw_be_upload(const NwGpuJob *job)
{
    NwGpuMesh *m = job->obj;
    NwGpuTex *t = job->obj;
    switch (job->op) {
    case NW_GPU_UPLOAD_MESH:
        m->serial = ++nw_be_serial;
        m->arena = 0;
        glGenVertexArrays(1, &m->vao);
        glBindVertexArray(m->vao);
        glGenBuffers(1, &m->vbo);
        glBindBuffer(GL_ARRAY_BUFFER, m->vbo);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)m->mesh.nverts * (GLsizeiptr)sizeof(NwVifVertex), m->mesh.verts,
                     GL_STATIC_DRAW);
        glGenBuffers(1, &m->ibo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m->ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)m->mesh.ntris * 12, m->mesh.tris, GL_STATIC_DRAW);
        nw_vu_attribs();
        m->alphas[0] = 255;
        m->alphas[1] = 0;
        for (uint32_t i = 0; i < m->mesh.nverts; i++) {
            m->alphas[0] = SDL_min(m->alphas[0], m->mesh.verts[i].col[3]);
            m->alphas[1] = SDL_max(m->alphas[1], m->mesh.verts[i].col[3]);
        }
        break;
    case NW_GPU_UPLOAD_TEX:
        t->serial = ++nw_be_serial;
        nw_vu_texture(&t->gl, &t->tex);
        break;
    case NW_GPU_UPLOAD_SPRITES:
        ((NwGpuSprites *)job->obj)->serial = ++nw_be_serial;
        nw_be_sprites_upload(job->obj);
        break;
    case NW_GPU_UPLOAD_SKIN:
        nw_be_skin_upload(job->obj);
        ((NwGpuSkin *)job->obj)->arena = 0;
        break;
    default:
        break;
    }
}

static void nw_be_job(const NwGpuJob *job)
{
    NwGpuMesh *m = job->obj;
    NwGpuTex *t = job->obj;
    NwGpuSkin *sk = job->obj;
    switch (job->op) {
    case NW_GPU_UPLOAD_MESH:
    case NW_GPU_UPLOAD_TEX:
    case NW_GPU_UPLOAD_SPRITES:
    case NW_GPU_UPLOAD_SKIN:
        nw_be_upload(job);
        nw_be_live_add(job);
        break;
    case NW_GPU_FREE_MESH:
        nw_be_live_remove(m->live);
        glDeleteVertexArrays(1, &m->vao);
        glDeleteBuffers(1, &m->vbo);
        glDeleteBuffers(1, &m->ibo);
        nw_vif_free(&m->mesh);
        SDL_free(m);
        break;
    case NW_GPU_FREE_TEX:
        nw_be_live_remove(t->live);
        nw_vu_texture_free(&t->gl);
        nw_tex_free(&t->tex);
        SDL_free(t);
        break;
    case NW_GPU_FREE_SPRITES:
        nw_be_live_remove(((NwGpuSprites *)job->obj)->live);
        glDeleteVertexArrays(1, &((NwGpuSprites *)job->obj)->vao);
        glDeleteBuffers(1, &((NwGpuSprites *)job->obj)->vbo);
        glDeleteBuffers(1, &((NwGpuSprites *)job->obj)->ibo);
        nw_vif_sprites_free(&((NwGpuSprites *)job->obj)->sprites);
        SDL_free(job->obj);
        break;
    case NW_GPU_FREE_SKIN:
        nw_be_live_remove(sk->live);
        glDeleteVertexArrays(1, &sk->vao);
        glDeleteBuffers(1, &sk->vbo);
        glDeleteBuffers(1, &sk->ibo);
        nw_vu_texels_free(&sk->deltas);
        nw_vif_skin_free(&sk->skin);
        SDL_free(sk);
        break;
    case NW_GPU_FREE_HOST:
        SDL_free(job->obj);
        break;
    }
}

bool nw_backend_restore(void)
{
    NwGpuJob *live = nw_be.live, *jobs = nw_be.jobs;
    uint32_t nlive = nw_be.nlive, livecap = nw_be.livecap, jobcap = nw_be.jobcap;
    NwRenderOptions opts = nw_be.opts;
    bool wireframe = nw_be.wireframe;
    int shown_w = nw_be.shown_w, shown_h = nw_be.shown_h;
    SDL_free(nw_be.rect_verts);
    memset(&nw_be, 0, sizeof(nw_be));
    nw_be.live = live;
    nw_be.nlive = nlive;
    nw_be.livecap = livecap;
    nw_be.jobs = jobs;
    nw_be.jobcap = jobcap;
    nw_be.opts = opts;
    nw_be.wireframe = wireframe;
    nw_be.shown_w = shown_w;
    nw_be.shown_h = shown_h;
    if (!nw_be_init()) {
        return false;
    }
    for (uint32_t i = 0; i < nlive; i++) {
        if (live[i].op == NW_GPU_UPLOAD_SKIN) {
            ((NwGpuSkin *)live[i].obj)->deltas = (NwVuTexels){ 0 };
        }
        nw_be_upload(&live[i]);
    }
    nw_log_info(NW_LOG_GL, "new context: %u objects uploaded again", nlive);
    return true;
}

/* 24-bit Z like the GS's, readable by a depth CLUT; a rescale keeps the picture; leaves the FBO bound. */
static void nw_be_surf_make(NwBeSurf *s, int32_t addr, int tw, int th)
{
    int n = nw_be.scale;
    float nx = nw_be.nx, ny = nw_be.ny;
    int w = (int)((float)tw * nx + 0.5f), h = (int)((float)th * ny + 0.5f);
    if (s->tw != tw || s->th != th || s->n != n || s->nx != nx || s->ny != ny) {
        nw_be_resolve(s);
    }
    NwBeSurf old = *s;
    bool rescale = s->fbo && s->tw == tw && s->th == th && (s->n != n || s->nx != nx || s->ny != ny);
    old.ms_fbo = old.ms_col = old.ms_depth = 0; /* s keeps them, remade at its size when drawn */
    if (!s->fbo || rescale) {
        glGenFramebuffers(1, &s->fbo);
        glGenTextures(1, &s->tex);
        glGenTextures(1, &s->depth);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, s->fbo);
    if (s->tw != tw || s->th != th || s->n != n || s->nx != nx || s->ny != ny) {
        glActiveTexture(GL_TEXTURE0 + 2);
        glBindTexture(GL_TEXTURE_2D, s->tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        glBindTexture(GL_TEXTURE_2D, s->depth);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH24_STENCIL8, w, h, 0, GL_DEPTH_STENCIL,
                     GL_UNSIGNED_INT_24_8, NULL);
        glActiveTexture(GL_TEXTURE0);
        nw_vu_unbound();
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s->tex, 0);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, s->depth, 0);
        s->tw = tw;
        s->th = th;
        s->n = n;
        s->nx = nx;
        s->ny = ny;
        s->dirty = false;
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glDepthMask(GL_TRUE);
        nw_vu_dirty();
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
        if (rescale) {
            glBindFramebuffer(GL_READ_FRAMEBUFFER, old.fbo);
            glBlitFramebuffer(0, 0, nw_be_col(&old, tw), nw_be_row(&old, th), 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_LINEAR);
            nw_be_surf_free(&old);
            glBindFramebuffer(GL_FRAMEBUFFER, s->fbo);
        }
    }
    s->addr = addr;
}

/* Made at tw x th if it is new or its size changed; NULL with none left. */
static NwBeSurf *nw_be_surf(int32_t addr, int tw, int th)
{
    NwBeSurf *s = NULL;
    for (uint32_t i = 0; i < nw_be.nsurf && !s; i++) {
        s = nw_be.surf[i].addr == addr ? &nw_be.surf[i] : NULL;
    }
    if (!s && nw_be.nsurf < NW_BE_SURFS) {
        s = &nw_be.surf[nw_be.nsurf++];
    }
    if (s) {
        nw_be_surf_make(s, addr, tw, th);
    }
    return s;
}

static void nw_be_bind(NwBeSurf *s, int width, int height)
{
    glBindFramebuffer(GL_FRAMEBUFFER, nw_be_fbo(s));
    s->dirty |= s->ms;
    glViewport(0, nw_be_row(s, s->th - height), nw_be_col(s, width), nw_be_row(s, s->th) - nw_be_row(s, s->th - height));
    nw_be.target = s;
    nw_be.width = width;
    nw_be.height = height;
    if (s->addr == NW_SURF_BACK) {
        nw_be.shown_w = width;
        nw_be.shown_h = height;
    }
}

/* Under the back buffer's Z at its size a target shares it and its MSAA (not the front buffer); else its own. */
static void nw_be_target(const NwCmd *c)
{
    NwSurf surf = c->target.surf;
    if (!surf.addr) {
        surf.tw = (uint16_t)c->target.width;
        surf.th = (uint16_t)c->target.height;
    }
    NwBeSurf *back = NULL;
    for (uint32_t i = 0; i < nw_be.nsurf && !back; i++) {
        back = nw_be.surf[i].addr == NW_SURF_BACK ? &nw_be.surf[i] : NULL;
    }
    NwBeSurf *s = nw_be_surf(surf.addr, surf.tw, surf.th);
    if (s) {
        bool shared =
            c->target.zback && back && back != s && back->tw == s->tw && back->th == s->th && back->n == s->n && back->nx == s->nx && back->ny == s->ny;
        bool ms = s == back ? nw_be.samples > 1 : shared && back->ms && s->addr != NW_SURF_FRONT;
        if (!ms) {
            nw_be_resolve(s);
            if (!nw_be.samples) {
                nw_be_ms_free(s);
            }
            if (shared) {
                nw_be_resolve(back);
            }
            glBindFramebuffer(GL_FRAMEBUFFER, s->fbo);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D,
                                   shared ? back->depth : s->depth, 0);
        } else {
            nw_be_ms(s, shared ? back : NULL);
        }
        s->ms = ms;
        nw_be_bind(s, c->target.width, c->target.height);
        nw_be.alpha = surf.tcc || !surf.addr;
        nw_vu_alpha_writes(nw_be.alpha);
    }
}

#ifdef NW_GL21
/* A command that draws from a surface, and by its vertices which pixels it covers and which it can sample: the rest need
 * not be copied for it, and Mali's drivers load and store only the tiles that a pass touches. */
typedef struct NwBeGlass {
    uint32_t cmd;
    int32_t addr;
    bool known; /* else any pixel */
    NwBeArea draw, read;
} NwBeGlass;

static bool nw_be_area_none(const NwBeArea *a)
{
    return a->x0 >= a->x1 || a->y0 >= a->y1;
}

static bool nw_be_area_meet(const NwBeArea *a, const NwBeArea *b)
{
    return a->x0 < b->x1 && b->x0 < a->x1 && a->y0 < b->y1 && b->y0 < a->y1;
}

static NwBeArea nw_be_area_both(const NwBeArea *a, const NwBeArea *b)
{
    if (nw_be_area_none(a) || nw_be_area_none(b)) {
        return nw_be_area_none(a) ? *b : *a;
    }
    return (NwBeArea){ SDL_min(a->x0, b->x0), SDL_min(a->y0, b->y0), SDL_max(a->x1, b->x1), SDL_max(a->y1, b->y1) };
}

static const NwBeGlass *nw_be_glass_of(uint32_t cmd)
{
    for (uint32_t i = 0; i < nw_be.nglass && nw_be.glass[i].cmd <= cmd; i++) {
        if (nw_be.glass[i].cmd == cmd) {
            return &nw_be.glass[i];
        }
    }
    return NULL;
}

/* The target's pixels that nw_be.through samples, in nw_be.copy. Those behind draws that follow each other share one copy
 * where none samples what another of them covers, which is as if each had its own. */
static bool nw_be_glass_copy(NwBeSurf *s)
{
    static struct {
        uint64_t run;
        uint32_t next;      /* the command that has only such draws between it and the copy */
        NwBeArea has, over; /* what was copied; what was drawn since */
    } at;
    const NwBeGlass *g = nw_be.through, *end = nw_be.glass + nw_be.nglass;
    if (!g || !g->known || s->ms) {
        at.run = 0;
        return false;
    }
    const NwBeGlass *q = g;
    while (q > nw_be.glass && q[-1].cmd + 1 == q->cmd && q[-1].cmd >= at.next && q[-1].known && nw_be_area_none(&q[-1].draw)) {
        q--; /* none of it is on the screen */
    }
    bool kept = at.run == nw_be.runs && at.next == q->cmd && !nw_be_area_meet(&g->read, &at.over) &&
                g->read.x0 >= at.has.x0 && g->read.y0 >= at.has.y0 && g->read.x1 <= at.has.x1 && g->read.y1 <= at.has.y1;
    if (!kept) {
        NwBeArea has = g->read, over = g->draw;
        for (const NwBeGlass *k = g + 1; k < end && k->cmd == k[-1].cmd + 1 && k->addr == g->addr && k->known; k++) {
            if (nw_be_area_meet(&k->read, &over)) {
                break;
            }
            has = nw_be_area_both(&has, &k->read);
            over = nw_be_area_both(&over, &k->draw);
        }
        glDisable(GL_SCISSOR_TEST); /* it would cut the copy */
        nw_be_surf_make(&nw_be.copy, 0, s->tw, s->th);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, s->fbo);
        glBlitFramebuffer(has.x0, has.y0, has.x1, has.y1, has.x0, has.y0, has.x1, has.y1, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER, s->fbo);
        glEnable(GL_SCISSOR_TEST);
        nw_be.copy_of = NULL; /* not all of it */
        at.run = nw_be.runs;
        at.has = has;
        at.over = (NwBeArea){ 0 };
    }
    at.next = g->cmd + 1;
    at.over = nw_be_area_both(&at.over, &g->draw);
    return true;
}
#endif

static void nw_be_copy(NwBeSurf *to, GLbitfield what, bool shown)
{
    NwBeSurf *s = nw_be.target;
    int x = nw_be_col(s, s->tw), y = 0, top = nw_be_row(s, s->th);
    if (shown) {
        x = nw_be_col(s, SDL_min(nw_be.width, s->tw));
        y = nw_be_row(s, SDL_max(s->th - nw_be.height, 0));
    }
    nw_be_surf_make(to, 0, s->tw, s->th);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, nw_be_fbo(s));
    glBlitFramebuffer(0, y, x, top, 0, y, x, top, what, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, nw_be_fbo(s));
}

/* The target itself is read from a copy, as a texture cannot be both. */
static const NwVuTexture *nw_be_surf_tex(const NwSurf *surf, bool tcc)
{
    static NwVuTexture tex;
    NwBeSurf *s = NULL;
    for (uint32_t i = 0; i < nw_be.nsurf && !s; i++) {
        s = nw_be.surf[i].addr == surf->addr && nw_be.surf[i].fbo ? &nw_be.surf[i] : NULL;
    }
    if (!s) {
        return NULL;
    }
#ifdef NW_GL21
    if (s == nw_be.target && nw_be_glass_copy(s)) {
        tex = (NwVuTexture){ .index = nw_be.copy.tex, .tcc = tcc, .surface = true };
        return &tex;
    }
#endif
    if (s == nw_be.target) {
        nw_be_copy(&nw_be.copy, GL_COLOR_BUFFER_BIT, false);
        nw_be.copy_of = s;
        nw_be.copy_run = nw_be.runs;
        s = &nw_be.copy;
    } else {
        nw_be_resolve(s);
    }
    tex = (NwVuTexture){ .index = s->tex, .tcc = tcc, .surface = true };
    return &tex;
}

static const NwVuTexture *nw_be_dst(void)
{
    static NwVuTexture tex;
    nw_be_copy(&nw_be.copy, GL_COLOR_BUFFER_BIT, true);
    nw_be.copy_of = nw_be.target;
    nw_be.copy_run = nw_be.runs;
    tex = (NwVuTexture){ .index = nw_be.copy.tex, .tcc = true, .surface = true };
    return &tex;
}

static const NwVuZClut *nw_be_zclut(const NwZClut *z)
{
    static NwVuZClut vz;
    nw_be_copy(&nw_be.zcopy, GL_DEPTH_BUFFER_BIT, true);
    glActiveTexture(GL_TEXTURE0 + 7);
    if (!nw_be.zclut) {
        glGenTextures(1, &nw_be.zclut);
        glBindTexture(GL_TEXTURE_2D, nw_be.zclut);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8UI, 256, 1, 0, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE, NULL);
    }
    glBindTexture(GL_TEXTURE_2D, nw_be.zclut);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 1, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE, z->clut);
    glActiveTexture(GL_TEXTURE0);
    nw_vu_unbound();
    vz = (NwVuZClut){ nw_be.zcopy.depth, nw_be.zclut, z->shift, z->base, z->far, z->near,
                      { z->spot ? 2u : z->clear ? 1u : 0u, z->clear_z[0], z->clear_z[1] }, z->alpha, z->ad };
    return &vz;
}

/* GS coordinates (12.4 from XYOFFSET, Z 0 .. 2^23 - 1, larger nearer) to GL clip space (smaller nearer). */
static void nw_be_gs(const NwView *v, int width, int height, float g[16])
{
    memset(g, 0, 16 * sizeof(float));
    g[0] = 1.0f / (8.0f * (float)width);
    g[5] = -1.0f / (8.0f * (float)height);
    g[10] = -2.0f / 8388607.0f;
    g[12] = -(float)v->xyoffset[0] / (8.0f * (float)width) - 1.0f;
    g[13] = (float)v->xyoffset[1] / (8.0f * (float)height) + 1.0f;
    g[14] = 1.0f;
    g[15] = 1.0f;
}

static void nw_be_screen(const NwView *v, int width, int height, float out[16])
{
    float g[16];
    nw_be_gs(v, width, height, g);
    NwVuObject o;
    nw_vu1init(&o, v->vs, g);
    memcpy(out, o.lv, sizeof(o.lv));
}

static NwVuMaterial nw_be_material(const NwPacket *p, const NwCmd *c, bool uvrow)
{
    NwVuMaterial m = nw_be_default;
    if (c->mtl != NW_MTL_NONE) {
        const NwMtlSnap *s = &p->mtls[c->mtl];
        memcpy(m.diffuse, s->diffuse, sizeof(m.diffuse));
        memcpy(m.vu, s->vu, sizeof(m.vu));
        m.uvoff[0] = s->vu[0];
        m.uvoff[1] = s->vu[1];
        m.uvoff[2] = uvrow ? (float)s->row[0] : 0.0f;
        m.uvoff[3] = uvrow ? (float)s->row[1] : 0.0f;
        m.tex = s->surf.addr ? nw_be_surf_tex(&s->surf, s->surf.tcc) : s->tex ? &s->tex->gl : NULL;
        m.state = s->gs;
    }
    return m;
}

static void nw_be_passes(NwVuProgram program, const NwVuObject *o, const NwVuMaterial *m, GLsizei count,
                         const void *first)
{
    NwMtlPass pass[2];
    uint32_t n = nw_vu_use(program, o, m, pass);
    for (uint32_t k = 0; k < n; k++) {
        nw_vu_pass(m, &pass[k]);
        glDrawElements(GL_TRIANGLES, count, GL_UNSIGNED_INT, first);
    }
}

#ifdef NW_GL21
/* The frame's fog, which retail blends over all that came before it by the Z under each pixel. */
static struct {
    uint32_t end, cleared; /* the command it is at; the last Z clear before, whose earlier draws count as farthest */
    float rgba[4];         /* the farthest's */
} nw_be_fog;
#endif

/* As the GS clears: sprites over the scissor with ZTST ALWAYS, the alpha test masking colour or Z; 0x80 alpha = 1.0. */
static void nw_be_clear(const NwPacket *p, const NwCmd *c)
{
    const int32_t *sc = p->views[c->view].scissor;
    glEnable(GL_SCISSOR_TEST);
    int left = nw_be_col(nw_be.target, sc[0]), low = nw_be_row(nw_be.target, nw_be.target->th - 1 - sc[3]);
    glScissor(left, low, nw_be_col(nw_be.target, sc[2] + 1) - left, nw_be_row(nw_be.target, nw_be.target->th - sc[1]) - low);
    bool rgb = c->clear.mask & 1, z = c->clear.mask & 2;
    glColorMask(rgb, rgb, rgb, rgb && nw_be.alpha);
    glDepthMask(z);
    nw_vu_dirty();
    float col[3] = { c->clear.rgba[0] / 255.0f, c->clear.rgba[1] / 255.0f, c->clear.rgba[2] / 255.0f };
#ifdef NW_GL21
    if (nw_be.target->addr == NW_SURF_BACK && (uint32_t)(c - p->cmds) < nw_be_fog.end) {
        for (int k = 0; k < 3; k++) {
            col[k] += (nw_be_fog.rgba[k] - col[k]) * nw_be_fog.rgba[3];
        }
    }
#endif
    glClearColor(col[0], col[1], col[2], SDL_min(c->clear.rgba[3] / 128.0f, 1.0f));
    nw_gl_clear_depth(1.0 - c->clear.z / 8388607.0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
}

/* GS coordinates for the unlit program, s and t x4096. */
static void nw_be_rects(const NwPacket *p)
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < p->ncmds; i++) {
        n += p->cmds[i].op == NW_CMD_RECT;
    }
    if (!n) {
        return;
    }
    if (n > nw_be.rect_cap) {
        NwVifVertex *verts = SDL_realloc(nw_be.rect_verts, (size_t)n * 4 * sizeof(*verts));
        uint32_t *idx = SDL_malloc((size_t)n * 6 * sizeof(*idx));
        if (!verts || !idx) {
            SDL_free(idx);
            return;
        }
        for (uint32_t r = 0; r < n; r++) {
            static const uint32_t quad[6] = { 0, 1, 2, 1, 3, 2 };
            for (int k = 0; k < 6; k++) {
                idx[r * 6 + k] = r * 4 + quad[k];
            }
        }
        if (!nw_be.rect_vao) {
            glGenVertexArrays(1, &nw_be.rect_vao);
            glGenBuffers(1, &nw_be.rect_vbo);
            glGenBuffers(1, &nw_be.rect_ibo);
        }
        glBindVertexArray(nw_be.rect_vao);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, nw_be.rect_ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)n * 6 * (GLsizeiptr)sizeof(*idx), idx, GL_STATIC_DRAW);
        SDL_free(idx);
        nw_be.rect_verts = verts;
        nw_be.rect_cap = n;
    }
    NwVifVertex *v = nw_be.rect_verts;
    for (uint32_t i = 0; i < p->ncmds; i++) {
        const NwCmd *c = &p->cmds[i];
        if (c->op != NW_CMD_RECT) {
            continue;
        }
        for (int k = 0; k < 4; k++, v++) {
            memset(v, 0, sizeof(*v));
            v->pos[0] = (float)c->rect.xy[k & 1 ? 2 : 0];
            v->pos[1] = (float)c->rect.xy[k & 2 ? 3 : 1];
            v->tex[0] = (int16_t)(c->rect.st[k & 1 ? 2 : 0] * 4096.0f);
            v->tex[1] = (int16_t)(c->rect.st[k & 2 ? 3 : 1] * 4096.0f);
            memcpy(v->col, c->rect.rgba, 4);
        }
    }
    glBindVertexArray(nw_be.rect_vao);
    glBindBuffer(GL_ARRAY_BUFFER, nw_be.rect_vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(v - nw_be.rect_verts) * (GLsizeiptr)sizeof(*v), nw_be.rect_verts,
                 GL_STREAM_DRAW);
    nw_vu_attribs();
}

static void nw_be_rect(const NwPacket *p, const NwCmd *c, uint32_t index)
{
    NwVuObject o;
    float g[16];
    nw_be_gs(&p->views[c->view], nw_be.width, nw_be.height, g);
    memset(&o, 0, sizeof(o));
    memcpy(o.lv, g, sizeof(o.lv));
    NwVuMaterial m = nw_be_material(p, c, false);
    glBindVertexArray(nw_be.rect_vao);
    nw_be_passes(NW_VU_TRICU, &o, &m, 6, (const void *)(uintptr_t)(index * 6 * sizeof(uint32_t)));
}

static void nw_be_verts(const NwPacket *p)
{
    if (!p->nverts) {
        return;
    }
    if (!nw_be.verts_vao) {
        glGenVertexArrays(1, &nw_be.verts_vao);
        glGenBuffers(1, &nw_be.verts_vbo);
    }
    glBindVertexArray(nw_be.verts_vao);
    glBindBuffer(GL_ARRAY_BUFFER, nw_be.verts_vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)p->nverts * (GLsizeiptr)sizeof(*p->verts), p->verts, GL_STREAM_DRAW);
    nw_vu_sprite_attribs();
}

static void nw_be_ptls(const NwPacket *p)
{
    if (!p->nptls) {
        return;
    }
    if (!nw_be.ptl_vao) {
        glGenVertexArrays(1, &nw_be.ptl_vao);
        glGenBuffers(1, &nw_be.ptl_vbo);
    }
    glBindVertexArray(nw_be.ptl_vao);
    glBindBuffer(GL_ARRAY_BUFFER, nw_be.ptl_vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)p->nptls * (GLsizeiptr)sizeof(*p->ptls), p->ptls, GL_STREAM_DRAW);
}

static void nw_be_undrawn(const NwVuProg *mpg, bool skin)
{
    static const NwVuProg *seen[2][16];
    for (int i = 0; i < 16 && seen[skin][i] != mpg; i++) {
        if (!seen[skin][i]) {
            seen[skin][i] = mpg;
            nw_log_warn(NW_LOG_GFX, "%s: its %s program is not drawn", mpg ? mpg->name : "no package",
                        skin ? "skin" : "triangle");
            break;
        }
    }
}

/* vu1init's state; frag maps GS 12.4 (x, y) from XYOFFSET to GL (x, th - 1 - y), pixel centres, n x n pixels each. */
static void nw_be_object(const NwPacket *p, const NwCmd *c, NwVuProgram program, NwVuObject *o)
{
    float screen[16];
    const NwView *v = &p->views[c->view];
    nw_be_screen(v, nw_be.width, nw_be.height, screen);
    nw_vu1init(o, c->local, screen);
    o->frag[0] = 16.0f / nw_be.target->nx;
    o->frag[1] = -16.0f / nw_be.target->ny;
    o->frag[2] = (float)v->xyoffset[0] - 8.0f;
    o->frag[3] = (float)(nw_be.target->th * 16 + v->xyoffset[1]) - 8.0f;
#ifdef NW_GL21 /* clip space to the same */
    o->frag[0] = 8.0f * (float)nw_be.width;
    o->frag[1] = -8.0f * (float)nw_be.height;
    o->frag[2] = 8.0f * (float)nw_be.width + (float)v->xyoffset[0] - 8.0f;
    o->frag[3] = 8.0f * (float)nw_be.height + (float)v->xyoffset[1] - 8.0f;
#endif
    if (c->light != NW_LIGHT_NONE && (program == NW_VU_TRIXUV || program == NW_VU_SKINXUV ||
                                      program == NW_VU_TRIGLASS || program == NW_VU_SKNGLASS)) {
        nw_vu1init_uv(o, c->local, &p->lights[c->light]);
    } else if (c->light != NW_LIGHT_NONE) {
        nw_vu1init_lights(o, c->local, &p->lights[c->light]);
    }
}

static bool nw_be_silhouette_proj(const NwCmd *q, float proj[16])
{
    const float *l = q->local;
    float x[3] = { l[0], l[1], l[2] }, z[3] = { l[8], l[9], l[10] };
    float y[3] = { x[1] * z[2] - x[2] * z[1], x[2] * z[0] - x[0] * z[2], x[0] * z[1] - x[1] * z[0] };
    float det = x[0] * (y[1] * z[2] - y[2] * z[1]) - x[1] * (y[0] * z[2] - y[2] * z[0]) +
                x[2] * (y[0] * z[1] - y[1] * z[0]);
    if (det == 0.0f || q->silhouette_scale <= 0.0f) {
        return false;
    }
    float f = q->silhouette_scale;
    float r[3][3] = { { x[0], x[1], x[2] }, { y[0], y[1], y[2] }, { z[0], z[1], z[2] } };
    float inv[3][3];
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            int i1 = (i + 1) % 3, i2 = (i + 2) % 3, j1 = (j + 1) % 3, j2 = (j + 2) % 3;
            inv[j][i] = (r[i1][j1] * r[i2][j2] - r[i1][j2] * r[i2][j1]) / det;
        }
    }
    memset(proj, 0, 16 * sizeof(float));
    for (int i = 0; i < 3; i++) {
        proj[i * 4 + 0] = f * inv[i][0];
        proj[i * 4 + 1] = f * inv[i][2];
    }
    proj[12] = -f * (l[12] * inv[0][0] + l[13] * inv[1][0] + l[14] * inv[2][0]);
    proj[13] = -f * (l[12] * inv[0][2] + l[13] * inv[1][2] + l[14] * inv[2][2]);
    proj[15] = 1.0f;
    return true;
}

static int nw_be_silhouette_level(const NwPacket *p, const NwCmd *q)
{
    static const float corner[3][2] = { { -1.0f, 1.0f }, { 1.0f, 1.0f }, { -1.0f, -1.0f } };
    NwVuObject o;
    nw_be_object(p, q, NW_VU_TRICU, &o);
    float px[3][2];
    for (int k = 0; k < 3; k++) {
        float clip[4];
        for (int c = 0; c < 4; c++) {
            clip[c] = corner[k][0] * o.lv[c] + corner[k][1] * o.lv[8 + c] + o.lv[12 + c];
        }
        if (clip[3] <= 1e-6f) {
            return NW_BE_SILHOUETTE_SIZES - 1;
        }
        px[k][0] = clip[0] / clip[3] * 0.5f * (float)(nw_be.width * nw_be.target->n);
        px[k][1] = clip[1] / clip[3] * 0.5f * (float)(nw_be.height * nw_be.target->n);
    }
    float extent = SDL_max(SDL_sqrtf((px[1][0] - px[0][0]) * (px[1][0] - px[0][0]) +
                                     (px[1][1] - px[0][1]) * (px[1][1] - px[0][1])),
                           SDL_sqrtf((px[2][0] - px[0][0]) * (px[2][0] - px[0][0]) +
                                     (px[2][1] - px[0][1]) * (px[2][1] - px[0][1])));
    int level = 0;
    while (level < NW_BE_SILHOUETTE_SIZES - 1 && (float)(64 << level) < extent) {
        level++;
    }
    return level;
}

static void nw_be_silhouette_part(const NwPacket *p, const NwCmd *c, const float proj[16])
{
    float lv[16];
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 4; j++) {
            lv[i * 4 + j] = c->local[i * 4] * proj[j] + c->local[i * 4 + 1] * proj[4 + j] +
                            c->local[i * 4 + 2] * proj[8 + j] + c->local[i * 4 + 3] * proj[12 + j];
        }
    }
    if (c->op == NW_CMD_SKIN) {
        const NwGpuSkin *s = c->skin;
        if (!s || !s->vao || c->first + c->count > p->njoints) {
            return;
        }
        nw_vu_silhouette(true, lv, c->first);
        glBindVertexArray(s->vao);
        glDrawElements(GL_TRIANGLES, (GLsizei)(s->skin.ntris * 3), GL_UNSIGNED_INT, NULL);
        return;
    }
    const NwGpuMesh *mesh = c->mesh;
    if (!mesh || !mesh->vao) {
        return;
    }
    nw_vu_silhouette(false, lv, 0);
    glBindVertexArray(mesh->vao);
    if (c->op == NW_CMD_DRAW_OT) {
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, nw_be.ot_ibo);
        glDrawElements(GL_TRIANGLES, (GLsizei)c->count, GL_UNSIGNED_INT,
                       (const void *)(uintptr_t)(c->first * sizeof(uint32_t)));
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh->ibo);
    } else {
        glDrawElements(GL_TRIANGLES, (GLsizei)(mesh->mesh.ntris * 3), GL_UNSIGNED_INT, NULL);
    }
}

static void nw_be_silhouettes(const NwPacket *p)
{
    nw_be.nsil = 0;
    for (uint32_t i = 0; i < p->ncmds && nw_be.nsil < NW_BE_SILHOUETTES; i++) {
        const NwCmd *q = &p->cmds[i];
        float proj[16];
        if (q->op != NW_CMD_VERTS || !q->silhouette || !nw_be_silhouette_proj(q, proj)) {
            continue;
        }
        if (!nw_be.nsil) {
            glDisable(GL_DEPTH_TEST);
            glDisable(GL_BLEND);
            glDisable(GL_STENCIL_TEST);
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            glDepthMask(GL_FALSE);
            nw_gl_wireframe(false);
        }
        uint32_t slot = nw_be.nsil++;
        int level = nw_be_silhouette_level(p, q), size = 64 << level;
        GLuint *tex = &nw_be.sil_tex[slot][level], *fbo = &nw_be.sil_fbo[slot][level];
        if (!*tex) {
            glGenTextures(1, tex);
            glBindTexture(GL_TEXTURE_2D, *tex);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size, size, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glGenFramebuffers(1, fbo);
            glBindFramebuffer(GL_FRAMEBUFFER, *fbo);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, *tex, 0);
        }
        nw_be.sil_id[slot] = q->silhouette;
        nw_be.sil_level[slot] = level;
        glBindFramebuffer(GL_FRAMEBUFFER, *fbo);
        glViewport(0, 0, size, size);
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        for (uint32_t j = 0; j < p->ncmds; j++) {
            const NwCmd *c = &p->cmds[j];
            if (c->silhouette == q->silhouette &&
                (c->op == NW_CMD_DRAW || c->op == NW_CMD_DRAW_OT || c->op == NW_CMD_SKIN)) {
                nw_be_silhouette_part(p, c, proj);
            }
        }
        glBindTexture(GL_TEXTURE_2D, *tex);
        glGenerateMipmap(GL_TEXTURE_2D);
    }
    nw_vu_unbound();
}

#ifdef NW_GL21
/* A texture under another palette (the shadows), which is part of the texture here. */
static const NwVuTexture *nw_be_reclut(const NwGpuTex *tex, const NwGpuTex *clut)
{
    static struct {
        uint64_t tex, clut, seen;
        NwVuTexture gl;
    } kept[8];
    static uint64_t uses;
    static NwTex t;
    uint32_t at = 0;
    for (uint32_t i = 0; i < SDL_arraysize(kept); i++) {
        if (kept[i].seen && kept[i].tex == tex->serial && kept[i].clut == clut->serial) {
            kept[i].seen = ++uses;
            return &kept[i].gl;
        }
        at = kept[i].seen < kept[at].seen ? i : at;
    }
    if (kept[at].seen) {
        nw_vu_texture_free(&kept[at].gl);
    }
    t = tex->tex;
    memcpy(t.clut, clut->tex.clut, sizeof(t.clut));
    nw_vu_texture(&kept[at].gl, &t);
    kept[at].tex = tex->serial;
    kept[at].clut = clut->serial;
    kept[at].seen = ++uses;
    return &kept[at].gl;
}

static void nw_be_fog_find(const NwPacket *p)
{
    const NwCmd *c = NULL;
    memset(&nw_be_fog, 0, sizeof(nw_be_fog));
    uint32_t cleared = 0;
    for (uint32_t i = 0; i < p->ncmds && !c; i++) {
        const NwCmd *q = &p->cmds[i];
        if (q->op == NW_CMD_CLEAR && q->clear.mask & 2) {
            cleared = i;
        }
        if (q->op == NW_CMD_VERTS && q->zclut && q->zclut <= p->nzcluts && q->alpha == (0x100 | 0x44) &&
            !p->zcluts[q->zclut - 1].alpha && !p->zcluts[q->zclut - 1].spot) {
            c = q;
            nw_be_fog.end = i;
            nw_be_fog.cleared = cleared;
        }
    }
    if (!c) {
        return;
    }
    const NwZClut *z = &p->zcluts[c->zclut - 1];
    const NwVuSpriteVertex *v = &p->verts[c->first];
    uint8_t table[256][4];
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t at = z->base + (i << z->shift);
        uint32_t t = z->clut[i == 0 && z->base ? z->far & 0xFF : (at >> z->shift) & 0xFF];
        uint32_t a = t >> 24;
        if (z->clear) {
            a = a < 128 && at <= z->clear_z[0] ? 128 : a >= 128 && at >= z->clear_z[1] ? 0 : a;
        }
        if ((float)at > v->pos[2]) { /* its rectangle's Z: nearer than that nothing has it */
            a = 0;
        }
        a = a * v->col[3] * 255 / (128 * 128);
        table[i][0] = (uint8_t)t;
        table[i][1] = (uint8_t)(t >> 8);
        table[i][2] = (uint8_t)(t >> 16);
        table[i][3] = (uint8_t)SDL_min(a, 255);
    }
    float span = (float)(256u << z->shift);
    const float depth[2] = { 8388607.0f / 2.0f / span, 0.5f / 256.0f - (float)z->base / span };
    nw_vu21_fog_table((const uint8_t(*)[4])table, depth);
    for (int k = 0; k < 4; k++) {
        nw_be_fog.rgba[k] = table[0][k] / 255.0f;
    }
}

/* Whether command i draws from the target at addr. */
static bool nw_be_reads(const NwPacket *p, uint32_t i, int32_t addr)
{
    const NwCmd *c = &p->cmds[i];
    if (c->op == NW_CMD_CLEAR || c->op == NW_CMD_TARGET || c->op == NW_CMD_WAVES || c->op == NW_CMD_VOLUMES ||
        (c->op == NW_CMD_VERTS && (c->zclut || c->stencil || c->silhouette))) {
        return false;
    }
    return c->mtl != NW_MTL_NONE && p->mtls[c->mtl].surf.addr == addr;
}

/* The game copies the frame for effects that may not be in it, and here each copy is all of the tiles written out and
 * read back. The command after the ones that fill the target of i, when none draws from it before it is filled again (in
 * the next frame, as in this one); else i. */
static uint32_t nw_be_unread(const NwPacket *p, uint32_t i)
{
    int32_t addr = p->cmds[i].target.surf.addr;
    if (addr == NW_SURF_BACK || addr == NW_SURF_FRONT || addr == 0) {
        return i;
    }
    uint32_t end = i + 1;
    while (end < p->ncmds && (p->cmds[end].op == NW_CMD_RECT || p->cmds[end].op == NW_CMD_CLEAR)) {
        end++;
    }
    if (end == p->ncmds || p->cmds[end].op != NW_CMD_TARGET) {
        return i;
    }
    for (uint32_t n = 0, k = end; n < p->ncmds; n++, k = k + 1 < p->ncmds ? k + 1 : 0) {
        if (p->cmds[k].op == NW_CMD_TARGET && p->cmds[k].target.surf.addr == addr) {
            return end;
        }
        if (nw_be_reads(p, k, addr)) {
            return i;
        }
    }
    return end;
}

/* For what the target of i, a copy of the frame, is read before it is filled again; false: more than that may be needed.
 * Whatever fills it covers it whole. */
static bool nw_be_fill(const NwPacket *p, uint32_t i, NwBeArea *area)
{
    int32_t addr = p->cmds[i].target.surf.addr;
    if (addr == NW_SURF_BACK || addr == NW_SURF_FRONT || addr == 0) {
        return false;
    }
    uint32_t end = i + 1;
    while (end < p->ncmds && p->cmds[end].op == NW_CMD_RECT && p->cmds[end].mtl != NW_MTL_NONE &&
           p->mtls[p->cmds[end].mtl].gs.zmsk) {
        end++;
    }
    if (end == i + 1 || end == p->ncmds || p->cmds[end].op != NW_CMD_TARGET) {
        return false;
    }
    *area = (NwBeArea){ 0 };
    for (uint32_t n = 0, k = end; n < p->ncmds; n++, k = k + 1 < p->ncmds ? k + 1 : 0) {
        if (p->cmds[k].op == NW_CMD_TARGET && p->cmds[k].target.surf.addr == addr) {
            return true;
        }
        if (nw_be_reads(p, k, addr)) {
            const NwBeGlass *g = nw_be_glass_of(k);
            if (k < i || !g || !g->known) { /* the next frame's */
                return false;
            }
            *area = nw_be_area_both(area, &g->read);
        }
    }
    return true;
}

static void nw_be_fog_at(uint32_t i)
{
    bool back = nw_be.target && nw_be.target->addr == NW_SURF_BACK;
    nw_vu21_fog(!back || i >= nw_be_fog.end ? NW_VU21_FOG_NONE
                : i < nw_be_fog.cleared     ? NW_VU21_FOG_FARTHEST
                                            : NW_VU21_FOG_DEPTH);
}
#endif

#ifdef NW_GL21
#define NW_BE_FLAKES_DRAW 16384u /* points a draw, whose indices have 16 bits */

/* Leaves out those whose four corners are all past one side; the margin is wider than the GPU's rounding. */
static void nw_be_flakes_fill(const void *ctx, uint32_t i)
{
    const NwPacket *p = ctx;
    NwBeFlakes *f = &nw_be_flakes.of[i];
    const NwCmd *c = &p->cmds[f->cmd];
    const NwVuSpriteVertex *v = &p->verts[c->first];
    const float *l = f->lv;
    NwBeFlakeVertex *to = nw_be_flakes.to + (size_t)f->at * 4;
    uint32_t n = 0;
    for (uint32_t k = 0; k < c->count; k++, v++) {
        const float *q = v->pos;
        if (f->cull) {
            float x = l[0] * q[0] + l[4] * q[1] + l[8] * q[2] + l[12];
            float y = l[1] * q[0] + l[5] * q[1] + l[9] * q[2] + l[13];
            float w = l[3] * q[0] + l[7] * q[1] + l[11] * q[2] + l[15];
            float e = fabsf(w) * 1.01f;
            if (fabsf(x) > e + f->half[0] || fabsf(y) > e + f->half[1]) {
                continue;
            }
        }
        for (uint8_t s = 0; s < 4; s++) {
            NwBeFlakeVertex o = { { q[0], q[1], q[2] }, { s & 1, s >> 1, 1, 1 }, { v->col[0], v->col[1], v->col[2], v->col[3] } };
            *to++ = o;
        }
        n++;
    }
    f->n = n;
}

/* Before the first draw, the back buffer bound; the commands of another size keep all theirs. */
static void nw_be_flakes_find(const NwPacket *p)
{
    uint32_t at = 0;
    bool same = true;
    nw_be_flakes.n = 0;
    nw_be_flakes.to = NULL;
    for (uint32_t i = 0; i < p->ncmds; i++) {
        const NwCmd *c = &p->cmds[i];
        if (c->op == NW_CMD_TARGET) {
            same = c->target.width == nw_be.width && c->target.height == nw_be.height;
        }
        if (c->op != NW_CMD_VERTS || c->mode != NW_VERTS_SPRITE || !c->count) {
            continue;
        }
        if (nw_be_flakes.n == nw_be_flakes.cap) {
            uint32_t cap = nw_be_flakes.cap ? nw_be_flakes.cap * 2 : 32;
            NwBeFlakes *of = SDL_realloc(nw_be_flakes.of, cap * sizeof(*of));
            if (!of) {
                break;
            }
            nw_be_flakes.of = of;
            nw_be_flakes.cap = cap;
        }
        NwBeFlakes *f = &nw_be_flakes.of[nw_be_flakes.n++];
        const float *size = &p->verts[c->first].tex[2];
        NwVuObject o;
        nw_be_object(p, c, NW_VU_FACEON, &o);
        *f = (NwBeFlakes){ .cmd = i, .at = at, .cull = same };
        memcpy(f->lv, o.lv, sizeof(f->lv));
        f->half[0] = fabsf(size[0]) / (8.0f * (float)nw_be.width) * 1.01f;
        f->half[1] = fabsf(size[1]) / (8.0f * (float)nw_be.height) * 1.01f;
        at += c->count;
    }
    if (!at) {
        return;
    }
    if (!nw_be_flakes.vao) {
        uint16_t *idx = SDL_malloc(NW_BE_FLAKES_DRAW * 6 * sizeof(*idx));
        if (!idx) {
            nw_be_flakes.n = 0;
            return;
        }
        for (uint32_t k = 0; k < NW_BE_FLAKES_DRAW; k++) {
            static const uint8_t strip[6] = { 0, 1, 2, 1, 2, 3 };
            for (int s = 0; s < 6; s++) {
                idx[k * 6 + (uint32_t)s] = (uint16_t)(k * 4 + strip[s]);
            }
        }
        glGenVertexArrays(1, &nw_be_flakes.vao);
        glGenBuffers(1, &nw_be_flakes.vbo);
        glGenBuffers(1, &nw_be_flakes.ibo);
        glBindVertexArray(nw_be_flakes.vao);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, nw_be_flakes.ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(NW_BE_FLAKES_DRAW * 6 * sizeof(*idx)), idx, GL_STATIC_DRAW);
        SDL_free(idx);
        glBindBuffer(GL_ARRAY_BUFFER, nw_be_flakes.vbo);
        GLsizei stride = sizeof(NwBeFlakeVertex);
        glEnableVertexAttribArray(0);
        glEnableVertexAttribArray(1);
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, (void *)offsetof(NwBeFlakeVertex, pos));
        glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_FALSE, stride, (void *)offsetof(NwBeFlakeVertex, tex));
        glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_FALSE, stride, (void *)offsetof(NwBeFlakeVertex, col));
        glBindVertexArray(0); /* the batches' index buffers are bound next */
    }
    glBindBuffer(GL_ARRAY_BUFFER, nw_be_flakes.vbo);
    GLsizeiptr size = (GLsizeiptr)at * 4 * (GLsizeiptr)sizeof(NwBeFlakeVertex);
    glBufferData(GL_ARRAY_BUFFER, size, NULL, GL_STREAM_DRAW);
    nw_be_flakes.to = glMapBufferRange(GL_ARRAY_BUFFER, 0, size, GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT);
    if (!nw_be_flakes.to) {
        nw_be_flakes.n = 0;
        return;
    }
    for (uint32_t k = 0; k < nw_be_flakes.n; k++) {
        nw_share_add(nw_be_flakes_fill, p, k);
    }
}

static const NwBeFlakes *nw_be_flakes_of(uint32_t cmd)
{
    for (uint32_t k = 0; k < nw_be_flakes.n; k++) {
        if (nw_be_flakes.of[k].cmd == cmd) {
            return &nw_be_flakes.of[k];
        }
    }
    return NULL;
}

static void nw_be_flakes_draw(const NwBeFlakes *f)
{
    for (uint32_t k = 0; k < f->n; k += NW_BE_FLAKES_DRAW) {
        uint32_t n = f->n - k < NW_BE_FLAKES_DRAW ? f->n - k : NW_BE_FLAKES_DRAW;
        glDrawRangeElementsBaseVertex(GL_TRIANGLES, 0, n * 4 - 1, (GLsizei)n * 6, GL_UNSIGNED_SHORT, NULL,
                                      (GLint)((f->at + k) * 4));
    }
}
#endif

static void nw_be_tris(const NwPacket *p, const NwCmd *c)
{
#ifdef NW_GL21
    if (c->zclut || c->stencil || c->silhouette) { /* the fog is the draws' own; no spot lights yet */
        return;
    }
    const NwBeFlakes *flakes = NULL;
    if (c->mode == NW_VERTS_SPRITE) {
        flakes = nw_be_flakes_of((uint32_t)(c - p->cmds));
        if (!flakes || !flakes->n) {
            return;
        }
    }
#endif
    NwVuObject o;
    NwVuProgram program = NW_VU_TRICU;
    if (c->mode == NW_VERTS_GS) {
        memset(&o, 0, sizeof(o));
        nw_be_gs(&p->views[c->view], nw_be.width, nw_be.height, o.lv);
        o.lv[12] += 1.0f / (float)nw_be.width;
        o.lv[13] -= 1.0f / (float)nw_be.height;
    } else if (c->mode == NW_VERTS_SPRITE) {
        program = NW_VU_FACEON;
        nw_be_object(p, c, program, &o);
        o.sprite[0] = 1.0f / (8.0f * (float)nw_be.width);
        o.sprite[1] = -1.0f / (8.0f * (float)nw_be.height);
#ifdef NW_GL21
        o.sprite[0] *= p->verts[c->first].tex[2];
        o.sprite[1] *= p->verts[c->first].tex[3];
#endif
    } else {
        const NwVuProg *mpg = c->mpg;
        program = nw_vu_program(mpg ? mpg->name : NULL);
        nw_be_object(p, c, program, &o);
    }
    NwVuMaterial m = nw_be_material(p, c, false);
    NwVuTexture silhouette;
    if (c->silhouette) {
        uint32_t s = 0;
        while (s < nw_be.nsil && nw_be.sil_id[s] != c->silhouette) {
            s++;
        }
        if (s == nw_be.nsil) {
            return;
        }
        silhouette = (NwVuTexture){
            .index = nw_be.sil_tex[s][nw_be.sil_level[s]], .tcc = true, .surface = true, .filtered = true
        };
        m.tex = &silhouette;
    }
    if (c->alpha) {
        m.state.alpha = (uint8_t)c->alpha;
    }
    if (c->zclut && c->zclut <= p->nzcluts) {
        m.zclut = nw_be_zclut(&p->zcluts[c->zclut - 1]);
    }
    if (c->exact) {
        /* a draw that reads the target has its copy already */
#ifndef NW_GL21 /* the GPU's blend, whose As stops at 1.0 */
        m.dst = m.tex && nw_be.copy.tex && m.tex->index == nw_be.copy.tex ? m.tex : nw_be_dst();
#endif
    }
    NwVuTexture clut;
    const NwGpuTex *tex = c->mtl != NW_MTL_NONE ? p->mtls[c->mtl].tex : NULL;
    if (c->clut && c->clut->gl.clut && tex && m.tex == &tex->gl &&
        nw_vu_texture_index((NwVuTexture *)&tex->gl, &tex->tex)) {
        clut = *m.tex;
        clut.rgba = 0;
        clut.clut = c->clut->gl.clut;
        m.tex = &clut;
    }
#ifdef NW_GL21
    if (c->clut && c->mtl != NW_MTL_NONE && p->mtls[c->mtl].tex) {
        m.tex = nw_be_reclut(p->mtls[c->mtl].tex, c->clut);
    }
#endif
    NwMtlPass pass[2];
#ifdef NW_GL21
    glBindVertexArray(flakes ? nw_be_flakes.vao : nw_be.verts_vao);
#else
    glBindVertexArray(nw_be.verts_vao);
#endif
    uint32_t n = nw_vu_use(program, &o, &m, pass);
    if (c->stencil == NW_STENCIL_SHADOWED) {
        glEnable(GL_STENCIL_TEST);
        glStencilFunc(GL_LEQUAL, 0x80, 0xFF);
        glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    } else if (c->stencil) {
        glEnable(GL_STENCIL_TEST);
        glStencilFunc(GL_ALWAYS, 0, 0xFF);
        glStencilOp(GL_KEEP, GL_KEEP, c->stencil > 0 ? GL_INCR_WRAP : GL_DECR_WRAP);
        nw_vu_pass(&m, &pass[0]);
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        glDepthMask(GL_FALSE);
        nw_vu_dirty();
        glDrawArrays(GL_TRIANGLES, (GLint)c->first, (GLsizei)c->count);
        glDisable(GL_STENCIL_TEST);
        return;
    }
    for (uint32_t k = 0; k < n; k++) {
        nw_vu_pass(&m, &pass[k]);
#ifdef NW_GL21
        if (flakes) {
            nw_be_flakes_draw(flakes);
            continue;
        }
#endif
        glDrawArrays(GL_TRIANGLES, (GLint)c->first, (GLsizei)c->count);
    }
    glDisable(GL_STENCIL_TEST);
}

/* Retail's NuLgtHSurf[1]: back buffer Z squeezed to the volumes' width, stencil 0x7F as retail's 0x7F sprites. */
static void nw_be_volumes(const NwCmd *c)
{
    NwBeSurf *back = NULL, *s = nw_be.target;
    for (uint32_t i = 0; i < nw_be.nsurf && !back; i++) {
        back = nw_be.surf[i].addr == NW_SURF_BACK ? &nw_be.surf[i] : NULL;
    }
    if (back && back != s && !s->ms) { /* a scaling blit neither reads nor writes multisampled buffers */
        nw_be_resolve(back);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, back->fbo);
        glBlitFramebuffer(0, (back->th - nw_be.shown_h) * back->n, nw_be.shown_w * back->n, back->th * back->n, 0,
                          (s->th - nw_be.height) * s->n, c->volumes.width * s->n, s->th * s->n, GL_DEPTH_BUFFER_BIT,
                          GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER, s->fbo);
    }
    glStencilMask(0xFF);
    glClearStencil(0x7F);
    glClear(GL_STENCIL_BUFFER_BIT);
}

/* Corners in GS units before the divide, texel coordinates in 1/16 of the texture's level 0. */
static void nw_be_particles(const NwPacket *p, const NwCmd *c)
{
    _Static_assert(sizeof(NwPtlList) == 132 * 16, "NwPtlList is VU 0x3C-0xBF");
    NwVuObject o;
    nw_be_object(p, c, NW_VU_PTL, &o);
    o.sprite[0] = 1.0f / (8.0f * (float)nw_be.width);
    o.sprite[1] = -1.0f / (8.0f * (float)nw_be.height);
    NwVuMaterial m = nw_be_material(p, c, false);
    const NwGpuTex *tex = c->mtl != NW_MTL_NONE ? p->mtls[c->mtl].tex : NULL;
    if (tex && tex->tex.nlevels) {
        o.sprite[2] = 1.0f / (16.0f * (float)tex->tex.levels[0].width);
        o.sprite[3] = 1.0f / (16.0f * (float)tex->tex.levels[0].height);
    }
    NwMtlPass pass[2];
    glBindVertexArray(nw_be.ptl_vao);
    glBindBuffer(GL_ARRAY_BUFFER, nw_be.ptl_vbo);
    nw_vu_ptl_attribs((size_t)c->first * sizeof(NwPtl));
    NwVuProgram program = nw_vu_particle_program(m.tex, &m.state);
    uint32_t n = nw_vu_use(program, &o, &m, pass);
    nw_vu_ptl((const uint32_t(*)[4])&p->ptllists[c->ptllist]);
    for (uint32_t k = 0; k < n; k++) {
        nw_vu_pass(&m, &pass[k]);
        glDrawArraysInstanced(GL_TRIANGLES, 0, 6, (GLsizei)c->count);
    }
}

static bool nw_be_inverse(const float m[16], float out[16])
{
    float inv[16];
    inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] +
             m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
    inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] -
             m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] +
             m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] -
              m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
    inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] -
             m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] +
             m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] -
             m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] +
              m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
    inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] +
             m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
    inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] -
             m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] +
              m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] -
              m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
    inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] -
             m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] +
             m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
    inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] -
              m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] +
              m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
    float det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
    if (det == 0.0f) {
        return false;
    }
    for (int i = 0; i < 16; i++) {
        out[i] = inv[i] / det;
    }
    return true;
}

static void nw_be_unproject(const float inv[16], float x, float y, float z, float w, float out[4])
{
    for (int c = 0; c < 4; c++) {
        out[c] = x * inv[c] + y * inv[4 + c] + z * inv[8 + c] + w * inv[12 + c];
    }
}

static void nw_be_unit(float v[3])
{
    float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    for (int i = 0; l > 0.0f && i < 3; i++) {
        v[i] /= l;
    }
}

/* Menus and the HUD draw under the identity camera (DrawPanel's pNuCam). */
static bool nw_be_panel_view(const NwView *v)
{
    for (int i = 0; i < 16; i++) {
        if (SDL_fabsf(v->cam[i] - (i % 5 == 0 ? 1.0f : 0.0f)) > 1e-4f) {
            return false;
        }
    }
    return true;
}

/* The target as the first gem since the last flush found it. */
static GLuint nw_be_gem_backdrop(void)
{
    if (nw_be.copy_of != nw_be.target || nw_be.copy_run != nw_be.runs) {
        nw_be_dst();
    }
    return nw_be.copy.tex;
}

/* False when the view gives no eye: draw it as the PS2. */
static bool nw_be_gem(const NwPacket *p, const NwCmd *c, NwVuProgram program, const NwGemInfo *gem, GLsizei count,
                      const void *first)
{
    NwVuGem g;
    memset(&g, 0, sizeof(g));
    nw_be_screen(&p->views[c->view], nw_be.width, nw_be.height, g.vp);
    float inv[16], e[4], a[4], b[4];
    if (!nw_be_inverse(g.vp, inv)) {
        return false;
    }
    /* The eye maps to w 0 on the axis; right and up from the screen's centre at some depth. */
    nw_be_unproject(inv, 0.0f, 0.0f, 1.0f, 0.0f, e);
    nw_be_unproject(inv, 0.0f, 0.0f, 0.5f, 1.0f, a);
    if (SDL_fabsf(e[3]) < 1e-12f || SDL_fabsf(a[3]) < 1e-12f) {
        return false;
    }
    float centre[3];
    for (int i = 0; i < 3; i++) {
        g.eye[i] = e[i] / e[3];
        centre[i] = a[i] / a[3];
        g.cam[6 + i] = centre[i] - g.eye[i];
    }
    for (int axis = 0; axis < 2; axis++) {
        nw_be_unproject(inv, axis ? 0.0f : 0.5f, axis ? 0.5f : 0.0f, 0.5f, 1.0f, b);
        for (int i = 0; i < 3; i++) {
            g.cam[axis * 3 + i] = b[i] / b[3] - centre[i];
        }
    }
    for (int axis = 0; axis < 3; axis++) {
        nw_be_unit(g.cam + axis * 3);
    }
    memcpy(g.world, c->local, sizeof(g.world));
    memcpy(g.tint, gem->tint, sizeof(g.tint));
    g.kind = gem->kind;
    g.role = gem->role;
    g.panel = nw_be_panel_view(&p->views[c->view]);
    const NwBeSurf *t = nw_be.target; /* nw_be_bind's viewport */
    const int viewport[4] = { 0, (t->th - nw_be.height) * t->n, nw_be.width * t->n, nw_be.height * t->n };
    memcpy(g.viewport, viewport, sizeof(g.viewport));

    GLuint backdrop = nw_be_gem_backdrop();
    NwVuObject o;
    nw_be_object(p, c, program, &o);
    NwVuMaterial m = nw_be_material(p, c, false);
    m.state.abe = false;
    NwMtlPass pass[2];
    nw_vu_use(program, &o, &m, pass);
    nw_vu_gem(&g);
    glDepthFunc(GL_LEQUAL);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);
    nw_vu_dirty();
    nw_vu_unit(8, backdrop);
    if (program == NW_VU_SKNGEM) {
        const NwGpuSkin *s = c->skin;
        nw_vu_skin(c->first, c->weights, s->deltas.tex ? c->nweights : 0);
        if (s->deltas.tex) {
            nw_vu_texels_bind(&s->deltas, NW_VU_DELTAS);
        }
    }
    glDrawElements(GL_TRIANGLES, count, GL_UNSIGNED_INT, first);
    return true;
}

static NwGemRole nw_be_gem_of(const NwPacket *p, const NwCmd *c, NwGemInfo *gem)
{
    if (!nw_be.opts.gems || c->mtl == NW_MTL_NONE) {
        return NW_GEM_KEEP;
    }
    *gem = p->mtls[c->mtl].gem;
    return gem->kind == NW_GEM_NONE ? NW_GEM_KEEP : (NwGemRole)gem->role;
}

/* The PS2 sorts the world's gems ahead of what lies behind them, which their stone would then not see. */
static bool nw_be_gem_hold(const NwPacket *p, const NwCmd *c)
{
    if (nw_be.flushing || !nw_be.opts.gems || c->mtl == NW_MTL_NONE || p->mtls[c->mtl].gem.kind == NW_GEM_NONE ||
        nw_be.nheld == SDL_arraysize(nw_be.held) || nw_be_panel_view(&p->views[c->view])) {
        return false;
    }
    nw_be.held[nw_be.nheld++] = (uint32_t)(c - p->cmds);
    return true;
}

static void nw_be_draw(const NwPacket *p, const NwCmd *c);
static void nw_be_skin(const NwPacket *p, const NwCmd *c);

/* Held gems over one scene copy, before c: a target change, clear, shadows' Z or identity camera; NULL: run end. */
static void nw_be_gems_flush(const NwPacket *p, const NwCmd *c)
{
    if (!nw_be.nheld) {
        return;
    }
    if (c) {
        switch (c->op) {
        case NW_CMD_TARGET:
        case NW_CMD_CLEAR:
        case NW_CMD_RECT:
        case NW_CMD_VOLUMES:
            break;
        case NW_CMD_WAVES:
            return;
        default:
            if (!nw_be_panel_view(&p->views[c->view])) {
                return;
            }
        }
    }
    nw_be.copy_of = NULL;
    nw_be.flushing = true;
    for (uint32_t i = 0; i < nw_be.nheld; i++) {
        const NwCmd *h = &p->cmds[nw_be.held[i]];
        if (h->op == NW_CMD_SKIN) {
            nw_be_skin(p, h);
        } else {
            nw_be_draw(p, h);
        }
    }
    nw_be.flushing = false;
    nw_be.nheld = 0;
    nw_be.copy_of = NULL;
}

/* An OT batch draws its triangles in the packet's order through the packet's index buffer. */
static void nw_be_draw(const NwPacket *p, const NwCmd *c)
{
    const NwGpuMesh *mesh = c->mesh;
    const NwVuProg *mpg = c->mpg;
    NwVuProgram program = nw_vu_program(mpg ? mpg->name : NULL);
    if (!mesh || !mesh->vao) {
        return;
    }
    if (program == NW_VU_PROGRAMS) {
        nw_be_undrawn(mpg, false);
        return;
    }
#ifdef NW_GL21
    if (!nw_vu21_draws(program)) {
        return;
    }
#endif
    NwGemInfo gem;
    NwGemRole role = nw_be_gem_of(p, c, &gem);
    if (role == NW_GEM_HIDE || nw_be_gem_hold(p, c)) {
        return;
    }
    if (role != NW_GEM_KEEP) {
        bool ot = c->op == NW_CMD_DRAW_OT;
        glBindVertexArray(mesh->vao);
        if (ot) {
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, nw_be.ot_ibo);
        }
        bool drawn = nw_be_gem(p, c, NW_VU_GEM, &gem, ot ? (GLsizei)c->count : (GLsizei)(mesh->mesh.ntris * 3),
                               ot ? (const void *)(uintptr_t)(c->first * sizeof(uint32_t)) : NULL);
        if (ot) {
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh->ibo);
        }
        if (drawn) {
            return;
        }
    }
    NwVuObject o;
    nw_be_object(p, c, program, &o);
    NwVuMaterial m = nw_be_material(p, c, mesh->mesh.uvrow);
    /* MSAA extrapolates at edges */
    m.alphas = !nw_be.samples || mesh->alphas[0] == mesh->alphas[1] ? mesh->alphas : NULL;
#ifdef NW_GL21
    if (c->op == NW_CMD_DRAW) {
        NwMtlPass pass[2];
        if (nw_batch_mesh_put((NwGpuMesh *)mesh) && program != NW_VU_WATER && program != NW_VU_WATERUV) {
            m.box = mesh->box;
            m.alpha_min = mesh->alpha_min;
        }
        uint32_t n = nw_vu_use(program, &o, &m, pass), k = 0;
        for (; k < n; k++) {
            nw_vu_pass(&m, &pass[k]);
            if (!nw_batch_mesh_draw((NwGpuMesh *)mesh)) {
                break;
            }
        }
        if (k == n) {
            return;
        }
    }
#endif
    glBindVertexArray(mesh->vao);
    if (c->op == NW_CMD_DRAW_OT) {
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, nw_be.ot_ibo);
        nw_be_passes(program, &o, &m, (GLsizei)c->count, (const void *)(uintptr_t)(c->first * sizeof(uint32_t)));
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh->ibo);
    } else {
        nw_be_passes(program, &o, &m, (GLsizei)(mesh->mesh.ntris * 3), NULL);
    }
}

static void nw_be_skin(const NwPacket *p, const NwCmd *c)
{
    const NwGpuSkin *s = c->skin;
    const NwVuProg *mpg = c->mpg;
    NwVuProgram program = nw_vu_skin_program(mpg ? mpg->name : NULL);
    if (!s || !s->vao || c->first + c->count > p->njoints || c->weights + c->nweights > p->nweights) {
        return;
    }
    if (program == NW_VU_PROGRAMS) {
        nw_be_undrawn(mpg, true);
        return;
    }
    NwGemInfo gem;
    NwGemRole role = nw_be_gem_of(p, c, &gem);
    if (role == NW_GEM_HIDE || nw_be_gem_hold(p, c)) {
        return;
    }
    if (role != NW_GEM_KEEP) {
        glBindVertexArray(s->vao);
        if (nw_be_gem(p, c, NW_VU_SKNGEM, &gem, (GLsizei)(s->skin.ntris * 3), NULL)) {
            return;
        }
    }
    NwVuObject o;
    nw_be_object(p, c, program, &o);
    NwVuMaterial m = nw_be_material(p, c, false);
    NwMtlPass pass[2];
#ifdef NW_GL21
    if (!nw_vu21_draws(program) || nw_be.pose[c - p->cmds] == UINT32_MAX) {
        return;
    }
    m.box = nw_be.posebox[c - p->cmds];
    uint32_t np = nw_vu_use(program, &o, &m, pass), at = 0;
    nw_batch_skin_bind(nw_be.pose_vbo);
    for (; at < np; at++) {
        nw_vu_pass(&m, &pass[at]);
        if (!nw_batch_skin_draw((NwGpuSkin *)s, nw_be.pose[c - p->cmds])) {
            break;
        }
    }
    if (at == np) {
        return;
    }
#endif
    glBindVertexArray(s->vao);
#ifdef NW_GL21
    glBindBuffer(GL_ARRAY_BUFFER, nw_be.pose_vbo);
    nw_vu21_skin_attribs((size_t)nw_be.pose[c - p->cmds] * sizeof(NwVu21SkinVertex));
#endif
    uint32_t n = nw_vu_use(program, &o, &m, pass);
    nw_vu_skin(c->first, c->weights, s->deltas.tex ? c->nweights : 0);
    if (s->deltas.tex) {
        nw_vu_texels_bind(&s->deltas, NW_VU_DELTAS);
    }
    for (uint32_t k = 0; k < n; k++) {
        nw_vu_pass(&m, &pass[k]);
        glDrawElements(GL_TRIANGLES, (GLsizei)(s->skin.ntris * 3), GL_UNSIGNED_INT, NULL);
    }
}

static void nw_be_pool(const NwPacket *p)
{
    if (p->nweights) {
        nw_vu_texels(&nw_be.weights, NW_VU_WEIGHTS, p->weights, p->nweights, true);
    }
    if (p->njoints) {
        nw_vu_texels(&nw_be.pool, NW_VU_POOL, p->joints[0], p->njoints * 4, true);
    }
}

/* faceon: corner sizes in GS units scaled by VU 0x16; facey: along VF15, the camera's right in local space. */
static void nw_be_sprites(const NwPacket *p, const NwCmd *c)
{
    const NwGpuSprites *s = c->sprites;
    if (!s || !s->vao) {
        return;
    }
    const NwView *v = &p->views[c->view];
    float screen[16];
    nw_be_screen(v, nw_be.width, nw_be.height, screen);
    NwVuObject o;
    nw_vu1init(&o, c->local, screen);
    if (s->sprites.facey) {
        float len = 0.0f;
        for (int r = 0; r < 3; r++) {
            o.sprite[r] = c->local[r * 4] * v->faceon[0] + c->local[r * 4 + 2] * v->faceon[2];
            len += o.sprite[r] * o.sprite[r];
        }
        for (int r = 0; r < 3; r++) {
            o.sprite[r] /= sqrtf(len);
        }
    } else {
        o.sprite[0] = v->faceon[1] / (8.0f * (float)nw_be.width);
        o.sprite[1] = -v->faceon[3] / (8.0f * (float)nw_be.height);
    }
    NwVuMaterial m = nw_be_material(p, c, false);
    glBindVertexArray(s->vao);
    nw_be_passes(s->sprites.facey ? NW_VU_FACEY : NW_VU_FACEON, &o, &m, (GLsizei)(s->sprites.count * 6), NULL);
}

#ifdef NW_GL21
static uint64_t nw_be_batch_ns, nw_be_batch_verts;
static uint32_t nw_be_batch_n;

static void nw_be_batches(const NwPacket *p)
{
    uint64_t t0 = SDL_GetTicksNS();
    uint32_t batches, draws, verts;
    nw_batches_build(p);
    nw_batches_stats(&batches, &draws, &verts);
    nw_be_batch_ns += SDL_GetTicksNS() - t0;
    nw_be_batch_n += batches + p->ncmds - draws;
    nw_be_batch_verts += verts;
}

/* c, its first command, stands for all of them. */
static void nw_be_batch(const NwPacket *p, const NwCmd *c, const NwBatch *b)
{
    static const float identity[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
    NwVuObject o;
    float screen[16];
    if (!b->nidx) {
        return;
    }
    nw_be_screen(&p->views[c->view], nw_be.width, nw_be.height, screen);
    nw_vu1init(&o, identity, screen);
    NwVuMaterial m = nw_be_material(p, c, c->op == NW_CMD_DRAW && c->mesh->mesh.uvrow);
    if (c->op == NW_CMD_PARTICLES && m.state.afail & 1) { /* what fails is drawn too, only without Z: one pass */
        m.state.ate = false;
        m.state.zmsk = true;
    }
    m.box = b->box;
    m.alpha_min = b->alpha_min;
    NwMtlPass pass[2];
    uint32_t n = nw_vu_use(NW_VU_TRICU, &o, &m, pass);
    for (uint32_t k = 0; k < n; k++) {
        nw_vu_pass(&m, &pass[k]);
        nw_batch_draw(b);
    }
}

static uint64_t nw_be_pose_ns;
static uint32_t nw_be_pose_verts;

/* Into the processor's memory, which the draws that go by the vertices' places read again, and the GPU's. */
static NwVu21SkinVertex *nw_be_posed_to;

static void nw_be_pose(const void *packet, uint32_t i)
{
    const NwPacket *p = packet;
    const NwCmd *c = &p->cmds[i];
    NwVu21SkinVertex *out = nw_be.posed + nw_be.pose[i];
    nw_vu21_pose(out, &c->skin->skin, (const float (*)[16])(p->joints + c->first), p->weights + c->weights,
                 c->skin->skin.ndeltas ? c->nweights : 0);
    float(*box)[3] = nw_be.posebox[i];
    for (int k = 0; k < 3; k++) {
        box[0][k] = 1e30f;
        box[1][k] = -1e30f;
    }
    for (uint32_t v = 0; v < c->skin->skin.nverts; v++) {
        for (int k = 0; k < 3; k++) {
            float x = out[v].pos[k];
            box[0][k] = x < box[0][k] ? x : box[0][k];
            box[1][k] = x > box[1][k] ? x : box[1][k];
        }
    }
    if (nw_be_posed_to) {
        memcpy(nw_be_posed_to + nw_be.pose[i], out, c->skin->skin.nverts * sizeof(*out));
    }
}

/* Every skin of the packet, to be posed into one buffer before the first draw. */
static void nw_be_poses(const NwPacket *p)
{
    uint64_t t0 = SDL_GetTicksNS();
    uint32_t n = 0;
    if (p->ncmds > nw_be.posecap) {
        uint32_t *pose = SDL_realloc(nw_be.pose, p->cmdcap * sizeof(*pose));
        if (!pose) {
            return;
        }
        nw_be.pose = pose;
        float(*box)[2][3] = SDL_realloc(nw_be.posebox, p->cmdcap * sizeof(*box));
        if (!box) {
            return;
        }
        nw_be.posebox = box;
        nw_be.posecap = p->cmdcap;
    }
    for (uint32_t i = 0; i < p->ncmds; i++) {
        const NwCmd *c = &p->cmds[i];
        const NwGpuSkin *s = c->op == NW_CMD_SKIN ? c->skin : NULL;
        nw_be.pose[i] = UINT32_MAX;
        if (s && s->vao && c->first + c->count <= p->njoints && s->skin.maxjoint < c->count &&
            c->weights + c->nweights <= p->nweights) {
            nw_be.pose[i] = n;
            n += s->skin.nverts;
        }
    }
    if (!n) {
        return;
    }
    if (n > nw_be.posevcap) {
        NwVu21SkinVertex *posed = SDL_realloc(nw_be.posed, (size_t)n * 5 / 4 * sizeof(*posed));
        if (!posed) {
            memset(nw_be.pose, 0xFF, p->ncmds * sizeof(*nw_be.pose));
            return;
        }
        nw_be.posed = posed;
        nw_be.posevcap = n * 5 / 4;
    }
    if (!nw_be.pose_vbo) {
        glGenBuffers(1, &nw_be.pose_vbo);
    }
    GLsizeiptr size = (GLsizeiptr)n * (GLsizeiptr)sizeof(*nw_be.posed);
    glBindBuffer(GL_ARRAY_BUFFER, nw_be.pose_vbo);
    glBufferData(GL_ARRAY_BUFFER, size, NULL, GL_STREAM_DRAW);
    nw_be_posed_to = glMapBufferRange(GL_ARRAY_BUFFER, 0, size, GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT);
    for (uint32_t i = 0; i < p->ncmds; i++) {
        if (nw_be.pose[i] != UINT32_MAX) {
            nw_share_add(nw_be_pose, p, i);
        }
    }
    nw_be_pose_ns += SDL_GetTicksNS() - t0;
    nw_be_pose_verts += n;
}
#endif

#ifdef NW_GL21
/* One vertex as vu21.c's programs have it, without its waves. */
typedef struct NwBeSpan {
    float lo[4], hi[4]; /* x and y on the screen, -1 .. 1; s and t */
    bool behind;
} NwBeSpan;

static void nw_be_span(NwBeSpan *a, const NwVuObject *o, const float pos[3], float nx, float ny, float nz)
{
    const float *l = o->lv;
    float w = l[3] * pos[0] + l[7] * pos[1] + l[11] * pos[2] + l[15];
    if (w < 1e-3f) {
        a->behind = true;
        w = 1.0f;
    }
    float v[4] = { (l[0] * pos[0] + l[4] * pos[1] + l[8] * pos[2] + l[12]) / w,
                   (l[1] * pos[0] + l[5] * pos[1] + l[9] * pos[2] + l[13]) / w,
                   o->uv[0][0] * nx + o->uv[0][1] * ny + o->uv[0][2] * nz + o->uv[3][0],
                   o->uv[1][0] * nx + o->uv[1][1] * ny + o->uv[1][2] * nz + o->uv[3][1] };
    for (int k = 0; k < 4; k++) {
        a->lo[k] = v[k] < a->lo[k] ? v[k] : a->lo[k];
        a->hi[k] = v[k] > a->hi[k] ? v[k] : a->hi[k];
    }
}

static NwBeArea nw_be_target_area(void)
{
    const NwBeSurf *s = nw_be.target;
    return (NwBeArea){ 0, nw_be_row(s, s->th - nw_be.height), nw_be_col(s, nw_be.width), nw_be_row(s, s->th) };
}

/* Of a draw into the target, from a surface of the target's size. */
static bool nw_be_glass_areas(const NwPacket *p, const NwCmd *c, const float (*waves)[4], NwBeGlass *g)
{
    const NwVuProg *mpg = c->mpg;
    const char *name = mpg ? mpg->name : NULL;
    NwVuProgram program = c->op == NW_CMD_SKIN ? nw_vu_skin_program(name) : nw_vu_program(name);
    const NwMtlSnap *m = &p->mtls[c->mtl];
    bool water = program == NW_VU_WATER;
    if (program != NW_VU_TRIGLASS && program != NW_VU_SKNGLASS && !(water && waves)) {
        return false;
    }
    NwVuObject o;
    nw_be_object(p, c, program, &o);
    float wave[2][4] = { { 1e30f, 1e30f, 1e30f, 1e30f }, { -1e30f, -1e30f, -1e30f, -1e30f } };
    for (int i = 0; water && i < 32; i++) {
        for (int k = 0; k < 4; k++) {
            wave[0][k] = SDL_min(wave[0][k], waves[i][k]);
            wave[1][k] = SDL_max(wave[1][k], waves[i][k]);
        }
    }
    NwBeSpan a = { { 1e30f, 1e30f, 1e30f, 1e30f }, { -1e30f, -1e30f, -1e30f, -1e30f }, false };
    if (c->op == NW_CMD_SKIN) {
        const NwVu21SkinVertex *v = nw_be.posed + nw_be.pose[g->cmd];
        for (uint32_t i = 0; i < c->skin->skin.nverts; i++) {
            nw_be_span(&a, &o, v[i].pos, v[i].pos[3], v[i].tex[2] / 4096.0f, v[i].tex[3] / 4096.0f);
        }
    } else {
        const NwVifMesh *mesh = &c->mesh->mesh;
        for (uint32_t i = 0; i < mesh->nverts; i++) {
            const NwVifVertex *v = &mesh->verts[i];
            if (water) {
                for (int k = 0; k < 2; k++) {
                    nw_be_span(&a, &o, (const float[3]){ v->pos[0], v->pos[1] + wave[k][3], v->pos[2] }, 0.0f, 0.0f, 0.0f);
                }
                continue;
            }
            nw_be_span(&a, &o, v->pos, v->pos[3], v->tex[2] / 4096.0f, v->tex[3] / 4096.0f);
        }
    }
    float to[2] = { m->vu[0], m->vu[1] };
    if (water) {
        for (int k = 0; k < 2; k++) {
            a.lo[2 + k] = wave[0][k];
            a.hi[2 + k] = wave[1][k];
            to[k] = (m->vu[6 + k] * 8.0f - 32768.0f) * m->vu[4 + k];
        }
    }
    const NwBeSurf *s = nw_be.target;
    NwBeArea all = nw_be_target_area();
    int w = nw_be_col(s, s->tw), h = nw_be_row(s, s->th);
    for (int k = 0; k < 2; k++) {
        a.lo[k] = a.behind || !(a.lo[k] > -1.0f) ? -1.0f : a.lo[k];
        a.hi[k] = a.behind || !(a.hi[k] < 1.0f) ? 1.0f : a.hi[k];
    }
    if (a.lo[0] >= a.hi[0] || a.lo[1] >= a.hi[1]) {
        g->draw = g->read = (NwBeArea){ 0 };
        return true;
    }
    float vw = (float)(all.x1 - all.x0), vh = (float)(all.y1 - all.y0), t[4];
    g->draw.x0 = SDL_max((int)((a.lo[0] + 1.0f) * 0.5f * vw) - 2 + all.x0, all.x0);
    g->draw.x1 = SDL_min((int)((a.hi[0] + 1.0f) * 0.5f * vw) + 3 + all.x0, all.x1);
    g->draw.y0 = SDL_max((int)((a.lo[1] + 1.0f) * 0.5f * vh) - 2 + all.y0, all.y0);
    g->draw.y1 = SDL_min((int)((a.hi[1] + 1.0f) * 0.5f * vh) + 3 + all.y0, all.y1);
    /* u, then v from the top down; frag's y factor is negative */
    t[0] = (a.lo[0] * o.frag[0] + o.frag[2]) * m->vu[4] + a.lo[2] * m->vu[2] + to[0];
    t[1] = (a.hi[0] * o.frag[0] + o.frag[2]) * m->vu[4] + a.hi[2] * m->vu[2] + to[0];
    t[2] = 1.0f - (a.lo[1] * o.frag[1] + o.frag[3]) * m->vu[5] - a.hi[3] * m->vu[2] - to[1];
    t[3] = 1.0f - (a.hi[1] * o.frag[1] + o.frag[3]) * m->vu[5] - a.lo[3] * m->vu[2] - to[1];
    if (!(m->vu[4] >= 0.0f) || !(m->vu[5] >= 0.0f) || !(m->vu[2] >= 0.0f)) {
        return false;
    }
    bool out = !(t[0] >= 0.0f && t[1] <= 1.0f && t[2] >= 0.0f && t[3] <= 1.0f);
    if (out && (m->gs.wms != 1 || m->gs.wmt != 1 || !(t[0] > -1e6f && t[1] < 1e6f && t[2] > -1e6f && t[3] < 1e6f))) {
        return false; /* it wraps around */
    }
    for (int k = 0; k < 4; k++) {
        t[k] = SDL_clamp(t[k], 0.0f, 1.0f);
    }
    /* Whole tiles of 16, which are stored without being loaded first, and some more for the filter and the GPU's own sums. */
    g->read.x0 = SDL_max((int)(t[0] * (float)w) - 4, 0) & ~15;
    g->read.x1 = SDL_min(((int)(t[1] * (float)w) + 5 + 15) & ~15, w);
    g->read.y0 = SDL_max((int)(t[2] * (float)h) - 4, 0) & ~15;
    g->read.y1 = SDL_min(((int)(t[3] * (float)h) + 5 + 15) & ~15, h);
    return true;
}

static void nw_be_glasses(const NwPacket *p)
{
    const NwBeSurf *s = nw_be.target;
    const float(*waves)[4] = NULL;
    bool same = true; /* the target is the size of the back buffer, which is bound now */
    nw_be.nglass = 0;
    for (uint32_t i = 0; i < p->ncmds; i++) {
        const NwCmd *c = &p->cmds[i];
        if (c->op == NW_CMD_TARGET) {
            same = c->target.width == nw_be.width && c->target.height == nw_be.height && c->target.surf.tw == s->tw &&
                   c->target.surf.th == s->th;
        } else if (c->op == NW_CMD_WAVES && c->first < p->nwaves) {
            waves = p->waves[c->first].wave;
        }
        if ((c->op != NW_CMD_DRAW && c->op != NW_CMD_DRAW_OT && c->op != NW_CMD_SKIN && c->op != NW_CMD_VERTS) ||
            c->mtl == NW_MTL_NONE || !p->mtls[c->mtl].surf.addr) {
            continue;
        }
        if (nw_be.nglass == nw_be.glasscap) {
            uint32_t cap = nw_be.glasscap ? nw_be.glasscap * 2 : 64;
            NwBeGlass *glass = SDL_realloc(nw_be.glass, cap * sizeof(*glass));
            if (!glass) {
                nw_be.nglass = 0;
                return;
            }
            nw_be.glass = glass;
            nw_be.glasscap = cap;
        }
        NwBeGlass *g = &nw_be.glass[nw_be.nglass++];
        *g = (NwBeGlass){ .cmd = i, .addr = p->mtls[c->mtl].surf.addr };
        const NwSurf *from = &p->mtls[c->mtl].surf;
        bool drawn = c->op == NW_CMD_SKIN ? c->skin && nw_be.pose[i] != UINT32_MAX
                                          : c->op != NW_CMD_VERTS && c->mesh && c->mesh->vao;
        g->known = same && drawn && (from->addr == NW_SURF_BACK || (from->tw == s->tw && from->th == s->th)) &&
                   nw_be_glass_areas(p, c, waves, g);
    }
}

/* The scissor around what the command covers: false when that is nothing. */
static bool nw_be_glass_begin(uint32_t cmd)
{
    const NwBeGlass *g = nw_be.through = nw_be_glass_of(cmd);
    if (g && g->known) {
        if (nw_be_area_none(&g->draw)) {
            return false;
        }
        glEnable(GL_SCISSOR_TEST);
        glScissor(g->draw.x0, g->draw.y0, g->draw.x1 - g->draw.x0, g->draw.y1 - g->draw.y0);
    }
    return true;
}

static void nw_be_glass_end(void)
{
    if (nw_be.through && nw_be.through->known && !nw_be_area_none(&nw_be.through->draw)) {
        glDisable(GL_SCISSOR_TEST);
    }
    nw_be.through = NULL;
}
#endif

static const NwCmd *nw_be_user(const NwPacket *p, uint32_t i, int32_t addr)
{
    for (; i < p->ncmds; i++) {
        const NwCmd *c = &p->cmds[i];
        if (c->op == NW_CMD_TARGET ? c->target.surf.addr == addr
                                   : c->mtl != NW_MTL_NONE && p->mtls[c->mtl].surf.addr == addr) {
            return c;
        }
    }
    return NULL;
}

#ifndef NW_GL21
/* glass and water copy the frame even out of view */
static uint32_t nw_be_unread(const NwPacket *p, uint32_t i)
{
    const NwCmd *c = &p->cmds[i];
    uint32_t n = 0;
    if (c->op != NW_CMD_TARGET || !c->target.surf.scratch) {
        return 0;
    }
    while (i + 1 + n < p->ncmds && p->cmds[i + 1 + n].op == NW_CMD_RECT) {
        n++;
    }
    const NwCmd *user = nw_be_user(p, i + 1 + n, c->target.surf.addr);
    bool left = i + 1 + n < p->ncmds && p->cmds[i + 1 + n].op == NW_CMD_TARGET;
    return left && (!user || user->op == NW_CMD_TARGET) ? n : 0;
}
#endif

/* Runs once into GS memory, which keeps what it drew; the front buffer is the back buffer as the last run ended. */
static void nw_be_run(const NwPacket *p, NwBeSurf *back)
{
    nw_be.runs++;
    nw_vu_unbound(); /* Dear ImGui's and the uploads' textures */
    if (nw_be_user(p, 0, NW_SURF_FRONT)) {
        nw_be_resolve(back);
        NwBeSurf *front = nw_be_surf(NW_SURF_FRONT, back->tw, back->th);
        if (front) {
            glBindFramebuffer(GL_READ_FRAMEBUFFER, back->fbo);
            glBlitFramebuffer(0, 0, nw_be_col(back, back->tw), nw_be_row(back, back->th), 0, 0,
                              nw_be_col(front, front->tw), nw_be_row(front, front->th), GL_COLOR_BUFFER_BIT, GL_NEAREST);
        }
    }
    back->ms = nw_be.samples > 1;
    if (back->ms) {
        nw_be_ms(back, NULL);
    } else {
        nw_be_resolve(back);
        nw_be_ms_free(back);
    }
    nw_be_bind(back, nw_be.shown_w, nw_be.shown_h);
    nw_be.alpha = true;
    nw_vu_alpha_writes(true);
    glEnable(GL_DEPTH_TEST);
    nw_gl_wireframe(nw_be.wireframe);
    nw_crash_phase("upload the frame's rects, verts, particles and palettes", 0, 0);
    nw_be_rects(p);
    nw_be_verts(p);
#ifdef NW_GL21
    nw_be_poses(p);
    nw_be_flakes_find(p);
    nw_be_batches(p);
    nw_share_run(); /* what the batches' own did not take */
    if (nw_be_posed_to) {
        glBindBuffer(GL_ARRAY_BUFFER, nw_be.pose_vbo);
        glUnmapBuffer(GL_ARRAY_BUFFER);
        nw_be_posed_to = NULL;
    }
    if (nw_be_flakes.to) {
        glBindBuffer(GL_ARRAY_BUFFER, nw_be_flakes.vbo);
        glUnmapBuffer(GL_ARRAY_BUFFER);
        nw_be_flakes.to = NULL;
    }
    nw_be_fog_find(p);
    nw_be_glasses(p);
#else
    nw_be_ptls(p);
    nw_be_pool(p);
#endif
    if (p->nidx) {
        if (!nw_be.ot_ibo) {
            glGenBuffers(1, &nw_be.ot_ibo);
        }
        glBindVertexArray(0);
        glBindBuffer(NW_BE_OT_UPLOAD, nw_be.ot_ibo);
        glBufferData(NW_BE_OT_UPLOAD, (GLsizeiptr)p->nidx * (GLsizeiptr)sizeof(uint32_t), p->idx,
                     GL_STREAM_DRAW);
    }
#ifndef NW_GL21
    nw_be_silhouettes(p);
#endif
    if (nw_be.nsil) {
        nw_be_bind(back, nw_be.shown_w, nw_be.shown_h);
        glEnable(GL_DEPTH_TEST);
        nw_gl_wireframe(nw_be.wireframe);
    }
    nw_vu_dirty();
    uint32_t rects = 0;
    nw_be.nheld = 0;
#ifdef NW_GL21
    NwBeArea fill;
    bool filling = false;
#endif
    for (uint32_t i = 0; i < p->ncmds; i++) {
        const NwCmd *c = &p->cmds[i];
#ifndef NW_GL21
        uint32_t unread = nw_be_unread(p, i);
        if (unread) {
            rects += unread;
            i += unread;
            continue;
        }
#endif
        nw_crash_phase(c->op <= NW_CMD_WAVES ? nw_be_cmd_names[c->op] : "command", i, p->ncmds);
        nw_be_gems_flush(p, c);
#ifdef NW_GL21
        for (uint32_t end; c->op == NW_CMD_TARGET && (end = nw_be_unread(p, i)) != i; c = &p->cmds[i]) {
            for (; i < end; i++) {
                rects += p->cmds[i].op == NW_CMD_RECT;
            }
        }
        if (c->op == NW_CMD_TARGET && nw_be.target == back && c->target.surf.addr == NW_SURF_BACK &&
            c->target.width == nw_be.width && c->target.height == nw_be.height && c->target.surf.tcc == nw_be.alpha) {
            continue;
        }
        nw_be_fog_at(i);
        const NwBatch *batch = nw_batch_of(i);
        if (batch) {
            if (batch->first == i) {
                nw_be_batch(p, c, batch);
            }
            continue;
        }
        if (!nw_be_glass_begin(i)) {
            continue;
        }
#endif
        switch (c->op) {
        case NW_CMD_DRAW:
        case NW_CMD_DRAW_OT:
            nw_be_draw(p, c);
            break;
        case NW_CMD_CLEAR:
            nw_be_clear(p, c);
            break;
        case NW_CMD_RECT:
#ifdef NW_GL21
            if (filling) {
                if (!nw_be_area_none(&fill)) {
                    glEnable(GL_SCISSOR_TEST);
                    glScissor(fill.x0, fill.y0, fill.x1 - fill.x0, fill.y1 - fill.y0);
                    nw_be_rect(p, c, rects);
                    glDisable(GL_SCISSOR_TEST);
                }
                rects++;
                break;
            }
#endif
            nw_be_rect(p, c, rects++);
            break;
        case NW_CMD_SPRITES:
            nw_be_sprites(p, c);
            break;
        case NW_CMD_TARGET:
            nw_be_target(c);
#ifdef NW_GL21
            filling = nw_be_fill(p, i, &fill);
#endif
            break;
        case NW_CMD_SKIN:
            nw_be_skin(p, c);
            break;
        case NW_CMD_VERTS:
            nw_be_tris(p, c);
            break;
        case NW_CMD_PARTICLES:
#ifndef NW_GL21
            nw_be_particles(p, c);
#endif
            break;
        case NW_CMD_VOLUMES:
#ifndef NW_GL21
            nw_be_volumes(c);
#endif
            break;
        case NW_CMD_WAVES:
            if (c->first < p->nwaves) {
                nw_vu_waves(p->waves[c->first].wave);
            }
            break;
        }
#ifdef NW_GL21
        nw_be_glass_end();
#endif
    }
#ifdef NW_GL21
    nw_vu21_fog(NW_VU21_FOG_NONE);
    nw_vu21_end();
#endif
    nw_be_gems_flush(p, NULL);
    nw_gl_wireframe(false);
    nw_be_resolve(back);
    nw_be.drawn = p->seq;
}

/* Ps2TxValToPowerOfTwo: the exponent of the power of two at or above n. */
static int nw_be_log2(int n)
{
    int shift = 0;
    while ((1 << shift) < n) {
        shift++;
    }
    return shift;
}

void nw_backend_set_options(const NwRenderOptions *o)
{
    nw_be.opts = *o;
#ifdef NW_GL21
    nw_be.opts.gems = false;
    nw_be.opts.msaa = 0;
#endif
    nw_vu_filter(o->filter);
}

int nw_backend_scale(void)
{
    return nw_be.scale;
}

int nw_backend_msaa(void)
{
    return nw_be.samples;
}

static int nw_be_samples(void)
{
    int n = 1;
    while (n * 2 <= nw_be.opts.msaa && n * 2 <= nw_be.max_samples) {
        n *= 2;
    }
    return n > 1 ? n : 0;
}

/* Auto (scale 0) is the least that covers h window rows with bh GS rows. */
static int nw_be_scale(int h, int bh, int tw, int th)
{
    int n = nw_be.opts.scale ? nw_be.opts.scale : SDL_min((h + bh - 1) / bh, NW_BACKEND_SCALE_AUTO);
    n = SDL_clamp(n, 1, NW_BACKEND_SCALE_MAX);
    while (n > 1 && (tw * n > nw_be.max_tex || th * n > nw_be.max_tex)) {
        n--;
    }
    return n;
}

/* Shrinking more than 2x reads a mip level at least the window's size, as glGenerateMipmap averages.*/
#ifdef NW_GL21
/* At scale 1 the frame is drawn at the 360 or so rows that the picture has as whole square pixels, 2 x 2 at 1280 x 720:
 * the GS's own 854 x 256 would be 1.5 x 2.8, some of its rows and columns twice as large as others. NW_PIXEL=0: the GS's. */
static void nw_be_whole(int w, int h, int bw, int bh, int tw, int th)
{
    static int on = -1;
    if (on < 0) {
        const char *e = SDL_getenv("NW_PIXEL");
        on = !e || SDL_strcmp(e, "0") != 0;
    }
    int k = SDL_max((h + 180) / 360, 1);
    if (on && nw_be.scale == 1 && w >= bw / 2 && h >= bh) {
        nw_be.nx = SDL_roundf((float)tw * (float)(w / k) / (float)bw) / (float)tw;
        nw_be.ny = SDL_roundf((float)th * (float)(h / k) / (float)bh) / (float)th;
    }
}
#endif

static void nw_be_present(NwBeSurf *back, int bw, int bh, int x, int y, int w, int h)
{
    int n = back->n, level = 0;
    nw_be_resolve(back);
    while (level < 12 && (bw * n) >> (level + 1) >= w && (bh * n) >> (level + 1) >= h) {
        level++;
    }
#ifdef NW_GL21
    int cols = nw_be_col(back, bw), rows = nw_be_row(back, back->th) - nw_be_row(back, back->th - bh);
    GLint filter = w % cols || h % rows ? GL_LINEAR : GL_NEAREST; /* whole pixels stay sharp */
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(x, y, w, h);
    nw_vu_unbound();
    nw_vu_unit(0, back->tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glUseProgram(nw_be.present_prog);
    glUniform4f(nw_be.present_rect, 0.0f, 1.0f - (float)rows / (float)nw_be_row(back, back->th),
                (float)cols / (float)nw_be_col(back, back->tw), 1.0f);
    glBindVertexArray(nw_be.present_vao);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    return;
#endif
    glActiveTexture(GL_TEXTURE0 + 2);
    glBindTexture(GL_TEXTURE_2D, back->tex);
    if (level) {
        glGenerateMipmap(GL_TEXTURE_2D);
    }
    glActiveTexture(GL_TEXTURE0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(x, y, w, h);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glUseProgram(nw_be.present_prog);
    glUniform4f(nw_be.present_rect, 0.0f, (float)(((back->th - bh) * n) >> level), (float)((bw * n) >> level),
                (float)((back->th * n) >> level));
    glUniform1i(nw_be.present_level, level);
    glBindVertexArray(nw_be.present_vao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

#ifdef NW_GL21
/* NW_UNSHOWN=1: frames are finished but not shown, to measure past the display's rate. */
bool nw_backend_unshown(void)
{
    static int on = -1;
    if (on < 0) {
        on = SDL_getenv("NW_UNSHOWN") != NULL;
    }
    return on;
}

/* NW_PERF=file: a line every five seconds. own: this thread's time in here, without the swap that waits for the GPU. */
static void nw_be_perf(const NwPacket *p, uint64_t entered)
{
    static FILE *out;
    static bool asked;
    static uint64_t since, last, own, gpu, worst, seq;
    static uint32_t frames, packets, cmds, late, steps, made;
    extern int FRAMES; /* the vblanks the game's step makes up for */
    if (!asked) {
        const char *path = SDL_getenv("NW_PERF");
        out = path ? fopen(path, "w") : NULL;
        asked = true;
    }
    if (!out) {
        return;
    }
    uint64_t now = SDL_GetTicksNS();
    if (last && entered - last > worst) {
        worst = entered - last;
    }
    late += last && entered - last > 34 * SDL_NS_PER_MS;
    last = entered;
    own += now - entered;
    if (nw_backend_unshown()) { /* the GPU's part alone, without the display's wait */
        glFinish();
        gpu += SDL_GetTicksNS() - now;
    }
    frames++;
    if (p && p->seq != seq) {
        made += seq ? (uint32_t)(p->seq - seq) : 1; /* with those no frame showed */
        steps += (uint32_t)(seq ? p->seq - seq : 1) * (uint32_t)FRAMES;
        seq = p->seq;
        packets++;
        cmds += p->ncmds;
    }
    if (!since) {
        since = now;
    } else if (now - since >= 5 * SDL_NS_PER_SECOND) {
        double s = (double)(now - since) / 1e9;
        fprintf(out, "%6.1f fps  %6.1f jogo/s  veloc %3.0f%%  %5.1f ms cpu/quadro  %5.1f ms gpu  pior %5.1f ms  %u acima de 34 ms  %u cmds  pose %.2f ms %u verts  lotes %.2f ms %u desenhos %u verts  som falhou %d\n",
                frames / s, made / s, 100.0 * steps / (60.0 * s), (double)own / 1e6 / frames, (double)gpu / 1e6 / frames, (double)worst / 1e6, late,
                packets ? cmds / packets : 0, (double)nw_be_pose_ns / 1e6 / SDL_max(packets, 1),
                nw_be_pose_verts / SDL_max(packets, 1), (double)nw_be_batch_ns / 1e6 / SDL_max(packets, 1),
                nw_be_batch_n / SDL_max(packets, 1), (uint32_t)(nw_be_batch_verts / SDL_max(packets, 1)),
                nw_audio_starved());
        nw_be_batch_ns = nw_be_batch_verts = 0;
        nw_be_batch_n = 0;
        nw_be_pose_ns = 0;
        nw_be_pose_verts = 0;
        fflush(out);
        since = now;
        own = gpu = worst = 0;
        frames = packets = cmds = late = steps = made = 0;
    }
}
#endif

const NwPacket *nw_backend_frame(int width, int height, double now)
{
#ifdef NW_GL21
    uint64_t entered = SDL_GetTicksNS();
#endif
    const NwPacket *prev;
    const NwPacket *p = nw_packet_take_pair(&prev);
    const NwPacket *run = p;
    float t = 1.0f;
    if (p && now >= 0.0 && nw_interp_redraws(p)) {
        t = nw_interp_t(prev, p, now);
        run = nw_interp_blend(prev, p, t);
    }
    uint32_t njobs = nw_gpu_take(p ? p->seq : 0, &nw_be.jobs, &nw_be.jobcap);
    for (uint32_t i = 0; i < njobs; i++) {
        NwGpuOp op = nw_be.jobs[i].op;
        nw_crash_phase(op <= NW_GPU_FREE_HOST ? nw_be_job_names[op] : "job", i, njobs);
        nw_be_job(&nw_be.jobs[i]);
    }
    /* The back buffer at the size of the packet's first back-buffer target, 640 x 512 before one. */
    int bw = nw_be.shown_w ? nw_be.shown_w : 640, bh = nw_be.shown_h ? nw_be.shown_h : 512;
    for (uint32_t i = 0; p && i < p->ncmds; i++) {
        if (p->cmds[i].op == NW_CMD_TARGET && p->cmds[i].target.surf.addr == NW_SURF_BACK) {
            bw = p->cmds[i].target.width;
            bh = p->cmds[i].target.height;
            break;
        }
    }
    nw_be.shown_w = bw;
    nw_be.shown_h = bh;

    /* The PS2 shows 640 pixels across at 4:3 whatever the height; within 1% of the window's aspect it fills it. */
    float aspect = 4.0f / 3.0f * (float)bw / 640.0f;
    int w = width, h = height;
    if (h > 0 && SDL_fabsf((float)w / (float)h - aspect) > 0.01f * aspect) {
        if ((float)w > (float)h * aspect) {
            w = (int)((float)h * aspect + 0.5f);
        } else {
            h = (int)((float)w / aspect + 0.5f);
        }
    }
    int tw = 1 << nw_be_log2(bw), th = 1 << nw_be_log2(bh);
    nw_be.scale = nw_be_scale(h, bh, tw, th);
    nw_be.nx = nw_be.ny = (float)nw_be.scale;
#ifdef NW_GL21
    nw_be_whole(w, h, bw, bh, tw, th);
#endif
    nw_be.samples = nw_be_samples();
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE); /* the last pass's masks, which glClear honours */
    glDepthMask(GL_TRUE);
    NwBeSurf *back = nw_be_surf(NW_SURF_BACK, tw, th);
    if (back && p && (p->seq != nw_be.drawn || t != nw_be.drawn_t)) {
        nw_be_run(run, back);
        nw_be.drawn_t = t;
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glDepthMask(GL_TRUE);
    }
    nw_crash_phase("present", 0, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, width, height);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (back) {
        nw_be_present(back, bw, bh, (width - w) / 2, (height - h) / 2, w, h);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (nw_be.runs && !nw_be.checked) {
        GLenum e = glGetError();
        if (e != GL_NO_ERROR) {
            nw_log_error(NW_LOG_GL, "OpenGL error 0x%04X by the first frame", e);
        }
        nw_be.checked = true;
    }
    nw_crash_phase("between frames", 0, 0);
#ifdef NW_GL21
    nw_be_perf(p && nw_be.drawn == p->seq ? p : NULL, entered);
#endif
    return p;
}
