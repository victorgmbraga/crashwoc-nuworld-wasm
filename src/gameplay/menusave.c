#include "gameplay/menusave.h"

#include <SDL3/SDL.h>

#include "nu_types.h"
#include "game/gametypes.h"
#include "port/autosave.h"
#include "port/names.h"
#include "port/options.h"

struct hdata_s {
    s8 level[6];
    s8 i_spl[2];
    u8 barrier;
    u8 i_gdeb;
    short sfx;
};

/* Declared by no header. */
extern struct game_s Game;
extern struct ldata_s LData[44];
extern struct hdata_s HData[6];
extern s32 LANGUAGEOPTION, Hub, last_hub;
void NewLanguage(s32 lang);

#define NW_LEVEL_BOSS 2
#define NW_LEVEL_HUB 0x25

_Static_assert(NW_LEVELS == sizeof(((struct game_s *)0)->level) / sizeof(struct level_s), "the save's levels");

static int nw_menusave_grade_time(int level, int grade)
{
    return grade < (int)SDL_arraysize(LData->time) ? (int)LData[level].time[grade] : 0;
}

static void nw_menusave_rooms(NwProgress *p, const uint32_t *flags, int level)
{
    NwRoomFacts rooms[NW_ROOMS];
    NwLevelTimes times[NW_LEVELS] = { 0 };
    for (int r = 0; r < NW_ROOMS; r++) {
        SDL_memcpy(rooms[r].level, HData[r].level, sizeof(rooms[r].level));
        rooms[r].flags = Game.hub[r].flags;
    }
    for (int i = 0; i < NW_LEVELS; i++) {
        times[i].best = (int)Game.level[i].time[0].itime;
        for (int grade = 0; grade < NW_GRADE_COUNT; grade++) {
            times[i].grade[grade] = nw_menusave_grade_time(i, grade);
        }
    }
    const bool hub = level == NW_LEVEL_HUB;
    nw_progress_rooms(p, nw_grades, rooms, flags, times, Game.relics);
    nw_progress_start(p, level, hub ? Hub : -1, hub ? last_hub : -1);
}

void nw_menusave_progress(NwProgress *p, int level)
{
    const struct game_s *g = &Game;
    NwLevelFacts facts[SDL_arraysize(g->level)];
    uint32_t flags[SDL_arraysize(g->level)];
    for (size_t i = 0; i < SDL_arraysize(flags); i++) {
        facts[i] = (NwLevelFacts){ (int8_t)LData[i].hub, (LData[i].flags & NW_LEVEL_BOSS) != 0 };
        flags[i] = g->level[i].flags;
    }
    nw_progress_count(p, nw_grades, NW_GRADE_COUNT, facts, flags, (int)SDL_arraysize(flags), level);
    nw_menusave_rooms(p, flags, level);
    const char *name = nw_names_of(g);
    while (*name == ' ') {
        name++;
    }
    SDL_strlcpy(p->name, name, sizeof(p->name));
    for (size_t n = SDL_strlen(p->name); n > 0 && p->name[n - 1] == ' '; n--) {
        p->name[n - 1] = '\0';
    }
}

void nw_menusave_options(NwSaveOptions *o)
{
    *o = (NwSaveOptions){
        .music = nw_options_volume(true),
        .sfx = nw_options_volume(false),
        .language = Game.language,
        .surround = Game.surround != 0,
        .autosave = nw_autosave_enabled(),
        .can_language = LANGUAGEOPTION != 0,
        .can_autosave = nw_autosave_active(),
        .newer_autosave = nw_autosave_newer(),
    };
}

bool nw_menusave_set(int row, int value)
{
    switch (row) {
    case NW_ROW_MUSIC:
    case NW_ROW_SFX:
        nw_options_set_volume(row == NW_ROW_MUSIC, value);
        return true;
    case NW_ROW_SURROUND:
        Game.surround = value != 0;
        return true;
    case NW_ROW_LANGUAGE:
        NewLanguage(value);
        return true;
    case NW_ROW_AUTOSAVE:
        if (value != NW_AUTOSAVE_OVER_NEWER) {
            return nw_autosave_set(value == NW_AUTOSAVE_ON);
        }
        nw_autosave_accept_rollback(true);
        return true;
    default:
        return false;
    }
}
