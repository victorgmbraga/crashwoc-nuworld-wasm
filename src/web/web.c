#include "web/web.h"

#include <emscripten.h>
#include <emscripten/html5_webgl.h>
#include <emscripten/wasmfs.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "gfx/gl.h"
#include "platform/clock.h"
#include "platform/log.h"

/* src/web/library_nuworld.js: on the page's thread, which these wait for. */
extern int nw_js_progress(double done, double total);
extern void nw_js_state(const char *state, int value);
extern void nw_js_last_line(void); /* on the calling thread */
extern void nw_js_exit(int code);
extern void nw_js_keep_context(void);
extern void nw_js_context_back(void);

#define NW_WEB_AHEAD 2 /* frames the GPU may be behind */

static struct {
    NwWebLoop loop;
    bool shown;
    bool lost;
    GLsync drawn[NW_WEB_AHEAD]; /* the end of the last frames, the oldest first */
    SDL_AtomicInt hidden;
    int volume;                /* the page knows */
    SDL_AtomicInt slider;      /* the page's, + 1; 0: not moved */
} nw_web = { .volume = -1 };

void nw_web_mount(int argc, char **argv)
{
    for (int i = 1; i + 1 < argc; i++) {
        if (SDL_strcmp(argv[i], "--data-dir") == 0 && SDL_strncmp(argv[i + 1], NW_WEB_ROOT "/", sizeof(NW_WEB_ROOT)) == 0) {
            backend_t opfs = wasmfs_create_opfs_backend();
            if (!opfs || wasmfs_create_directory(NW_WEB_ROOT, 0777, opfs) != 0) {
                nw_js_state("memory", 0);
            }
            return;
        }
    }
}

bool nw_web_progress(uint64_t done, uint64_t total)
{
    return nw_js_progress((double)done, (double)total) || SDL_SetError("cancelled");
}

static void nw_web_hold(void)
{
    nw_clock_hold_all(nw_web.lost || SDL_GetAtomicInt(&nw_web.hidden));
}

/* The game stands still while the browser has the GPU. */
static bool nw_web_lost(void)
{
    bool lost = emscripten_is_webgl_context_lost(emscripten_webgl_get_current_context());
    if (lost == nw_web.lost) {
        return lost;
    }
    if (lost) {
        nw_log_warn(NW_LOG_GL, "the browser took the WebGL context away");
    } else {
        nw_js_context_back();
        memset(nw_web.drawn, 0, sizeof(nw_web.drawn));
        if (!nw_web.loop.restore(nw_web.loop.user)) {
            nw_log_error(NW_LOG_GL, "the WebGL context came back, but its programs do not build");
            exit(1);
        }
        nw_log_info(NW_LOG_GL, "the WebGL context is back");
    }
    nw_web.lost = lost;
    nw_web_hold();
    nw_js_state("lost", lost);
    return lost;
}

/* Browsers call for frames at the display's rate even when the GPU cannot keep up; Firefox then queues them without end. */
static bool nw_web_gpu_behind(void)
{
    if (!nw_web.drawn[0]) {
        return false;
    }
    GLint state = GL_SIGNALED;
    glGetSynciv(nw_web.drawn[0], GL_SYNC_STATUS, 1, NULL, &state);
    return state == GL_UNSIGNALED;
}

static void nw_web_gpu_mark(void)
{
    if (nw_web.drawn[0]) {
        glDeleteSync(nw_web.drawn[0]);
    }
    memmove(&nw_web.drawn[0], &nw_web.drawn[1], sizeof(nw_web.drawn) - sizeof(nw_web.drawn[0]));
    nw_web.drawn[NW_WEB_AHEAD - 1] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    glFlush();
}

void nw_web_exit(int code)
{
    fflush(NULL);
    nw_js_last_line();
    nw_js_exit(code);
    for (;;) {
        SDL_Delay(1000);
    }
}

static void nw_web_step(void)
{
    if (nw_web_lost() || nw_web_gpu_behind()) {
        return;
    }
    if (nw_web.loop.frame(nw_web.loop.user)) {
        nw_web_gpu_mark();
        if (!nw_web.shown) {
            nw_web.shown = true;
            nw_js_state("running", 0);
        }
        return;
    }
    emscripten_cancel_main_loop();
    exit(nw_web.loop.finish(nw_web.loop.user));
}

int nw_web_loop(const NwWebLoop *loop)
{
    nw_web.loop = *loop;
    nw_js_keep_context();
    emscripten_set_main_loop(nw_web_step, 0, true);
    return 0;
}

bool nw_web_volume(int current, int *volume)
{
    int moved = SDL_SetAtomicInt(&nw_web.slider, 0);
    if (moved) {
        *volume = nw_web.volume = moved - 1;
        return true;
    }
    if (current != nw_web.volume) {
        nw_web.volume = current;
        nw_js_state("volume", current);
    }
    return false;
}

/* Called by the page, on its own thread. */

EMSCRIPTEN_KEEPALIVE void nw_web_set_volume(int volume)
{
    SDL_SetAtomicInt(&nw_web.slider, SDL_clamp(volume, 0, 100) + 1);
}

/* The hidden tab's game stands still: requestAnimationFrame stops by itself, the vblanks do not. */
EMSCRIPTEN_KEEPALIVE void nw_web_suspend(int on)
{
    SDL_SetAtomicInt(&nw_web.hidden, on != 0);
    nw_web_hold();
}

/* The window's close button. */
EMSCRIPTEN_KEEPALIVE void nw_web_quit(void)
{
    SDL_Event event = { .type = SDL_EVENT_QUIT };
    nw_clock_hold_all(false); /* the game thread parks at a vblank */
    SDL_PushEvent(&event);
}
