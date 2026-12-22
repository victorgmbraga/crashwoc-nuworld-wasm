/* Nothing is fetched from C: the page loads what it needs from its own origin. */
#include "platform/http.h"

#include <SDL3/SDL.h>

bool nw_http_get(const char *url, const char *agent, int timeout_ms, char **body, int *status)
{
    (void)url;
    (void)agent;
    (void)timeout_ms;
    (void)body;
    (void)status;
    return SDL_SetError("no HTTP client in the browser build");
}

bool nw_http_download(const char *url, const char *agent, int timeout_ms, const char *path, uint64_t max,
                      NwHttpProgress progress, void *user)
{
    (void)url;
    (void)agent;
    (void)timeout_ms;
    (void)path;
    (void)max;
    (void)progress;
    (void)user;
    return SDL_SetError("no HTTP client in the browser build");
}
