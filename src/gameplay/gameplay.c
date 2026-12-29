#include "gameplay/gameplay.h"

#include <stdio.h>

#include <SDL3/SDL.h>

#include "gameplay/air.h"
#include "gameplay/bosspics.h"
#include "gameplay/cheats.h"
#include "gameplay/fixes.h"
#include "gameplay/ground.h"
#include "gameplay/jeep.h"
#include "gameplay/monkeybars.h"
#include "gameplay/nativemenu.h"
#include "gameplay/previews.h"
#include "gameplay/submarine.h"
#include "port/game.h"
#include "port/autosave.h"
#include "port/saves.h"

#define NW_GAMEPLAY_BACK_FRAMES 60

NwProfile nw_profile;

static SDL_SpinLock nw_profile_lock;
static bool nw_profile_asked;
static NwProfile nw_profile_ask;

void nw_profile_apply(const NwProfile *p)
{
    nw_profile = *p;
    nw_monkey_bars_apply();
    nw_air_apply();
    nw_ground_apply();
    nw_sub_apply();
    nw_jeep_apply();
    nw_fix_music_loops();
}

void nw_profile_request(const NwProfile *p)
{
    SDL_LockSpinlock(&nw_profile_lock);
    nw_profile_ask = *p;
    nw_profile_asked = true;
    SDL_UnlockSpinlock(&nw_profile_lock);
}

static void nw_profile_poll(void)
{
    SDL_LockSpinlock(&nw_profile_lock);
    bool asked = nw_profile_asked;
    NwProfile p = nw_profile_ask;
    nw_profile_asked = false;
    SDL_UnlockSpinlock(&nw_profile_lock);
    if (asked) {
        p.title_menu = nw_profile.title_menu; /* boot only */
        nw_profile = p;
        nw_monkey_bars_apply();
        nw_air_apply();
        nw_ground_apply();
        nw_sub_apply();
        nw_jeep_apply();
        nw_fix_music_loops();
        nw_boss_pics_apply();
        nw_previews_level();
    }
}

void nw_deviation_off(const char *sw)
{
    char message[128];
    snprintf(message, sizeof message, "gameplay: %s ran with its switch off", sw);
    nw_game_fatal(message);
}

static int nw_gameplay_back;

void nw_gameplay_rest(void)
{
    nw_autosave_finish();
    nw_gameplay_back = NW_GAMEPLAY_BACK_FRAMES;
}

void nw_gameplay_swap(void)
{
    if (nw_gameplay_back && (nw_native_pause() || nw_gameplay_back == 1)) {
        nw_gameplay_back = 0;
    } else if (nw_gameplay_back) {
        nw_gameplay_back--;
    }
    nw_profile_poll();
    nw_cheats_swap();
    nw_autosave_poll();
    nw_saves_import_poll();
}
