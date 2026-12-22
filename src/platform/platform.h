/* Owned by the main/render thread. */
#ifndef NUWORLD_PLATFORM_PLATFORM_H
#define NUWORLD_PLATFORM_PLATFORM_H

#include <stdbool.h>

#include <SDL3/SDL.h>

typedef struct NwPlatform {
    SDL_Window *window;
    SDL_GLContext gl;
} NwPlatform;

bool nw_platform_init(NwPlatform *p, const char *title, int width, int height);
void nw_platform_shutdown(NwPlatform *p);
void nw_platform_gl_debug(bool on);
/* A message box; in a browser, the page's. */
void nw_platform_alert(const char *msg, SDL_Window *window);

#endif
