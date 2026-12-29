/* gfx/vu.h for OpenGL 2.1 (NUWORLD_GL21): the Mali-450, whose fragment stage has 16-bit floats and no integers, and whose
 * vertex stage reads no textures. In place of the one program that is the GS's texture unit there is a small program per
 * draw state: the GPU filters, wraps and blends, and the palettes are applied when a texture is uploaded.
 * Skins are posed on the processor (nw_vu21_pose), particles made there (batch21.c), and the fog is each draw's own, not
 * a pass over the frame's Z (nw_vu21_fog). Not drawn: spot lights, heat haze, stencil shadows, the port's own gems. */
#include "gfx/vu.h"

#include <string.h>

#include <SDL3/SDL.h>

#include "gfx/gl.h"
#include "gfx/vif.h"
#include "platform/log.h"

/* v_col carries every scale, so that the fragment program is one product. GS alpha 0x80 is 1.0 in the frame.
 * The varyings are whole vec4s: Mesa packs smaller ones across each other, and Lima's compiler then takes an instruction
 * for each half where one loads, samples, multiplies and adds. */
static const char nw_vu21_vs[] =
    "attribute vec4 a_pos;\n" /* x, y, z, the normal's x */
    "attribute vec4 a_tex;\n" /* u, v x4096, the normal's y, z x4096 */
    "attribute vec4 a_col;\n"
    "uniform mat4 u_lv;\n"
    "uniform vec4 u_diffuse;\n"
    "uniform vec4 u_ambient;\n"
    "uniform vec4 u_lightdir[3];\n"
    "uniform vec4 u_lightcol[3];\n"
    "uniform vec4 u_uvoff;\n"
    "uniform vec4 u_sprite;\n"
    "uniform vec4 u_uv[4];\n"
    "uniform vec4 u_vu[2];\n"
    "uniform float u_none;\n" /* never set, so 0: a constant would be packed away, and the colours split over the gap */
    "uniform vec4 u_scale;\n" /* the colour's, the alpha's, the v's offset and factor (a surface is upside down) */
    "#define SCREEN (PROGRAM == WATER || PROGRAM == TRIGLASS || PROGRAM == SKNGLASS)\n"
    "#define NORMALUV (PROGRAM == TRIXUV || PROGRAM == SKINXUV || PROGRAM == TRIGLASS || PROGRAM == SKNGLASS)\n"
    "#if SCREEN\n"
    "uniform vec4 u_gs;\n" /* clip space to GS x and y: factors, offsets */
    "varying vec4 v_uvw;\n"
    "#endif\n"
    "#if FOG\n"
    "uniform vec4 u_fogcol;\n" /* and the share of the nearest */
    "uniform vec4 u_fogat[3];\n"
    "#if FOG == 1\n"
    "varying vec4 v_fog;\n"
    "#endif\n"
    "#endif\n"
    "#if PROGRAM == WATERUV || PROGRAM == WATER\n"
    "uniform vec4 u_wave[32];\n"
    "#endif\n"
    "varying vec4 v_col;\n"
    "varying vec4 v_uv;\n"
    "void main()\n"
    "{\n"
    "    vec4 c;\n"
    "    vec2 st;\n"
    "    vec4 p = vec4(a_pos.xyz, 1.0);\n"
    "    vec3 n = vec3(a_pos.w, a_tex.zw * (1.0 / 4096.0));\n"
    "#if PROGRAM == FACEON\n"
    "    vec2 corner = 1.0 - 2.0 * a_tex.xy;\n"
    "    gl_Position = u_lv * p;\n"
    "    gl_Position.xy += corner * a_tex.zw * u_sprite.xy;\n"
    "    st = a_tex.xy;\n"
    "    c = a_col;\n"
    "#elif PROGRAM == FACEY\n"
    "    vec2 corner = 1.0 - 2.0 * a_tex.xy;\n"
    "    p.xyz += vec3(0.0, corner.y * a_tex.w, 0.0) - corner.x * a_tex.z * u_sprite.xyz;\n"
    "    gl_Position = u_lv * p;\n"
    "    st = a_tex.xy;\n"
    "    c = a_col;\n"
    "#elif PROGRAM == WATERUV\n"
    "    vec4 wave = u_wave[int(mod(a_tex.z, 32.0))];\n"
    "    p.y += wave.w;\n"
    "    gl_Position = u_lv * p;\n"
    "    st = wave.xy * u_vu[0].z + (a_tex.xy + u_uvoff.zw) * (1.0 / 4096.0);\n"
    "    c = a_col;\n"
    "#elif PROGRAM == WATER\n"
    "    vec4 wave = u_wave[int(mod(a_tex.z, 32.0))];\n"
    "    p.y += wave.w;\n"
    "    gl_Position = u_lv * p;\n"
    "    st = wave.xy * u_vu[0].z + (u_vu[1].zw * 8.0 - 32768.0) * u_vu[1].xy;\n"
    "    c = u_diffuse;\n"
    "#else\n"
    "    gl_Position = u_lv * p;\n"
    "#if NORMALUV\n"
    "    st = vec2(dot(u_uv[0].xyz, n), dot(u_uv[1].xyz, n)) + u_uv[3].xy;\n"
    "#if SCREEN\n"
    "    st = st * u_vu[0].z + u_vu[0].xy;\n"
    "#endif\n"
    "    c = u_diffuse;\n"
    "#else\n"
    "    st = (a_tex.xy + u_uvoff.zw) * (1.0 / 4096.0);\n" /* a skin has no STROW: zw 0 */
    "#if PROGRAM == TRICU\n"
    "    c = a_col;\n"
    "#else\n"
    "    vec3 nl = max(vec3(dot(u_lightdir[0].xyz, n), dot(u_lightdir[1].xyz, n), dot(u_lightdir[2].xyz, n)), 0.0);\n"
    "    vec4 lit = u_lightcol[0] * nl.x + u_lightcol[1] * nl.y + u_lightcol[2] * nl.z;\n"
    "#if PROGRAM == TRIC\n"
    "    c = vec4(a_col.rgb + u_diffuse.rgb * (u_ambient.rgb + lit.rgb), a_col.a);\n"
    "#elif PROGRAM == SKIN\n"
    "    c = vec4(u_diffuse.rgb * (u_ambient.rgb + lit.rgb), u_diffuse.a);\n"
    "    st += u_uvoff.xy;\n"
    "#elif PROGRAM == TRICA\n"
    "    c = vec4(a_col.rgb, a_col.a * min(lit.a, 1.0));\n"
    "    st += u_uvoff.xy;\n"
    "#else\n"
    "    c = vec4((u_ambient.rgb + lit.rgb) * a_col.rgb, a_col.a);\n"
    "    st += u_uvoff.xy;\n"
    "#endif\n"
    "#endif\n"
    "#endif\n"
    "#endif\n"
    "    v_col = clamp(c, 0.0, 255.0) * u_scale.xxxy;\n"
    /* The frame copy is read at the pixel's own place, moved by st: linear on the screen, so times w here. */
    "#if SCREEN\n"
    "    vec2 at = (gl_Position.xy * u_gs.xy + gl_Position.w * u_gs.zw) * u_vu[1].xy + st * gl_Position.w;\n"
    "    v_uvw = vec4(at.x, u_scale.z * gl_Position.w + at.y * u_scale.w, gl_Position.w, 0.0);\n"
    "#endif\n"
    /* The fog's share by the distance, in four straight pieces; perspective makes it linear over the triangle too. */
    "#if FOG\n"
    "    float far = gl_Position.w / max(gl_Position.w - gl_Position.z, 1e-4);\n"
    "    float share = u_fogcol.a + dot(clamp((far - u_fogat[0]) * u_fogat[1], 0.0, 1.0), u_fogat[2]);\n"
    "    v_col.rgb *= 1.0 - share;\n"
    "#if FOG == 1\n"
    "    v_fog = vec4(u_fogcol.rgb * share, share * u_none);\n"
    "#endif\n"
    "#endif\n"
    "    v_uv = vec4(st.x, u_scale.z + st.y * u_scale.w, 0.0, 0.0);\n"
    "}\n";

static const char nw_vu21_fs[] =
    "varying vec4 v_col;\n"
    "varying vec4 v_uv;\n"
    "uniform sampler2D u_tex;\n"
    "uniform float u_aref;\n"
    "#if PROGRAM == WATER || PROGRAM == TRIGLASS || PROGRAM == SKNGLASS\n"
    "varying vec4 v_uvw;\n"
    "#define TEXEL texture2DProj(u_tex, v_uvw.xyz)\n"
    "#else\n"
    "#define TEXEL texture2D(u_tex, v_uv.xy)\n"
    "#endif\n"
    "#if FOG == 1\n"
    "varying vec4 v_fog;\n"
    "#endif\n"
    "void main()\n"
    "{\n"
    "#if TEXTURE == 1\n"
    "    vec4 c = v_col * TEXEL;\n"
    "#elif TEXTURE == 2\n"
    "    vec4 c = vec4(v_col.rgb * TEXEL.rgb, v_col.a);\n"
    "#else\n"
    "    vec4 c = v_col;\n"
    "#endif\n"
    "#if TEST == 1\n"
    "    if (c.a < u_aref) discard;\n"
    "#elif TEST == 2\n"
    "    if (c.a >= u_aref) discard;\n"
    "#elif TEST == 3\n"
    "    if (abs(c.a - u_aref) >= 0.0039) discard;\n"
    "#elif TEST == 4\n"
    "    if (abs(c.a - u_aref) < 0.0039) discard;\n"
    "#endif\n"
    "#if ASCOLOUR\n"
    "    c.rgb = c.aaa;\n"
    "#endif\n"
    "#if FOG == 1\n"
    "    c += v_fog;\n"
    "#endif\n"
    "    gl_FragColor = c;\n"
    "}\n";

enum { TEST_NONE, TEST_GE, TEST_LT, TEST_EQ, TEST_NE, TESTS };
enum { TEX_NONE, TEX_RGBA, TEX_RGB, TEX_MODES };
enum { FOG_NONE, FOG_BLEND, FOG_FADE, FOG_MODES };

typedef struct NwVu21 {
    GLuint prog;
    bool failed;
    GLint lv, diffuse, ambient, lightdir, lightcol, uvoff, sprite, uv, vu, scale, wave, aref, gs, fogcol, fogat;
    uint32_t waves; /* the table its uniforms hold */
} NwVu21;

static NwVu21 nw_vu21[NW_VU_PROGRAMS][TEX_MODES][TESTS][2][FOG_MODES];
/* The curve: the share at the near end and what each piece adds, from its start over 1 / its length. */
static struct {
    float col[4], at[3][4], farthest;
} nw_vu21_curve;
static NwVu21Fog nw_vu21_fogged;
static NwTexFilter nw_vu_filter_mode;
static bool nw_vu_alpha = true;
static float nw_vu21_wave[32][4];
static uint32_t nw_vu21_waves;
static const NwVuObject *nw_vu21_object;
static NwVuProgram nw_vu21_used;
static bool nw_vu21_testing; /* GL_ALPHA_TEST */
static bool nw_vu21_sure;  /* no pixel of the draw fails the alpha test */
static bool nw_vu21_clear; /* nor is any far enough for fog */

static GLuint nw_vu21_shader(GLenum type, const char *head, const char *src)
{
    const GLchar *parts[3] = { nw_gl_glsl(), head, src };
    GLuint s = glCreateShader(type);
    GLint ok = 0;
    glShaderSource(s, 3, parts, NULL);
    glCompileShader(s);
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024] = "";
        glGetShaderInfoLog(s, sizeof(log), NULL, log);
        nw_log_error(NW_LOG_GL, "vu21: shader: %s", log);
    }
    return s;
}

/* Linked at the first draw that needs it. */
static NwVu21 *nw_vu21_program(NwVuProgram program, int texture, int test, bool ascolour, int fog)
{
    static const char *const names[] = { "TRIC", "TRICU", "TRICA", "TRICDV", "FACEON", "FACEY", "SKIN", "TRIXUV",
                                         "SKINXUV", "PTL", "WATER", "WATERUV", "TRIGLASS", "SKNGLASS" };
    NwVu21 *v = &nw_vu21[program][texture][test][ascolour][fog];
    if (v->prog || v->failed) {
        return v->failed ? NULL : v;
    }
    char head[768];
    int n = SDL_snprintf(head, sizeof(head), "#define PROGRAM %d\n#define TEXTURE %d\n#define TEST %d\n#define ASCOLOUR %d\n"
                         "#define FOG %d\n",
                         (int)program, texture, test, ascolour, fog);
    for (size_t i = 0; i < SDL_arraysize(names); i++) {
        n += SDL_snprintf(head + n, sizeof(head) - (size_t)n, "#define %s %d\n", names[i], (int)i);
    }
    GLuint vs = nw_vu21_shader(GL_VERTEX_SHADER, head, nw_vu21_vs), fs = nw_vu21_shader(GL_FRAGMENT_SHADER, head, nw_vu21_fs);
    GLuint p = v->prog = glCreateProgram();
    GLint ok = 0;
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glBindAttribLocation(p, 0, "a_pos");
    glBindAttribLocation(p, 1, "a_tex");
    glBindAttribLocation(p, 2, "a_col");
    glLinkProgram(p);
    glDeleteShader(vs);
    glDeleteShader(fs);
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024] = "";
        glGetProgramInfoLog(p, sizeof(log), NULL, log);
        nw_log_error(NW_LOG_GL, "vu21: program %d %d %d %d %d: %s", (int)program, texture, test, ascolour, fog, log);
        v->failed = true;
        return NULL;
    }
    v->lv = glGetUniformLocation(p, "u_lv");
    v->diffuse = glGetUniformLocation(p, "u_diffuse");
    v->ambient = glGetUniformLocation(p, "u_ambient");
    v->lightdir = glGetUniformLocation(p, "u_lightdir");
    v->lightcol = glGetUniformLocation(p, "u_lightcol");
    v->uvoff = glGetUniformLocation(p, "u_uvoff");
    v->sprite = glGetUniformLocation(p, "u_sprite");
    v->uv = glGetUniformLocation(p, "u_uv");
    v->vu = glGetUniformLocation(p, "u_vu");
    v->scale = glGetUniformLocation(p, "u_scale");
    v->wave = glGetUniformLocation(p, "u_wave");
    v->aref = glGetUniformLocation(p, "u_aref");
    v->gs = glGetUniformLocation(p, "u_gs");
    v->fogcol = glGetUniformLocation(p, "u_fogcol");
    v->fogat = glGetUniformLocation(p, "u_fogat");
    glUseProgram(p);
    glUniform1i(glGetUniformLocation(p, "u_tex"), 0);
    return v;
}

bool nw_vu_init(void)
{
    memset(nw_vu21, 0, sizeof(nw_vu21));
    nw_vu_unbound();
    nw_vu21_testing = false;
    return true;
}

void nw_vu_shutdown(void)
{
    NwVu21 *v = &nw_vu21[0][0][0][0][0];
    for (size_t i = 0; i < sizeof(nw_vu21) / sizeof(*v); i++) {
        glDeleteProgram(v[i].prog);
    }
    memset(nw_vu21, 0, sizeof(nw_vu21));
}

NwVuProgram nw_vu_program(const char *package)
{
    static const struct {
        const char *name;
        NwVuProgram program;
    } map[] = {
        { "vu_load_tricu_mpg", NW_VU_TRICU },     { "vu_load_trica_mpg", NW_VU_TRICA },
        { "vu_load_tricdv_mpg", NW_VU_TRICDV },   { "vu_load_xformuv_mpg", NW_VU_TRIXUV },
        { "vu_load_fx2_mpg", NW_VU_TRICU },       { "vu_load_water_mpg", NW_VU_WATER },
        { "vu_load_wateruv_mpg", NW_VU_WATERUV }, { "vu_load_glass_mpg", NW_VU_TRIGLASS },
    };
    for (size_t i = 0; package && i < SDL_arraysize(map); i++) {
        if (strcmp(package, map[i].name) == 0) {
            return map[i].program;
        }
    }
    return NW_VU_TRIC;
}

bool nw_vu21_draws(NwVuProgram program)
{
    return program <= NW_VU_SKINXUV || (program >= NW_VU_WATER && program <= NW_VU_SKNGLASS);
}

/* Unit 0 alone, whose texture is known until something else binds. */
static GLuint nw_vu21_bound;

void nw_vu_unbound(void)
{
    nw_vu21_bound = ~0u;
}

void nw_vu_unit(uint32_t unit, unsigned int tex)
{
    if (unit) {
        glActiveTexture(GL_TEXTURE0 + unit);
        glBindTexture(GL_TEXTURE_2D, tex);
        glActiveTexture(GL_TEXTURE0);
    } else if (nw_vu21_bound != tex) {
        glBindTexture(GL_TEXTURE_2D, nw_vu21_bound = tex);
    }
}

/* The sampler's state is the texture's: set when a material asks for another one. */
static void nw_vu21_sampler(NwVuTexture *t, const NwMtlState *s)
{
    static const GLint min[3] = { GL_NEAREST, GL_LINEAR, GL_LINEAR_MIPMAP_NEAREST };
    bool forced = nw_vu_filter_mode != NW_FILTER_RETAIL && !t->surface;
    bool mag = forced ? nw_vu_filter_mode == NW_FILTER_BILINEAR : s->mmag;
    int minify = s->mmin >= 2 && s->mxl && !t->surface ? 2 : forced ? mag : s->mmin != 0;
    uint8_t want = (uint8_t)(0x80 | mag | minify << 1 | (s->wms == 1) << 3 | (s->wmt == 1) << 4);
    if (t->sampler == want) {
        return;
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, mag ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, min[minify]);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, s->wms == 1 ? GL_CLAMP_TO_EDGE : GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, s->wmt == 1 ? GL_CLAMP_TO_EDGE : GL_REPEAT);
    t->sampler = want;
}

/* A discard keeps the Mali from testing Z before it shades, and the fog is more to shade: for most of the world's draws
 * the least alpha and the farthest corner tell that neither would do anything. */
static bool nw_vu21_passes(NwVuProgram program, const NwVuMaterial *m)
{
    if (!m->state.ate || m->state.atst == 1) {
        return true;
    }
    if (m->state.atst != 5 && m->state.atst != 6) {
        return false;
    }
    float a = m->alpha_min;
    if (program == NW_VU_TRICA) {
        return false; /* lit */
    }
    if (program == NW_VU_SKIN || program == NW_VU_SKINXUV || program == NW_VU_SKNGLASS || program == NW_VU_TRIXUV ||
        program == NW_VU_TRIGLASS || program == NW_VU_WATER) {
        a = SDL_clamp(m->diffuse[3], 0.0f, 255.0f);
    }
    if (m->tex && m->tex->index) {
        a *= m->tex->surface ? 0.0f : (float)m->tex->alpha_min / 128.0f;
    }
    /* as nw_vu_pass has it, less what 16-bit floats lose in three steps */
    return a * (1.0f - 0.0015f) >= (float)m->state.aref + (m->state.atst == 6 ? 1.0f : 0.0f) - 0.25f;
}

/* False when the box is off the screen; far: the distance of its farthest corner. */
static bool nw_vu21_seen(const NwVuObject *o, const float (*box)[3], float *far)
{
    const float *l = o->lv;
    int out[5] = { 0 };
    float deep = 0.0f;
    *far = 0.0f;
    for (int i = 0; i < 8; i++) {
        float p[3] = { box[i & 1][0], box[i >> 1 & 1][1], box[i >> 2][2] }, c[4];
        for (int k = 0; k < 4; k++) {
            c[k] = l[k] * p[0] + l[4 + k] * p[1] + l[8 + k] * p[2] + l[12 + k];
        }
        out[0] += c[0] > c[3];
        out[1] += c[0] < -c[3];
        out[2] += c[1] > c[3];
        out[3] += c[1] < -c[3];
        out[4] += c[3] <= 0.0f;
        if (c[3] > deep) {
            deep = c[3];
            *far = c[3] / SDL_max(c[3] - c[2], 1e-4f);
        }
    }
    return out[0] < 8 && out[1] < 8 && out[2] < 8 && out[3] < 8 && out[4] < 8;
}

uint32_t nw_vu_use(NwVuProgram program, const NwVuObject *o, const NwVuMaterial *m, NwMtlPass pass[2])
{
    nw_vu21_clear = false;
    if (m->box) {
        float far;
        if (!nw_vu21_seen(o, m->box, &far)) {
            return 0;
        }
        nw_vu21_clear = nw_vu21_fogged == NW_VU21_FOG_DEPTH && far * 1.001f <= nw_vu21_curve.at[0][0];
    }
    nw_vu21_sure = nw_vu21_passes(program, m);
    static const GLenum ztst[4] = { GL_NEVER, GL_ALWAYS, GL_LEQUAL, GL_LESS };
    nw_vu21_object = o;
    nw_vu21_used = program;
    glDepthFunc(ztst[m->state.ztst & 3]);
    if (m->tex && m->tex->index) {
        nw_vu_unit(0, m->tex->index);
        nw_vu21_sampler((NwVuTexture *)m->tex, &m->state);
    }
    uint32_t n = nw_mtl_passes(&m->state, pass);
    return nw_vu21_sure ? 1 : n; /* the second is what fails */
}

/* func 0: none. A discard in the program would take four instructions more. */
static void nw_vu21_alpha_test(GLenum func, float ref)
{
    static GLenum had;
    static float at;
    if (!func != !nw_vu21_testing) {
        nw_vu21_testing = func != 0;
        if (func) {
            glEnable(GL_ALPHA_TEST);
        } else {
            glDisable(GL_ALPHA_TEST);
        }
    }
    if (func && (had != func || at != ref)) {
        glAlphaFunc(had = func, at = ref);
    }
}

void nw_vu21_end(void)
{
    nw_vu21_alpha_test(0, 0.0f);
}

/* The program follows from the pass, so all of the state is set here. */
void nw_vu_pass(const NwVuMaterial *m, const NwMtlPass *pass)
{
    static const GLenum ops[] = { GL_FUNC_ADD, GL_FUNC_SUBTRACT, GL_FUNC_REVERSE_SUBTRACT };
    static const GLenum factors[] = { GL_ZERO,      GL_ONE,       GL_SRC_ALPHA,          GL_ONE_MINUS_SRC_ALPHA,
                                      GL_DST_COLOR, GL_DST_ALPHA, GL_ONE_MINUS_DST_ALPHA };
    const NwVuObject *o = nw_vu21_object;
    NwMtlBlend b = { 0 };
    if (m->state.abe && nw_mtl_blend(m->state.alpha, &b)) {
        glEnable(GL_BLEND);
        glBlendEquationSeparate(ops[b.op], GL_FUNC_ADD);
        glBlendFuncSeparate(factors[b.src], factors[b.dst], GL_ONE, GL_ZERO);
    } else {
        glDisable(GL_BLEND);
    }
    int test = TEST_NONE;
    float ref = m->state.aref;
    switch (m->state.ate ? m->state.atst : 1) {
    case 0: test = TEST_GE; ref = 1024.0f; break;
    case 1: break;
    case 2: test = TEST_LT; break;
    case 3: test = TEST_LT; ref += 1.0f; break;
    case 4: test = TEST_EQ; break;
    case 5: test = TEST_GE; break;
    case 6: test = TEST_GE; ref += 1.0f; break;
    default: test = TEST_NE; break;
    }
    if (pass->failed && test) {
        static const uint8_t opposite[TESTS] = { TEST_NONE, TEST_LT, TEST_GE, TEST_NE, TEST_EQ };
        test = opposite[test];
    }
    if (nw_vu21_sure || (test == TEST_GE && ref <= 0.0f)) {
        test = TEST_NONE;
    }
    if ((test == TEST_GE || test == TEST_LT) && ref <= 128.0f) { /* the GPU has these two, in steps of 1 / 255 */
        nw_vu21_alpha_test(test == TEST_GE ? GL_GEQUAL : GL_LESS, (ref - 0.5f) / 128.0f);
        test = TEST_NONE;
    } else {
        nw_vu21_alpha_test(0, 0.0f);
    }
    if (test == TEST_GE || test == TEST_LT) {
        ref -= 0.25f; /* the GPU's product is not the GS's to the last bit */
    }
    bool textured = m->tex && m->tex->index;
    bool surface = textured && m->tex->surface;
    /* A frame copy has its fog. */
    int fog = !nw_vu21_fogged || nw_vu21_clear || surface                                      ? FOG_NONE
              : !m->state.abe || (!b.as_colour && b.dst != NW_BLEND_ONE)      ? FOG_BLEND
              : b.as_colour                                                   ? FOG_NONE
                                                                              : FOG_FADE;
    NwVu21 *v = nw_vu21_program(nw_vu21_used, !textured ? TEX_NONE : m->tex->tcc || !surface ? TEX_RGBA : TEX_RGB, test,
                                m->state.abe && b.as_colour, fog);
    glColorMask(pass->rgb, pass->rgb, pass->rgb, pass->alpha && nw_vu_alpha);
    glDepthMask(pass->z);
    if (!v) {
        return;
    }
    glUseProgram(v->prog);
    glUniformMatrix4fv(v->lv, 1, GL_FALSE, o->lv);
    glUniform4fv(v->diffuse, 1, m->diffuse);
    glUniform4fv(v->ambient, 1, o->ambient);
    glUniform4fv(v->lightdir, 3, o->lightdir[0]);
    glUniform4fv(v->lightcol, 3, o->lightcol[0]);
    glUniform4fv(v->uvoff, 1, m->uvoff);
    glUniform4fv(v->sprite, 1, o->sprite);
    glUniform4fv(v->uv, 4, o->uv[0]);
    glUniform4fv(v->vu, 2, m->vu);
    glUniform4fv(v->gs, 1, o->frag);
    if (fog) {
        static const float still[3][4];
        const float *k = nw_vu21_curve.col;
        bool farthest = nw_vu21_fogged == NW_VU21_FOG_FARTHEST;
        glUniform4f(v->fogcol, k[0], k[1], k[2], farthest ? nw_vu21_curve.farthest : k[3]);
        glUniform4fv(v->fogat, 3, farthest ? still[0] : nw_vu21_curve.at[0]);
    }
    glUniform1f(v->aref, ref / 128.0f);
    glUniform4f(v->scale, textured ? 1.0f / 128.0f : 1.0f / 255.0f,
                textured && !surface ? 255.0f / (128.0f * 128.0f) : 1.0f / 128.0f, surface ? 1.0f : 0.0f,
                surface ? -1.0f : 1.0f);
    if (v->wave >= 0 && v->waves != nw_vu21_waves) {
        glUniform4fv(v->wave, 32, nw_vu21_wave[0]);
        v->waves = nw_vu21_waves;
    }
}

/* The distance (w over w - z) at a place in the table, whose texel i is at (i + 0.5) / 256. */
static float nw_vu21_fog_far(float i, const float depth[2])
{
    float d = ((i + 0.5f) / 256.0f - depth[1]) / depth[0];
    return 1.0f / SDL_max(d, 1e-4f);
}

/* The table's 256 texels, the frame's far end first: the fog's colour, which is one, and its share, which only grows with
 * the distance. depth: a pixel's texel coordinate is (w - z) / w * [0] + [1]. */
void nw_vu21_fog_table(const uint8_t table[256][4], const float depth[2])
{
    static uint8_t held[256][4];
    static float at[2];
    if (memcmp(held, table, sizeof(held)) == 0 && memcmp(at, depth, sizeof(at)) == 0) {
        return;
    }
    memcpy(held, table, sizeof(held));
    memcpy(at, depth, sizeof(at));
    memset(&nw_vu21_curve, 0, sizeof(nw_vu21_curve));
    int top = 0; /* the nearest texel of the most share */
    for (int i = 1; i < 256; i++) {
        top = table[i][3] >= table[top][3] ? i : top;
    }
    for (int k = 0; k < 3; k++) {
        nw_vu21_curve.col[k] = table[top][k] / 255.0f;
    }
    nw_vu21_curve.farthest = table[0][3] / 255.0f;
    float most = table[top][3];
    if (most <= 0.0f) {
        return;
    }
    static const float shares[5] = { 0.01f, 0.2f, 0.5f, 0.8f, 0.99f };
    float far[5], share[5];
    int i = 255;
    for (int k = 0; k < 5; k++) {
        float want = shares[k] * most;
        while (i > top && table[i][3] < want) {
            i--;
        }
        float a = i < 255 ? table[i + 1][3] : 0.0f, b = table[i][3];
        float part = i < 255 && b > a && want > a ? SDL_min((want - a) / (b - a), 1.0f) : 1.0f;
        far[k] = nw_vu21_fog_far((float)i + 1.0f - part, depth);
        share[k] = want;
    }
    share[0] = 0.0f;
    share[4] = most;
    for (int k = 0; k < 4; k++) {
        nw_vu21_curve.at[0][k] = far[k];
        nw_vu21_curve.at[1][k] = 1.0f / SDL_max(far[k + 1] - far[k], 1e-3f);
        nw_vu21_curve.at[2][k] = (share[k + 1] - share[k]) / 255.0f;
    }
}

/* For the draws from here on. */
void nw_vu21_fog(NwVu21Fog fog)
{
    nw_vu21_fogged = fog;
}

void nw_vu_waves(const float waves[32][4])
{
    if (memcmp(nw_vu21_wave, waves, sizeof(nw_vu21_wave)) != 0) {
        memcpy(nw_vu21_wave, waves, sizeof(nw_vu21_wave));
        nw_vu21_waves++;
    }
}

void nw_vu_alpha_writes(bool on)
{
    nw_vu_alpha = on;
}

void nw_vu_filter(NwTexFilter filter)
{
    nw_vu_filter_mode = filter;
}

/* The palette applied, and the alpha of a texture without one (TCC 0) at 1.0. */
void nw_vu_texture(NwVuTexture *tex, const NwTex *t)
{
    *tex = (NwVuTexture){ .tcc = t->tcc };
    if (!t->nlevels) {
        return;
    }
    glActiveTexture(GL_TEXTURE0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glGenTextures(1, &tex->index);
    glBindTexture(GL_TEXTURE_2D, tex->index);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, (GLint)t->nlevels - 1);
    tex->alpha_min = 0xFF;
    uint8_t *rgba = SDL_malloc((size_t)t->levels[0].width * t->levels[0].height * 4);
    for (uint32_t l = 0; rgba && l < t->nlevels; l++) {
        const NwTexLevel *level = &t->levels[l];
        size_t n = (size_t)level->width * level->height;
        for (size_t i = 0; i < n; i++) {
            memcpy(rgba + i * 4, t->ncolours ? t->clut[level->texels[i]] : level->texels + i * 4, 4);
            if (!t->tcc) {
                rgba[i * 4 + 3] = 0x80;
            }
            tex->alpha_min = SDL_min(tex->alpha_min, rgba[i * 4 + 3]);
        }
        glTexImage2D(GL_TEXTURE_2D, (GLint)l, GL_RGBA8, (GLsizei)level->width, (GLsizei)level->height, 0, GL_RGBA,
                     GL_UNSIGNED_BYTE, rgba);
    }
    tex->alpha_min = rgba ? tex->alpha_min : 0;
    SDL_free(rgba);
    nw_vu_unbound();
}

void nw_vu_texture_free(NwVuTexture *tex)
{
    glDeleteTextures(1, &tex->index);
    tex->index = 0;
    nw_vu_unbound();
}

void nw_vu_attribs(void)
{
    const GLsizei stride = sizeof(NwVifVertex);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, stride, (const void *)offsetof(NwVifVertex, pos));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_SHORT, GL_FALSE, stride, (const void *)offsetof(NwVifVertex, tex));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_FALSE, stride, (const void *)offsetof(NwVifVertex, col));
}

void nw_vu_sprite_attribs(void)
{
    const GLsizei stride = sizeof(NwVuSpriteVertex);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, stride, (const void *)offsetof(NwVuSpriteVertex, pos));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, stride, (const void *)offsetof(NwVuSpriteVertex, tex));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_FALSE, stride, (const void *)offsetof(NwVuSpriteVertex, col));
}

typedef float NwVec4 __attribute__((ext_vector_type(4), aligned(4)));

/* skin.vsm's sums, as the GL 3.3 program has them: weights not normalised, the normal under its own joint alone. */
void nw_vu21_pose(NwVu21SkinVertex *out, const NwVifSkin *s, const float (*joints)[16], const float *weights,
                  uint32_t nweights)
{
    for (uint32_t i = 0; i < s->nverts; i++) {
        const NwVifSkinVertex *v = &s->verts[i];
        float q[3] = { v->pos[0], v->pos[1], v->pos[2] };
        for (uint32_t k = 0; k < v->ndeltas && nweights; k++) {
            const float *d = s->deltas[v->delta + k];
            uint32_t shape = (uint32_t)d[3];
            if (shape < nweights) {
                float w = weights[shape];
                q[0] += w * d[0];
                q[1] += w * d[1];
                q[2] += w * d[2];
            }
        }
        NwVec4 row[4] = { 0 };
        if (v->weight[0] == 32768 && !v->weight[1]) { /* most of a body hangs on one joint */
            memcpy(row, joints[v->joint[0]], sizeof(row));
        } else {
            for (int k = 0; k < 8; k++) {
                if (v->weight[k]) {
                    const NwVec4 *m = (const NwVec4 *)joints[v->joint[k]];
                    float w = (float)v->weight[k] * (1.0f / 32768.0f);
                    for (int r = 0; r < 4; r++) {
                        row[r] += m[r] * w;
                    }
                }
            }
        }
        const NwVec4 *m = (const NwVec4 *)joints[v->nrmjoint];
        NwVec4 p = row[0] * q[0] + row[1] * q[1] + row[2] * q[2] + row[3];
        NwVec4 n = m[0] * v->nrm[0] + m[1] * v->nrm[1] + m[2] * v->nrm[2];
        out[i] = (NwVu21SkinVertex){ { p.x, p.y, p.z, n.x },
                                     { v->uv[0] * 4096.0f, v->uv[1] * 4096.0f, n.y * 4096.0f, n.z * 4096.0f } };
    }
}

void nw_vu21_skin_attribs(size_t offset)
{
    const GLsizei stride = sizeof(NwVu21SkinVertex);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, stride, (const void *)offset);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, stride, (const void *)(offset + 4 * sizeof(float)));
}

/* This renderer sets all of a draw's state with it, and has one way to draw. */
void nw_vu_dirty(void) {}
void nw_vu_shortcuts(bool on)
{
    (void)on;
}

/* What the backend asks for and this renderer does not draw yet. */
NwVuProgram nw_vu_skin_program(const char *package)
{
    if (package && strcmp(package, "vu_load_tri_mpg") == 0) {
        return NW_VU_SKIN;
    }
    if (package && strcmp(package, "vu_load_glass_mpg") == 0) {
        return NW_VU_SKNGLASS;
    }
    return package && strcmp(package, "vu_load_xformuv_mpg") == 0 ? NW_VU_SKINXUV : NW_VU_PROGRAMS;
}
NwVuProgram nw_vu_particle_program(const NwVuTexture *texture, const NwMtlState *state)
{
    (void)texture;
    (void)state;
    return NW_VU_PTL_GENERAL;
}
bool nw_vu_texture_index(NwVuTexture *tex, const NwTex *t)
{
    (void)tex;
    (void)t;
    return false;
}
void nw_vu_skin(uint32_t joints, uint32_t weights, uint32_t nweights)
{
    (void)joints;
    (void)weights;
    (void)nweights;
}
void nw_vu_silhouette(bool skin, const float lv[16], uint32_t joints)
{
    (void)skin;
    (void)lv;
    (void)joints;
}
void nw_vu_ptl(const uint32_t image[132][4])
{
    (void)image;
}
void nw_vu_ptl_attribs(size_t offset)
{
    (void)offset;
}
void nw_vu_gem(const NwVuGem *g)
{
    (void)g;
}
void nw_vu_skin_attribs(void)
{
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
}
void nw_vu_texels(NwVuTexels *t, NwVuTexelUnit unit, const float *data, uint32_t count, bool stream)
{
    (void)t;
    (void)unit;
    (void)data;
    (void)count;
    (void)stream;
}
void nw_vu_texels_bind(const NwVuTexels *t, NwVuTexelUnit unit)
{
    (void)t;
    (void)unit;
}
void nw_vu_texels_free(NwVuTexels *t)
{
    (void)t;
}
void nw_vu_texel_limit(int texels)
{
    (void)texels;
}
