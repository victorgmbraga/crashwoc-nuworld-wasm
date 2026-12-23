#include "gfx/gl.h"

#include <SDL3/SDL.h>

#include "platform/log.h"

#ifdef __EMSCRIPTEN__
bool nw_gl_load(void)
{
    return true;
}

void nw_gl_array_bind(const NwGlArray *a)
{
    glBindTexture(GL_TEXTURE_2D, a->tex);
}

void nw_gl_array_upload(NwGlArray *a, GLenum format, const void *data, size_t count, GLenum usage)
{
    (void)usage;
    GLenum layout = format == GL_R32F ? GL_RED : GL_RGBA;
    size_t texel = format == GL_R32F ? sizeof(float) : 4 * sizeof(float);
    GLsizei full = (GLsizei)(count / NW_GL_ARRAY_WIDTH), rest = (GLsizei)(count % NW_GL_ARRAY_WIDTH);
    GLsizei rows = full + (rest > 0);
    if (!a->tex) {
        glGenTextures(1, &a->tex);
        nw_gl_array_bind(a);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    } else {
        nw_gl_array_bind(a);
    }
    if (rows > a->rows) {
        a->rows = SDL_max(rows, a->rows * 2);
        glTexImage2D(GL_TEXTURE_2D, 0, (GLint)format, NW_GL_ARRAY_WIDTH, a->rows, 0, layout, GL_FLOAT, NULL);
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    if (full) {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, NW_GL_ARRAY_WIDTH, full, layout, GL_FLOAT, data);
    }
    if (rest) {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, full, rest, 1, layout, GL_FLOAT,
                        (const char *)data + (size_t)full * NW_GL_ARRAY_WIDTH * texel);
    }
}
#else
#define NW_GL_DEFINE(ret, name, params) PFN_nw_##name nw_##name;
NW_GL_FUNCTIONS(NW_GL_DEFINE)
#undef NW_GL_DEFINE

bool nw_gl_load(void)
{
    bool ok = true;
#define NW_GL_LOAD(ret, name, params) \
    nw_##name = (PFN_nw_##name)SDL_GL_GetProcAddress(#name); \
    if (!nw_##name) { \
        nw_log_error(NW_LOG_GL, "GL function %s is missing", #name); \
        ok = false; \
    }
    NW_GL_FUNCTIONS(NW_GL_LOAD)
#undef NW_GL_LOAD
    return ok;
}

void nw_gl_array_bind(const NwGlArray *a)
{
    glBindTexture(GL_TEXTURE_BUFFER, a->tex);
}

void nw_gl_array_upload(NwGlArray *a, GLenum format, const void *data, size_t count, GLenum usage)
{
    size_t texel = format == GL_R32F ? sizeof(float) : 4 * sizeof(float);
    if (!a->buf) {
        glGenBuffers(1, &a->buf);
        glGenTextures(1, &a->tex);
    }
    glBindBuffer(GL_TEXTURE_BUFFER, a->buf);
    glBufferData(GL_TEXTURE_BUFFER, (GLsizeiptr)(count * texel), data, usage);
    nw_gl_array_bind(a);
    glTexBuffer(GL_TEXTURE_BUFFER, format, a->buf);
}
#endif

void nw_gl_array_free(NwGlArray *a)
{
    if (a->buf) {
        glDeleteBuffers(1, &a->buf);
    }
    if (a->tex) {
        glDeleteTextures(1, &a->tex);
    }
    a->buf = a->tex = 0;
    a->rows = 0;
}
