#include "platform/launcher.h"

#include <SDL3/SDL.h>

bool nw_launcher_on(void)
{
    const char *value = SDL_getenv("RECOMPLAUNCHER");
    return value && SDL_strcmp(value, "1") == 0;
}
