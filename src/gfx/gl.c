#include "gfx/gl.h"

#include <SDL3/SDL.h>

#include "platform/log.h"

#ifndef __EMSCRIPTEN__
#define NW_GL_DEFINE(ret, name, params) PFN_nw_##name nw_##name;
NW_GL_FUNCTIONS(NW_GL_DEFINE)
#undef NW_GL_DEFINE

/* Not in every dialect. */
static void(NW_GLAPI *nw_gl_depth_double)(GLdouble depth);
static void(NW_GLAPI *nw_gl_depth_float)(GLfloat depth);
static void(NW_GLAPI *nw_gl_polygon_mode)(GLenum face, GLenum mode);

#endif

static const struct {
    const char *name, *option, *glsl;
    int major, minor, profile;
} nw_gl_dialects[NW_GL_DIALECTS] = {
    [NW_GL_33] = { "OpenGL 3.3", "3.3", "#version 330 core\n", 3, 3, SDL_GL_CONTEXT_PROFILE_CORE },
    [NW_GL_41] = { "OpenGL 4.1", "4.1", "#version 410 core\n", 4, 1, SDL_GL_CONTEXT_PROFILE_CORE },
#ifdef NW_GL21
    [NW_GL_21] = { "OpenGL 2.1", "2.1", "#version 120\n", 2, 1, 0 },
#endif
#ifdef __EMSCRIPTEN__
    [NW_GL_ES] = { "WebGL 2", "es",
                   "#version 300 es\n"
                   "precision highp float;\n"
                   "precision highp int;\n"
                   "precision highp sampler2D;\n"
                   "precision highp usampler2D;\n",
                   3, 0, SDL_GL_CONTEXT_PROFILE_ES },
#else
    [NW_GL_ES] = { "OpenGL ES 3.2", "es",
                   "#version 320 es\n"
                   "precision highp float;\n"
                   "precision highp int;\n"
                   "precision highp sampler2D;\n"
                   "precision highp usampler2D;\n"
                   "precision highp samplerBuffer;\n",
                   3, 2, SDL_GL_CONTEXT_PROFILE_ES },
#endif
};

#if defined(SDL_PLATFORM_ANDROID) || defined(__EMSCRIPTEN__)
static NwGlDialect nw_gl = NW_GL_ES;
#elif defined(NW_GL21)
static NwGlDialect nw_gl = NW_GL_21;
#elif defined(SDL_PLATFORM_MACOS)
static NwGlDialect nw_gl = NW_GL_41;
#else
static NwGlDialect nw_gl = NW_GL_33;
#endif

void nw_gl_set_dialect(NwGlDialect dialect)
{
    nw_gl = dialect;
}

bool nw_gl_parse_dialect(const char *text, NwGlDialect *dialect)
{
    for (int i = 0; i < NW_GL_DIALECTS; i++) {
        if (SDL_strcmp(text, nw_gl_dialects[i].option) == 0) {
            *dialect = (NwGlDialect)i;
            return true;
        }
    }
    return false;
}

bool nw_gl_es(void)
{
    return nw_gl == NW_GL_ES;
}

const char *nw_gl_name(void)
{
    return nw_gl_dialects[nw_gl].name;
}

const char *nw_gl_glsl(void)
{
    return nw_gl_dialects[nw_gl].glsl;
}

void nw_gl_attributes(void)
{
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, nw_gl_dialects[nw_gl].major);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, nw_gl_dialects[nw_gl].minor);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, nw_gl_dialects[nw_gl].profile);
}

#ifdef __EMSCRIPTEN__
bool nw_gl_load(void)
{
    return true;
}

void nw_gl_clear_depth(double depth)
{
    glClearDepthf((GLfloat)depth);
}

void nw_gl_wireframe(bool on)
{
    (void)on;
}
#else
static SDL_FunctionPointer nw_gl_find(const char *name, bool *ok)
{
    SDL_FunctionPointer f = SDL_GL_GetProcAddress(name);
    if (!f) {
        nw_log_error(NW_LOG_GL, "GL function %s is missing", name);
        *ok = false;
    }
    return f;
}

bool nw_gl_load(void)
{
    bool ok = true;
#define NW_GL_LOAD(ret, name, params) \
    nw_##name = (PFN_nw_##name)nw_gl_find(#name, &ok);
    NW_GL_FUNCTIONS(NW_GL_LOAD)
#undef NW_GL_LOAD
    nw_gl_depth_double = NULL;
    nw_gl_depth_float = NULL;
    nw_gl_polygon_mode = NULL;
    if (nw_gl_es()) {
        nw_gl_depth_float = (void(NW_GLAPI *)(GLfloat))nw_gl_find("glClearDepthf", &ok);
    } else {
        nw_gl_depth_double = (void(NW_GLAPI *)(GLdouble))nw_gl_find("glClearDepth", &ok);
        nw_gl_polygon_mode = (void(NW_GLAPI *)(GLenum, GLenum))nw_gl_find("glPolygonMode", &ok);
    }
    return ok;
}

void nw_gl_clear_depth(double depth)
{
    if (nw_gl_depth_float) {
        nw_gl_depth_float((GLfloat)depth);
    } else {
        nw_gl_depth_double(depth);
    }
}

void nw_gl_wireframe(bool on)
{
    if (nw_gl_polygon_mode) {
        nw_gl_polygon_mode(GL_FRONT_AND_BACK, on ? GL_LINE : GL_FILL);
    }
}
#endif
