#ifndef NUWORLD_PLATFORM_ANDROIDLOWER_H
#define NUWORLD_PLATFORM_ANDROIDLOWER_H

#include <SDL3/SDL.h>

#if defined(SDL_PLATFORM_ANDROID) && defined(NW_WITH_GAME)
void nw_android_lower_start(void);
#else
static inline void nw_android_lower_start(void)
{
}
#endif

#endif
