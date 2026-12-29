#ifndef NUWORLD_PLATFORM_UPDATE_H
#define NUWORLD_PLATFORM_UPDATE_H

#include <stdbool.h>
#include <stddef.h>

#include <SDL3/SDL.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NW_UPDATE_REPO "denzi-gh/crashwoc-nuworld"
#define NW_UPDATE_STAGE ".update"
#define NW_UPDATE_JOURNAL "replaced.txt"
#define NW_UPDATE_OLD ".old"
#ifdef _WIN32
#define NW_UPDATE_UPDATER "NuWorldUpdater.exe"
#elif defined(__APPLE__)
#define NW_UPDATE_UPDATER "Contents/MacOS/NuWorldUpdater"
#else
#define NW_UPDATE_UPDATER "NuWorldUpdater"
#endif

/* Main thread. The first on starts the check against version, the build's x.y.z; off hides what it found. */
void nw_update_enable(bool on, const char *version);
/* Any thread. */
bool nw_update_available(void);
/* Any thread: the release's page opens in the browser on the next nw_update_poll. */
void nw_update_open(void);

typedef enum NwUpdateNotice {
    NW_UPDATE_QUIET,
    NW_UPDATE_OUT,
    NW_UPDATE_LOADS,
    NW_UPDATE_FAILS,
    NW_UPDATE_FULL,
} NwUpdateNotice;

typedef struct NwUpdateState {
    NwUpdateNotice notice;
    int percent;
    bool tap;
} NwUpdateState;

void nw_update_show(const NwUpdateState *state);
NwUpdateState nw_update_shown(void);
void nw_update_ask(void);
bool nw_update_asked(void);
/* Main thread: opens a requested page and minimizes a fullscreen window for it. */
bool nw_update_poll(SDL_Window *window);

void nw_update_args(int argc, char **argv);
bool nw_update_installs(void);
/* A downloaded app runs from a read-only copy until it is moved, and so does one in the disk image. */
bool nw_update_needs_move(void);
void nw_update_install(void);
void nw_update_cleanup(const char *home);

/* The .app on macOS, else the program's folder; ends with a separator. */
char *nw_update_home(void);
bool nw_update_is_app(const char *home);
/* An app in Gatekeeper's read-only copy or on a mounted volume, such as the disk image. */
bool nw_update_must_move(const char *home);
char *nw_update_app_of(const char *program);
/* In home, but beside an .app: its signature covers every file. */
char *nw_update_stage(const char *home);

bool nw_update_tag(const char *json, char *out, size_t cap);
/* Each 1 to 3 dotted numbers after an optional v; *order <0, 0 or >0 as a is older, the same or newer. */
bool nw_update_compare(const char *a, const char *b, int *order);

#ifdef __cplusplus
}
#endif

#endif
