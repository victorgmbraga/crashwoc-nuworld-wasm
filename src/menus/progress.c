#include "menus/progress.h"

#include <SDL3/SDL.h>

#define NW_WON_CRYSTAL 0x0008u
#define NW_WON_CRATE_GEM 0x0010u
#define NW_WON_GEM 0x0020u /* then as in NwLevelGem */
#define NW_WON_BOSS 0x0800u
#define NW_ROOM_OPEN 1
#define NW_ROOM_CRYSTALS 2
#define NW_ROOM_BEATEN 4
#define NW_BONUS_ROOM (NW_ROOMS - 1)
#define NW_BOSS_CARD (NW_ROOM_CARDS - 1)

#define NW_GRADE_INFO(id, ...) { __VA_ARGS__ },
const NwGradeInfo nw_grades[NW_GRADE_COUNT] = { NW_GRADES(NW_GRADE_INFO) };
#undef NW_GRADE_INFO

/* from OpenGame() */
static NwLevelGem nw_progress_gem(int level)
{
    switch (level) {
    case 4:
    case 5:
    case 9:
    case 12:
    case 14:
    case 20:
    case 27:
    case 28:
    case 29:
    case 32:
    case 33: return NW_LEVEL_GEM_CLEAR;
    case 1: return NW_LEVEL_GEM_RED;
    case 17: return NW_LEVEL_GEM_GREEN;
    case 7: return NW_LEVEL_GEM_BLUE;
    case 19: return NW_LEVEL_GEM_YELLOW;
    case 10: return NW_LEVEL_GEM_PURPLE;
    default: return NW_LEVEL_GEM_NONE;
    }
}

static NwLevelGem nw_progress_gem_won(uint32_t flags)
{
    for (int g = NW_LEVEL_GEM_CLEAR; g < NW_LEVEL_GEM_COUNT; g++) {
        if (flags & (NW_WON_GEM << (g - NW_LEVEL_GEM_CLEAR))) {
            return (NwLevelGem)g;
        }
    }
    return NW_LEVEL_GEM_NONE;
}

static int nw_progress_best(const NwGradeInfo *grades, int n, uint32_t flags)
{
    while (n > 0 && !(flags & grades[n - 1].flag)) {
        n--;
    }
    return n - 1;
}

static void nw_progress_add(NwCount *c, bool can, bool won)
{
    c->all += can;
    c->won += won;
}

static int nw_progress_items(const NwGradeInfo *grades, int n, int level, int room, uint32_t flags, NwLevelItems *can,
                             NwLevelItems *won)
{
    int best = nw_progress_best(grades, n, flags);
    *can = (NwLevelItems){ room < NW_BONUS_ROOM, true, true, nw_progress_gem(level) };
    *won = (NwLevelItems){ flags & NW_WON_CRYSTAL, flags & NW_WON_CRATE_GEM, best >= 0, nw_progress_gem_won(flags) };
    return best;
}

void nw_progress_count(NwProgress *p, const NwGradeInfo *grades, int ngrades, const NwLevelFacts *levels,
                       const uint32_t *flags, int nlevels, int level)
{
    SDL_zerop(p);
    p->best = -1;
    p->grades = SDL_min(ngrades, NW_GRADES_MOST);
    for (int g = 0; g < p->grades; g++) {
        p->grade[g].object = grades[g].object;
    }
    for (int i = 0; i < nlevels; i++) {
        if (levels[i].room < 0) {
            continue;
        }
        if (levels[i].boss) {
            nw_progress_add(&p->percent, true, flags[i] & NW_WON_BOSS);
            continue;
        }
        NwLevelItems can, won;
        int best = nw_progress_items(grades, p->grades, i, levels[i].room, flags[i], &can, &won);
        nw_progress_add(&p->crystals, can.crystal, won.crystal);
        nw_progress_add(&p->crate_gems, can.crate_gem, won.crate_gem);
        nw_progress_add(&p->clear_gems, can.gem == NW_LEVEL_GEM_CLEAR, won.gem == NW_LEVEL_GEM_CLEAR);
        nw_progress_add(&p->gems, can.crate_gem, won.crate_gem);
        nw_progress_add(&p->gems, can.gem != NW_LEVEL_GEM_NONE, won.gem != NW_LEVEL_GEM_NONE);
        nw_progress_add(&p->relics, can.relic, won.relic);
        p->gem[won.gem] = won.gem != NW_LEVEL_GEM_NONE;
        if (best >= 0) {
            p->grade[best].won++;
        }
        if (i == level) {
            p->can = can;
            p->won = won;
            p->best = best;
        }
    }
    p->percent.all += p->crystals.all + p->relics.all + p->gems.all;
    p->percent.won += p->crystals.won + p->relics.won + p->gems.won;
}

static void nw_card_lock(NwLevelCard *c, bool on, NwLockKind kind, int boss, int won, int all)
{
    if (on) {
        c->lock[c->locks++] = (NwLock){ kind, boss, { won, all } };
    }
}

static void nw_room_locks(NwRoom *r, const NwRoomFacts *rooms, int room, int relics)
{
    const int done = rooms[room].flags & (NW_ROOM_CRYSTALS | NW_ROOM_BEATEN);
    const bool bonus = room == NW_BONUS_ROOM;
    for (int i = 0; i < NW_ROOM_CARDS; i++) {
        NwLevelCard *c = &r->card[i];
        const int needed = (i + 1) * NW_ROOM_NEEDS;
        if (c->level < 0) {
            continue;
        }
        nw_card_lock(c, !r->open && room > 0, NW_LOCK_BOSS, rooms[SDL_max(room, 1) - 1].level[NW_BOSS_CARD], 0, 0);
        nw_card_lock(c, bonus && relics < needed, NW_LOCK_RELICS, -1, relics, needed);
        nw_card_lock(c, c->boss && !done, NW_LOCK_CRYSTALS, -1, r->crystals.won, NW_ROOM_NEEDS);
        nw_card_lock(c, !bonus && !c->boss && done == NW_ROOM_CRYSTALS, NW_LOCK_BOSS, rooms[room].level[NW_BOSS_CARD],
                     0, 0);
        c->open = r->open && !c->locks;
    }
}

void nw_progress_rooms(NwProgress *p, const NwGradeInfo *grades, const NwRoomFacts *rooms, const uint32_t *flags,
                       const NwLevelTimes *times, int relics)
{
    for (int room = 0; room < NW_ROOMS; room++) {
        NwRoom *r = &p->room[room];
        SDL_zerop(r);
        r->open = rooms[room].flags & NW_ROOM_OPEN;
        for (int i = 0; i < NW_ROOM_CARDS; i++) {
            NwLevelCard *c = &r->card[i];
            const int level = c->level = room == NW_BONUS_ROOM && i == NW_BOSS_CARD ? -1 : rooms[room].level[i];
            c->best = -1;
            c->boss = level >= 0 && i == NW_BOSS_CARD;
            if (level < 0) {
                continue;
            }
            if (c->boss) {
                c->beaten = flags[level] & NW_WON_BOSS;
                continue;
            }
            c->best = nw_progress_items(grades, p->grades, level, room, flags[level], &c->can, &c->won);
            c->time = times[level];
            nw_progress_add(&r->crystals, c->can.crystal, c->won.crystal);
            nw_progress_add(&r->crate_gems, c->can.crate_gem, c->won.crate_gem);
            nw_progress_add(&r->gems, c->can.gem != NW_LEVEL_GEM_NONE, c->won.gem != NW_LEVEL_GEM_NONE);
            nw_progress_add(&r->relics, c->can.relic, c->won.relic);
        }
        nw_room_locks(r, rooms, room, relics);
    }
}

void nw_progress_start(NwProgress *p, int level, int hub, int last_hub)
{
    p->start = (NwPlace){ hub >= 0 ? hub : SDL_max(last_hub, 0), 0 };
    for (int room = 0; room < NW_ROOMS; room++) {
        for (int i = 0; i < NW_ROOM_CARDS; i++) {
            if (level >= 0 && p->room[room].card[i].level == level) {
                p->start = (NwPlace){ room, i };
            }
        }
    }
}

static int nw_card_missing(const NwLevelCard *c)
{
    const bool gem = c->can.gem != NW_LEVEL_GEM_NONE && c->won.gem == NW_LEVEL_GEM_NONE;
    return (c->can.crystal && !c->won.crystal) + (c->can.crate_gem && !c->won.crate_gem) + gem +
           (c->can.relic && !c->won.relic);
}

NwStatus nw_card_status(const NwLevelCard *c, int *missing)
{
    *missing = nw_card_missing(c);
    if (!c->open) {
        return NW_STATUS_LOCKED;
    }
    if (c->boss) {
        return c->beaten ? NW_STATUS_BEATEN : NW_STATUS_NONE;
    }
    if (!c->won.crystal && !c->won.crate_gem && !c->won.gem && !c->won.relic) {
        return NW_STATUS_NEW;
    }
    return *missing ? NW_STATUS_MISSING : NW_STATUS_TIME;
}

static int nw_card_grade(const NwLevelCard *c, int grades, int from)
{
    while (from < grades && !c->time.grade[from]) {
        from++;
    }
    return from < grades ? from : -1;
}

int nw_card_rows(const NwLevelCard *c, int grades, NwNeedRow row[NW_CARD_ROWS])
{
    const NwLevelItems *can = &c->can, *won = &c->won;
    const int next = nw_card_grade(c, grades, c->best + 1);
    int n = 0;
    if (can->crystal && !won->crystal) {
        row[n++] = (NwNeedRow){ NW_NEED_CRYSTAL, -1, false };
    }
    if (can->crate_gem && !won->crate_gem) {
        row[n++] = (NwNeedRow){ NW_NEED_CRATE_GEM, -1, false };
    }
    if (can->gem && !won->gem) {
        row[n++] = (NwNeedRow){ NW_NEED_GEM, -1, false };
    }
    if (can->relic && !won->relic) {
        row[n++] = (NwNeedRow){ NW_NEED_RELIC, next, can->crystal && !won->crystal };
    } else if (can->relic && next >= 0) {
        row[n++] = (NwNeedRow){ NW_NEED_NEXT_RELIC, next, false };
    }
    return n;
}

void nw_card_time(char *text, size_t size, int time)
{
    if (time > 0) {
        time /= 3;
        SDL_snprintf(text, size, "%d:%02d.%02d", time / 6000, time / 100 % 60, time % 100);
    } else {
        SDL_strlcpy(text, "-:--.--", size);
    }
}
