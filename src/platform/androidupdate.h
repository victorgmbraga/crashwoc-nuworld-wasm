#ifndef NUWORLD_PLATFORM_ANDROIDUPDATE_H
#define NUWORLD_PLATFORM_ANDROIDUPDATE_H

#include <stdbool.h>

#include <SDL3/SDL.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(SDL_PLATFORM_ANDROID) && defined(NW_WITH_GAME)
void nw_android_update_enable(bool on);
void nw_android_update_frame(bool title, void (*keep)(void *user), void *user);
bool nw_android_update_trusted(void);
bool nw_android_update_trust(void);
#else
static inline void nw_android_update_enable(bool on)
{
    (void)on;
}

static inline void nw_android_update_frame(bool title, void (*keep)(void *user), void *user)
{
    (void)title, (void)keep, (void)user;
}

static inline bool nw_android_update_trusted(void)
{
    return true;
}

static inline bool nw_android_update_trust(void)
{
    return false;
}
#endif

#ifdef __cplusplus
}
#endif

#endif
