/* Every WebGL call leaves WebAssembly and is checked by the browser: these skip the ones that change nothing, which are
 * most of a frame's. Included by gfx/gl.h in place of the plain calls. */
#ifndef NUWORLD_WEB_GLCACHE_H
#define NUWORLD_WEB_GLCACHE_H

#include <GLES3/gl3.h>

/* After anything else changed the context's state (Dear ImGui), or the context is new. */
void nw_glc_forget(void);
/* In a new context, whose programs are other ones too. */
void nw_glc_reset(void);

void nw_glc_enable(GLenum cap, GLboolean on);
void nw_glc_depth_func(GLenum func);
void nw_glc_depth_mask(GLboolean on);
void nw_glc_color_mask(GLboolean r, GLboolean g, GLboolean b, GLboolean a);
void nw_glc_blend_func(GLenum srgb, GLenum drgb, GLenum salpha, GLenum dalpha);
void nw_glc_blend_equation(GLenum rgb, GLenum alpha);
void nw_glc_bind_vertex_array(GLuint array);
void nw_glc_delete_vertex_arrays(GLsizei n, const GLuint *arrays);
void nw_glc_use_program(GLuint program);
void nw_glc_delete_program(GLuint program);
/* False: the program in use has these bytes at the location already. */
bool nw_glc_uniform(GLint location, const void *value, size_t size);

#ifndef NW_GLC_PLAIN
#define glEnable(cap) nw_glc_enable(cap, GL_TRUE)
#define glDisable(cap) nw_glc_enable(cap, GL_FALSE)
#define glDepthFunc nw_glc_depth_func
#define glDepthMask nw_glc_depth_mask
#define glColorMask nw_glc_color_mask
#define glBlendFuncSeparate nw_glc_blend_func
#define glBlendEquationSeparate nw_glc_blend_equation
#define glBindVertexArray nw_glc_bind_vertex_array
#define glDeleteVertexArrays nw_glc_delete_vertex_arrays
#define glUseProgram nw_glc_use_program
#define glDeleteProgram nw_glc_delete_program

#define NW_GLC_SET(call, location, type, ...) \
    do { \
        const type nw_glc_value[] = { __VA_ARGS__ }; \
        if (nw_glc_uniform(location, nw_glc_value, sizeof(nw_glc_value))) { \
            call(location, __VA_ARGS__); \
        } \
    } while (0)
#define NW_GLC_SET_V(call, location, count, size, value, ...) \
    do { \
        if (nw_glc_uniform(location, value, (size_t)(count) * (size))) { \
            call(location, count, __VA_ARGS__); \
        } \
    } while (0)
#define glUniform1i(l, ...) NW_GLC_SET(glUniform1i, l, GLint, __VA_ARGS__)
#define glUniform2i(l, ...) NW_GLC_SET(glUniform2i, l, GLint, __VA_ARGS__)
#define glUniform3i(l, ...) NW_GLC_SET(glUniform3i, l, GLint, __VA_ARGS__)
#define glUniform4i(l, ...) NW_GLC_SET(glUniform4i, l, GLint, __VA_ARGS__)
#define glUniform3ui(l, ...) NW_GLC_SET(glUniform3ui, l, GLuint, __VA_ARGS__)
#define glUniform4ui(l, ...) NW_GLC_SET(glUniform4ui, l, GLuint, __VA_ARGS__)
#define glUniform4f(l, ...) NW_GLC_SET(glUniform4f, l, GLfloat, __VA_ARGS__)
#define glUniform3fv(l, n, v) NW_GLC_SET_V(glUniform3fv, l, n, 12, v, v)
#define glUniform4fv(l, n, v) NW_GLC_SET_V(glUniform4fv, l, n, 16, v, v)
#define glUniform4uiv(l, n, v) NW_GLC_SET_V(glUniform4uiv, l, n, 16, v, v)
#define glUniformMatrix3fv(l, n, t, v) NW_GLC_SET_V(glUniformMatrix3fv, l, n, 36, v, t, v)
#define glUniformMatrix4fv(l, n, t, v) NW_GLC_SET_V(glUniformMatrix4fv, l, n, 64, v, t, v)
#endif

#endif
