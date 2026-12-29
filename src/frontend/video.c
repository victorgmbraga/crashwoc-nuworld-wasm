#include "frontend/video.h"

#include <stdio.h>

#include "app.h"
#include "frontend/debug.h"
#include "frontend/rowpanel.h"
#include "gfx/fog.h"
#include "gfx/gl.h"
#include "gfx/interp.h"
#include "platform/log.h"
#include "port/wide.h"

#define NW_VIDEO_AUTO_H 720

static struct {
    NwPlatform *platform;
    NwSettings *settings;
    NwWindowMode fullscreen; /* where F11 goes from windowed */
    NwResolution asked;      /* the window size the port set last, which no drag made */
    NwVsync vsync;
    float aspect, hud;
    NwMenuFacts facts;
} nw_video;

static bool nw_video_near(NwResolution a, NwResolution b)
{
    return SDL_abs(a.w - b.w) <= 2 && SDL_abs(a.h - b.h) <= 2;
}

static NwWindowMode nw_video_mode(const NwSettings *s)
{
#ifdef SDL_PLATFORM_ANDROID
    (void)s;
    return NW_WINDOW_BORDERLESS;
#else
    return s->window;
#endif
}

#ifndef __EMSCRIPTEN__
static float nw_video_shape(const NwSettings *s)
{
    const NwWindowMode mode = nw_video_mode(s);
    NwResolution r = mode == NW_WINDOW_WINDOWED && s->resolution.w > 0
                         ? s->resolution
                         : nw_display_fullscreen(nw_video.platform->window, mode, s->resolution);
    return r.w > 0 && r.h > 0 ? (float)r.w / (float)r.h : 16.0f / 9.0f;
}
#endif

static float nw_video_picture(const NwSettings *s, float shape)
{
    float aspect = s->aspect > 0.0f ? s->aspect : shape;
    return aspect < NW_WIDE_MIN ? NW_WIDE_MIN : aspect > NW_WIDE_MAX ? NW_WIDE_MAX : aspect;
}

static void nw_video_wide(const NwSettings *s, float shape)
{
    float aspect = nw_video_picture(s, shape);
    if (aspect != nw_video.aspect || s->hud != nw_video.hud) {
        nw_video.aspect = aspect;
        nw_video.hud = s->hud;
        nw_wide_request(aspect, s->hud);
    }
}

#ifndef __EMSCRIPTEN__
static float nw_video_aspect(const NwSettings *s)
{
    return nw_video_picture(s, nw_video_shape(s));
}

static void nw_video_autosize(float aspect)
{
    SDL_Window *window = nw_video.platform->window;
    int h = NW_VIDEO_AUTO_H, w = (int)((float)h * aspect + 0.5f);
    SDL_Rect usable;
    if (SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(window), &usable) && w > usable.w * 9 / 10) {
        w = usable.w * 9 / 10;
        h = (int)((float)w / aspect + 0.5f);
    }
    SDL_SetWindowSize(window, w, h);
    SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    float d = SDL_GetWindowPixelDensity(window);
    d = d > 0.0f ? d : 1.0f;
    nw_video.asked = (NwResolution){ (int)SDL_lroundf((float)w * d), (int)SDL_lroundf((float)h * d) };
}

#endif

static void nw_video_set(const NwSettings *s)
{
    const NwWindowMode mode = nw_video_mode(s);
    if (mode == NW_WINDOW_WINDOWED && s->resolution.w > 0) {
        nw_video.asked = s->resolution;
    }
    if (!nw_display_set_mode(nw_video.platform->window, mode, s->resolution)) {
        nw_log_warn(NW_LOG_APP, "window mode: %s", SDL_GetError());
    }
#ifdef __APPLE__
    SDL_SyncWindow(nw_video.platform->window); /* or nw_video_event sees fullscreen half changed */
#endif
}

static void nw_video_render(const NwSettings *s)
{
    nw_backend_set_options(
        &(NwRenderOptions){ .scale = s->scale, .msaa = s->msaa, .filter = s->filter, .gems = s->gems });
}

static void nw_video_vsync(NwVsync vsync)
{
    static const char *const names[NW_VSYNC_MODES] = { "off", "on", "adaptive" };
    nw_video.vsync = nw_display_set_vsync(vsync);
    if (nw_video.vsync != vsync) {
        nw_log_warn(NW_LOG_APP, "vsync %s is not supported, it is %s", names[vsync], names[nw_video.vsync]);
    }
}

static void nw_video_note(const NwRow *r, const NwMenuView *v)
{
    char name[32];
    if (r->id == NW_ROW_RESOLUTION && !nw_row_open(r, v, false)) {
        nw_debug_text("Resolution: the desktop's");
    } else if (r->id == NW_ROW_VSYNC && nw_video.vsync != v->s.vsync) {
        nw_debug_text("not supported here: %s", nw_row_name(r, v, (int)nw_video.vsync, name, sizeof(name)));
    } else if (r->id == NW_ROW_HUD) {
        nw_debug_text("frame %d px wide", nw_wide_width());
    } else if (r->id == NW_ROW_GRAPHICS_CARD) {
        const GLubyte *renderer = glGetString(GL_RENDERER);
        if (nw_row_waits(r, v)) {
            nw_debug_text("takes effect at the next start");
        }
        nw_debug_text("drawn by %s", renderer ? (const char *)renderer : "?");
    } else if (r->id == NW_ROW_INTERNAL_SCALE && v->s.scale != nw_backend_scale()) {
        nw_debug_text("drawn at %dx", nw_backend_scale());
    } else if (r->id == NW_ROW_MSAA && v->s.msaa != nw_backend_msaa()) {
        nw_debug_text("drawn with %d samples", nw_backend_msaa());
    } else if (r->id == NW_ROW_INTERPOLATION && v->s.interpolation) {
        NwInterpStats st = nw_interp_stats();
        nw_debug_text("blended %u draws, %u new, %u views, %u snapped", st.paired, st.unpaired, st.views, st.snapped);
    }
}

const NwMenuFacts *nw_video_facts(NwWindowMode mode, bool sizes)
{
    NwMenuFacts *f = &nw_video.facts;
    if (sizes) {
        f->resolutions = nw_display_sizes(nw_video.platform->window, mode, f->resolution, NW_MENU_SIZES);
    }
    return f;
}

static void nw_video_panel(void *user)
{
    const NwSettings *s = user;
    nw_rowpanel_draw("Settings/Video", nw_video_facts(s->window, true), nw_video_note);
}

static void nw_video_gpus(const char *gpu)
{
    SDL_strlcpy(nw_video.facts.card_used, gpu, sizeof(nw_video.facts.card_used));
    nw_video.facts.cards = nw_gpu_list(nw_video.facts.card);
#ifdef _WIN32
    nw_video.facts.can_pick_card = true;
#endif
#ifdef SDL_PLATFORM_ANDROID
    nw_video.facts.android = true;
#endif
    for (int i = 0; i < nw_video.facts.cards; i++) {
        nw_log_info(NW_LOG_GL, "graphics card: %s", nw_video.facts.card[i]);
    }
}

unsigned nw_video_fps(const NwSettings *s)
{
    if (s->fps > 0) {
        return (unsigned)s->fps;
    }
    if (nw_video.vsync != NW_VSYNC_OFF) {
        return 0;
    }
    float hz = nw_display_refresh(nw_video.platform->window);
    return hz > 0.0f ? (unsigned)SDL_lroundf(hz) : 60;
}

static void nw_video_toggle(void *user)
{
    NwSettings *s = user;
    s->window = s->window == NW_WINDOW_WINDOWED ? nw_video.fullscreen : NW_WINDOW_WINDOWED;
}

float nw_video_start(NwPlatform *p, NwSettings *s)
{
    nw_video.platform = p;
    nw_video.settings = s;
    nw_video.fullscreen = s->window == NW_WINDOW_WINDOWED ? NW_WINDOW_BORDERLESS : s->window;
    nw_video_gpus(s->gpu);
    nw_debug_panel("Settings", "Video", nw_video_panel, s, false);
#ifdef __EMSCRIPTEN__ /* the page sizes the picture and has its own fullscreen button */
    (void)nw_video_toggle;
    s->window = NW_WINDOW_WINDOWED;
    s->resolution = (NwResolution){ 0, 0 };
    s->vsync = NW_VSYNC_ON;
    nw_video.facts.in_page = true;
#else
    if (!nw_video.facts.android) {
        nw_debug_action("Settings", "Fullscreen", SDL_SCANCODE_F11, nw_video_toggle, s);
    }
#endif
#ifdef __EMSCRIPTEN__
    int w, h;
    nw_display_size(p->window, &w, &h);
    float aspect = nw_video_picture(s, h > 0 ? (float)w / (float)h : 16.0f / 9.0f);
#else
    float aspect = nw_video_aspect(s);
#endif
    nw_video.aspect = aspect;
    nw_video.hud = s->hud;
#ifndef __EMSCRIPTEN__
    if (s->resolution.w <= 0) {
        nw_video_autosize(aspect);
    }
#endif
    if (nw_video_mode(s) != NW_WINDOW_WINDOWED || s->resolution.w > 0) {
        nw_video_set(s);
    }
    nw_video_vsync(s->vsync);
    nw_video_render(s);
    nw_wide_draw_distance(s->draw_distance);
    nw_fog_options(s->fog, s->blur, s->haze);
    return aspect;
}

void nw_video_event(const SDL_Event *e)
{
    NwSettings *s = nw_video.settings;
#ifdef __APPLE__
    if (s && (e->type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN || e->type == SDL_EVENT_WINDOW_LEAVE_FULLSCREEN)) {
        bool full = SDL_GetWindowFlags(nw_video.platform->window) & SDL_WINDOW_FULLSCREEN;
        s->window = nw_display_toggled(s->window, full);
    }
#endif
    if (e->type != SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED || !s || e->window.data2 <= 0) {
        return;
    }
    int w, h;
    nw_display_compose(nw_video.platform->window); /* SDL puts a restored fullscreen window back at monitor size */
    nw_display_size(nw_video.platform->window, &w, &h);
    nw_video_wide(s, h > 0 ? (float)w / (float)h : nw_video.aspect);
#ifdef __EMSCRIPTEN__
    return;
#endif
    if (nw_video_mode(s) != NW_WINDOW_WINDOWED ||
        (SDL_GetWindowFlags(nw_video.platform->window) &
         (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED))) {
        return;
    }
    NwResolution px = { e->window.data1, e->window.data2 };
    if (!nw_video_near(px, nw_video.asked)) {
        nw_video.asked = px;
        s->resolution = px;
    }
}

void nw_video_apply(const NwSettings *s, const NwSettings *was)
{
    if (s->vsync != was->vsync) {
        nw_video_vsync(s->vsync);
    }
    if (s->scale != was->scale || s->msaa != was->msaa || s->filter != was->filter || s->gems != was->gems) {
        nw_video_render(s);
    }
    if (s->draw_distance != was->draw_distance) {
        nw_wide_draw_distance(s->draw_distance);
    }
    if (s->fog != was->fog || s->blur != was->blur || s->haze != was->haze) {
        nw_fog_options(s->fog, s->blur, s->haze);
    }
    if (SDL_strcmp(s->gpu, was->gpu) != 0) {
        nw_gpu_prefer(s->gpu);
    }
    int w, h;
    nw_display_size(nw_video.platform->window, &w, &h);
    if (s->aspect != was->aspect || s->hud != was->hud) {
        nw_video_wide(s, h > 0 ? (float)w / (float)h : nw_video.aspect);
    }
#ifndef __EMSCRIPTEN__
    if (s->window == was->window && s->resolution.w == was->resolution.w && s->resolution.h == was->resolution.h) {
        return;
    }
    if (s->window != NW_WINDOW_WINDOWED) {
        nw_video.fullscreen = s->window;
    }
    bool windowed = nw_video_mode(s) == NW_WINDOW_WINDOWED && nw_video_mode(was) == NW_WINDOW_WINDOWED;
    if (windowed && s->resolution.w <= 0) {
        nw_video_autosize(nw_video_aspect(s));
    } else if (!windowed || !nw_video_near(s->resolution, (NwResolution){ w, h })) { /* not the drag that set it */
        nw_video_set(s);
    }
#endif
}
