#define NW_GLC_PLAIN
#include "gfx/gl.h"

#include <string.h>

#include <SDL3/SDL.h>

#define NW_GLC_PROGRAMS 32
#define NW_GLC_LOCATIONS 64 /* Emscripten counts a program's from 1, an array's elements one by one */
#define NW_GLC_BYTES 64

typedef struct NwGlcProgram {
    GLuint name;
    uint8_t size[NW_GLC_LOCATIONS]; /* 0: not set yet */
    uint8_t value[NW_GLC_LOCATIONS][NW_GLC_BYTES];
} NwGlcProgram;

/* -1 or all bits: not known. */
static struct {
    int8_t caps[4];
    GLenum depth_func;
    int8_t depth_mask;
    int color_mask;
    GLenum blend_func[4], blend_equation[2];
    GLuint array, program;
    NwGlcProgram *current; /* NULL: a program with no room here, whose uniforms are always set */
} nw_glc;
static NwGlcProgram nw_glc_programs[NW_GLC_PROGRAMS];

void nw_glc_forget(void)
{
    memset(&nw_glc, 0xFF, sizeof(nw_glc));
    nw_glc.current = NULL;
}

void nw_glc_reset(void)
{
    memset(nw_glc_programs, 0, sizeof(nw_glc_programs));
    nw_glc_forget();
}

void nw_glc_enable(GLenum cap, GLboolean on)
{
    static const GLenum known[SDL_arraysize(nw_glc.caps)] = { GL_BLEND, GL_DEPTH_TEST, GL_SCISSOR_TEST, GL_STENCIL_TEST };
    for (size_t i = 0; i < SDL_arraysize(known); i++) {
        if (known[i] == cap) {
            if (nw_glc.caps[i] == on) {
                return;
            }
            nw_glc.caps[i] = (int8_t)on;
        }
    }
    if (on) {
        glEnable(cap);
    } else {
        glDisable(cap);
    }
}

void nw_glc_depth_func(GLenum func)
{
    if (nw_glc.depth_func != func) {
        glDepthFunc(nw_glc.depth_func = func);
    }
}

void nw_glc_depth_mask(GLboolean on)
{
    if (nw_glc.depth_mask != (on != 0)) {
        nw_glc.depth_mask = on != 0;
        glDepthMask(on);
    }
}

void nw_glc_color_mask(GLboolean r, GLboolean g, GLboolean b, GLboolean a)
{
    int mask = (r != 0) | (g != 0) << 1 | (b != 0) << 2 | (a != 0) << 3;
    if (nw_glc.color_mask != mask) {
        nw_glc.color_mask = mask;
        glColorMask(r, g, b, a);
    }
}

void nw_glc_blend_func(GLenum srgb, GLenum drgb, GLenum salpha, GLenum dalpha)
{
    const GLenum func[4] = { srgb, drgb, salpha, dalpha };
    if (memcmp(nw_glc.blend_func, func, sizeof(func)) != 0) {
        memcpy(nw_glc.blend_func, func, sizeof(func));
        glBlendFuncSeparate(srgb, drgb, salpha, dalpha);
    }
}

void nw_glc_blend_equation(GLenum rgb, GLenum alpha)
{
    if (nw_glc.blend_equation[0] != rgb || nw_glc.blend_equation[1] != alpha) {
        nw_glc.blend_equation[0] = rgb;
        nw_glc.blend_equation[1] = alpha;
        glBlendEquationSeparate(rgb, alpha);
    }
}

void nw_glc_bind_vertex_array(GLuint array)
{
    if (nw_glc.array != array) {
        glBindVertexArray(nw_glc.array = array);
    }
}

void nw_glc_delete_vertex_arrays(GLsizei n, const GLuint *arrays)
{
    glDeleteVertexArrays(n, arrays);
    nw_glc.array = ~0u;
}

void nw_glc_use_program(GLuint program)
{
    if (nw_glc.program == program) {
        return;
    }
    glUseProgram(nw_glc.program = program);
    nw_glc.current = NULL;
    for (int i = 0; program && i < NW_GLC_PROGRAMS; i++) {
        NwGlcProgram *p = &nw_glc_programs[i];
        if (!p->name) {
            p->name = program;
        }
        if (p->name == program) {
            nw_glc.current = p;
            return;
        }
    }
}

void nw_glc_delete_program(GLuint program)
{
    glDeleteProgram(program);
    for (int i = 0; program && i < NW_GLC_PROGRAMS; i++) {
        if (nw_glc_programs[i].name == program) {
            memset(&nw_glc_programs[i], 0, sizeof(nw_glc_programs[i]));
        }
    }
    nw_glc.program = ~0u;
    nw_glc.current = NULL;
}

bool nw_glc_uniform(GLint location, const void *value, size_t size)
{
    if (location < 0) {
        return false;
    }
    NwGlcProgram *p = nw_glc.current;
    if (!p || location >= NW_GLC_LOCATIONS || size > NW_GLC_BYTES) {
        return true;
    }
    if (p->size[location] == size && memcmp(p->value[location], value, size) == 0) {
        return false;
    }
    p->size[location] = (uint8_t)size;
    memcpy(p->value[location], value, size);
    return true;
}
