#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "frontend/settings.h"
#include "menulayout.h"
#include "menus/buttons.h"
#include "menus/menu.h"
#include "menus/options.h"
#include "menus/pause.h"
#include "menus/progress.h"
#include "menus/question.h"
#include "menus/rowtext.h"

#define UP 0x1000
#define RIGHT 0x2000
#define DOWN 0x4000
#define LEFT 0x8000
#define CROSS 0x40
#define TRIANGLE 0x10
#define SQUARE 0x80
#define CIRCLE 0x20
#define L1 0x4
#define R1 0x8
#define START 0x800

static int failures;

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); \
            failures++; \
        } \
    } while (0)

static float letters(const char *text, bool raw)
{
    float n = 0.0f;
    if (raw && text[0] && !text[1] && strchr("xtqrs", text[0])) {
        return 2.0f;
    }
    while (*text) {
        Uint32 c = raw ? (unsigned char)*text++ : SDL_StepUTF8(&text, NULL);
        n += c == ':' || c == '.' ? 0.5f : 1.0f;
    }
    return n;
}

static float wider(const char *text, bool raw)
{
    return letters(text, raw) * 1.7f;
}

static NwProgress progress;
static NwGameWords words;
static NwPaint paint;
static NwMenuView view;

static void view_of(NwMenuView *v, bool facts)
{
    memset(v, 0, sizeof(*v));
    nw_settings_defaults(&v->s);
    if (!facts) {
        return;
    }
    v->f.resolutions = NW_MENU_SIZES;
    for (int i = 0; i < NW_MENU_SIZES; i++) {
        v->f.resolution[i] = (NwResolution){ 10240 - 40 * i, 4320 - 20 * i };
    }
    v->f.cards = 2;
    SDL_strlcpy(v->f.card[0], "Geforce RTX 5090 Laptop GPU With A Name Of 48 Mm", sizeof(v->f.card[0]));
    SDL_strlcpy(v->f.card[1], "Slow Card", sizeof(v->f.card[1]));
    SDL_strlcpy(v->f.card_used, v->s.gpu, sizeof(v->f.card_used));
    v->f.can_pick_card = v->f.play = true;
    v->f.custom = v->s.movement;
    v->f.custom.monkey_bar_speed++;
    v->save = (NwSaveOptions){ .music = 80, .sfx = 80, .can_language = true, .can_autosave = true };
}

static NwMenuIn menu_in(void)
{
    const char **word = (const char **)&words;
    for (size_t i = 0; i < sizeof(words) / sizeof(*word); i++) {
        word[i] = "WWWWWWWW";
    }
    words.level = "PAS DE FUMEE SANS BANDICOOT";
    words.restart_trial = "REESSAYER CONTRE LA MONTRE";
    words.on = "WWW";
    words.off = "WWWW";
    words.surround = words.languages[5] = "WWWWWWWWWW";
    for (int i = 0; i < NW_LEVELS; i++) {
        words.levels[i] = "PAS DE FUMEE SANS BANDICOOT";
    }
    view_of(&view, true);
    return (NwMenuIn){ .desktop = "WINDOWS", .version = "NUWORLD V10.10.10 TEST 1234567-DIRTY",
                       .width = 1280.0f, .progress = &progress, .view = &view, .game = &words,
                       .measure = letters };
}

static NwMenuOut tap(NwMenu *m, const NwMenuIn *in, uint16_t bits)
{
    NwMenuOut out, idle;
    nw_menu_step(m, in, bits, bits, &out);
    nw_menu_step(m, in, 0, 0, &idle);
    CHECK(idle.act == NW_ACT_NONE && idle.sound == NW_SOUND_NONE);
    return out;
}

static NwMenu open_menu(const NwMenuIn *in, int screen, int arg)
{
    NwMenu m;
    NwMenuOut out;
    nw_menu_open(&m, in, screen, arg);
    nw_menu_step(&m, in, 0, 0, &out);
    return m;
}

static const NwPaintItem *painted(const char *text)
{
    for (int i = 0; i < paint.n; i++) {
        if (paint.item[i].kind == NW_PAINT_TEXT && strcmp(paint.item[i].text, text) == 0) {
            return &paint.item[i];
        }
    }
    return NULL;
}

static bool bar_item(const NwPaintItem *i)
{
    return i->slot >> 24 == NW_SCREEN_SHARED && !layout_version(i);
}

static const char *chosen(const NwMenu *m, const NwMenuIn *in)
{
    static char text[sizeof(paint.item[0].text)];
    int n = 0;
    nw_menu_draw(m, in, &paint);
    for (int i = 0; i < paint.n; i++) {
        if (paint.item[i].tone == NW_TONE_SELECTED) {
            SDL_strlcpy(text, paint.item[i].text, sizeof(text));
            n++;
        }
    }
    CHECK(n == 1);
    return text;
}

static void keys(void)
{
    static const struct {
        uint16_t bit;
        uint32_t key;
        bool repeats;
    } all[] = {
        { UP, NW_KEY_UP, true },           { DOWN, NW_KEY_DOWN, true },        { LEFT, NW_KEY_LEFT, true },
        { RIGHT, NW_KEY_RIGHT, true },     { CROSS, NW_KEY_OK, false },        { TRIANGLE, NW_KEY_BACK, false },
        { START, NW_KEY_START, false },    { L1, NW_KEY_PREV, false },         { R1, NW_KEY_NEXT, false },
        { SQUARE, NW_KEY_EXTRA, false },   { CIRCLE, NW_KEY_OTHER, false },
    };
    for (size_t i = 0; i < SDL_arraysize(all); i++) {
        NwMenu m = { 0 };
        for (int t = 0; t < 60; t++) {
            uint32_t key = nw_menu_key(&m, all[i].bit, t ? 0 : all[i].bit);
            bool due = t == 0 || (all[i].repeats && t >= 22 && (t - 22) % 6 == 0);
            if (key != (due ? all[i].key | (t ? NW_KEY_AGAIN : 0) : 0)) {
                fprintf(stderr, "key %04x in tick %d: %x\n", all[i].bit, t, (unsigned)key);
                failures++;
            }
        }
        CHECK(nw_menu_key(&m, 0, 0) == 0);
        CHECK(nw_menu_key(&m, all[i].bit, all[i].bit) == all[i].key);

        bool acts = all[i].bit == CROSS || all[i].bit == TRIANGLE || all[i].bit == START;
        m = (NwMenu){ .fresh = true };
        CHECK(nw_menu_key(&m, all[i].bit, all[i].bit) == (acts ? 0 : all[i].key));
        CHECK(nw_menu_key(&m, all[i].bit, all[i].bit) == all[i].key);

        m = (NwMenu){ .fresh = true };
        for (int t = 0; t < 60; t++) {
            CHECK(nw_menu_key(&m, all[i].bit, 0) == 0);
        }
        CHECK(nw_menu_key(&m, 0, 0) == 0);
        CHECK(nw_menu_key(&m, all[i].bit, all[i].bit) == all[i].key);
        for (int t = 1; t <= 22; t++) {
            CHECK(nw_menu_key(&m, all[i].bit, 0) == (t == 22 && all[i].repeats ? all[i].key | NW_KEY_AGAIN : 0));
        }
    }
    NwMenu m = { 0 };
    CHECK(nw_menu_key(&m, UP | DOWN, UP | DOWN) == 0);
    CHECK(nw_menu_key(&m, LEFT | RIGHT, LEFT | RIGHT) == 0);
    CHECK(nw_menu_key(&m, 0, 0) == 0);
    CHECK(nw_menu_key(&m, UP | DOWN | LEFT, UP | DOWN | LEFT) == NW_KEY_LEFT);
    CHECK(nw_menu_key(&m, 0, 0) == 0);
    CHECK(nw_menu_key(&m, UP | LEFT, UP | LEFT) == NW_KEY_UP);
    CHECK(nw_menu_key(&m, 0, 0) == 0);
    CHECK(nw_menu_key(&m, DOWN, DOWN) == NW_KEY_DOWN);
    CHECK(nw_menu_key(&m, DOWN | RIGHT, RIGHT) == 0);
    CHECK(nw_menu_key(&m, RIGHT, 0) == 0);
    CHECK(nw_menu_key(&m, 0, 0) == 0);
    CHECK(nw_menu_key(&m, DOWN | CROSS, DOWN | CROSS) == NW_KEY_DOWN);
    for (int t = 1; t < 22; t++) {
        CHECK(nw_menu_key(&m, DOWN, 0) == 0);
    }
    CHECK(nw_menu_key(&m, DOWN | CROSS, CROSS) == NW_KEY_OK);
    CHECK(nw_menu_key(&m, CROSS | TRIANGLE, CROSS | TRIANGLE) == NW_KEY_OK);
}

static void stack(void)
{
    NwMenuIn in = menu_in();
    NwMenu m, before;
    NwMenuOut out;

    nw_menu_open(&m, &in, NW_SCREEN_PAUSE, 0);
    nw_menu_step(&m, &in, CROSS, CROSS, &out);
    CHECK(out.act == NW_ACT_NONE && out.sound == NW_SOUND_NONE);
    nw_menu_step(&m, &in, CROSS, 0, &out);
    CHECK(out.act == NW_ACT_NONE);

    m = open_menu(&in, NW_SCREEN_PAUSE, 0);
    out = tap(&m, &in, TRIANGLE);
    CHECK(out.act == NW_ACT_RESUME && out.sound == NW_SOUND_BACK && nw_menu_is_open(&m));
    before = m;
    for (int i = 0; i < 16; i++) {
        nw_menu_step(&m, &in, (uint16_t)(1 << i), (uint16_t)(1 << i), &out);
        CHECK(out.act == NW_ACT_NONE && out.sound == NW_SOUND_NONE && !out.pop && out.push == NW_SCREEN_NONE);
    }
    CHECK(memcmp(&m, &before, sizeof(m)) == 0);
    nw_menu_close(&m);
    CHECK(!nw_menu_is_open(&m) && nw_menu_top(&m) == NW_SCREEN_NONE);
    nw_menu_step(&m, &in, CROSS, CROSS, &out);
    CHECK(out.act == NW_ACT_NONE && !nw_menu_is_open(&m));
    nw_menu_draw(&m, &in, &paint);
    CHECK(paint.n == 0);

    m = open_menu(&in, NW_SCREEN_PAUSE, 0);
    CHECK(tap(&m, &in, START).act == NW_ACT_RESUME);
    for (int screen = 0; screen < NW_SCREEN_COUNT; screen++) {
        m = open_menu(&in, screen, 0);
        CHECK(nw_menu_top(&m) == screen && tap(&m, &in, START).act == NW_ACT_RESUME);
        m = open_menu(&in, screen, 0);
        m.depth = 1;
        for (int i = 1; i < NW_MENU_DEPTH; i++) {
            m.slot[i] = m.slot[0];
            m.depth++;
        }
        out = tap(&m, &in, START);
        CHECK(out.act == NW_ACT_RESUME && out.sound == NW_SOUND_BACK && m.depth == NW_MENU_DEPTH);
    }

    m = open_menu(&in, NW_SCREEN_PAUSE, 0);
    tap(&m, &in, UP);
    for (int i = 1; i < NW_MENU_DEPTH; i++) {
        m.slot[m.depth++] = m.slot[0];
    }
    before = m;
    out = tap(&m, &in, CROSS);
    CHECK(out.sound == NW_SOUND_NONE && m.depth == NW_MENU_DEPTH);
    CHECK(memcmp(m.slot, before.slot, sizeof(m.slot)) == 0);

    memset(&m, 0xA5, sizeof(m));
    nw_menu_open(&m, &in, NW_SCREEN_QUESTION, NW_ASK_TITLE);
    before = m;
    memset(&m, 0, sizeof(m));
    nw_menu_open(&m, &in, NW_SCREEN_QUESTION, NW_ASK_TITLE);
    CHECK(memcmp(&m, &before, sizeof(m)) == 0);
}

typedef struct Place {
    const char *name;
    bool in_hub, time_trial;
    const char *desktop;
    int level;
    int rows;
} Place;

static const Place places[] = {
    { "level", false, false, "WINDOWS", 0, 5 },       { "boss", false, false, "MACOS", 21, 5 },
    { "bonus level", false, false, "LINUX", 27, 5 },  { "trial", false, true, "WINDOWS", 11, 6 },
    { "warp room", true, false, "WINDOWS", 37, 5 },   { "level, no desktop", false, false, NULL, 0, 4 },
    { "trial, no desktop", false, true, NULL, 0, 5 }, { "warp room, no desktop", true, false, NULL, 37, 4 },
};

static NwLevelFacts level_facts[44];
static NwRoomFacts room_facts[NW_ROOMS];
static NwLevelTimes level_times[NW_LEVELS];
static uint32_t level_flags[44];

static void facts(void)
{
    static const signed char rooms[6][6] = {
        { 7, 13, 11, 17, 4, 21 }, { 8, 34, 12, 18, 2, 23 },  { 10, 14, 3, 0, 15, 22 },
        { 5, 20, 26, 6, 30, 24 }, { 1, 19, 16, 31, 33, 25 }, { 27, 28, 29, 32, 9, -1 },
    };
    for (int r = 0; r < NW_ROOMS; r++) {
        memcpy(room_facts[r].level, rooms[r], sizeof(room_facts[r].level));
        room_facts[r].flags = r == 0;
    }
    for (int i = 0; i < 44; i++) {
        level_facts[i] = (NwLevelFacts){ -1, i >= 21 && i <= 25 };
    }
    for (int r = 0; r < 6; r++) {
        for (int k = 0; k < 6; k++) {
            if (rooms[r][k] >= 0) {
                level_facts[rooms[r][k]].room = (int8_t)r;
            }
        }
    }
}

static uint32_t random_state = 1;

static uint32_t random_bits(void)
{
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return random_state;
}

static void count_save(const NwGradeInfo *grades, int ngrades, int level)
{
    nw_progress_count(&progress, grades, ngrades, level_facts, level_flags, 44, level);
    nw_progress_rooms(&progress, grades, room_facts, level_flags, level_times, progress.relics.won);
    nw_progress_start(&progress, level, -1, -1);
    SDL_strlcpy(progress.name, "MMMMMMMMMMMMMMM", sizeof(progress.name));
}

static void save_of(bool all, const NwGradeInfo *grades, int ngrades, int level)
{
    memset(level_flags, 0, sizeof(level_flags));
    for (int i = 0; all && i < 44; i++) {
        NwProgress g;
        nw_progress_count(&g, grades, ngrades, level_facts, level_flags, 44, i);
        level_flags[i] = level_facts[i].boss ? 0x800 : g.can.relic ? 0x10u | grades[ngrades - 1].flag : 0;
        level_flags[i] |= g.can.crystal ? 8 : 0;
        level_flags[i] |= g.can.gem != NW_LEVEL_GEM_NONE ? 0x20u << (g.can.gem - NW_LEVEL_GEM_CLEAR) : 0;
    }
    for (int r = 0; r < NW_ROOMS; r++) {
        room_facts[r].flags = all ? 7 : r == 0;
    }
    for (int i = 0; i < NW_LEVELS; i++) {
        level_times[i].best = all ? 179999 : 0;
        for (int k = 0; k < NW_GRADES_MOST; k++) {
            level_times[i].grade[k] = 179999;
        }
    }
    count_save(grades, ngrades, level);
}

static void random_save(const NwGradeInfo *grades, int ngrades, int level)
{
    const uint32_t kind = random_bits() >> 8;
    uint32_t won = 0;
    for (int i = 0; i < ngrades; i++) {
        won |= grades[i].flag;
    }
    for (int i = 0; i < 44; i++) {
        const uint32_t some = kind % 4 == 0   ? 0xFFFFFFFFu
                              : kind % 4 == 1 ? random_bits()
                                              : random_bits() & random_bits();
        level_flags[i] = some >> 8 & (0xFF8u | won);
    }
    for (int r = 0; r < NW_ROOMS; r++) {
        room_facts[r].flags = (uint8_t)(kind % 8 == 0 ? 7 : random_bits() >> 8 & 7);
    }
    for (int i = 0; i < NW_LEVELS; i++) {
        level_times[i].best = random_bits() >> 8 & 1 ? (int)(random_bits() >> 14) : 0;
        for (int k = 0; k < NW_GRADES_MOST; k++) {
            level_times[i].grade[k] = random_bits() >> 8 & 7 ? (int)(random_bits() >> 8) % 180000 : 0;
        }
    }
    count_save(grades, ngrades, level);
}

static void check_row(const NwMenuIn *in)
{
    const float x = paint.left + paint.margin;
    const NwPaintItem *row = NULL, *wumpa = NULL;
    int rows = 0, wumpas = 0;
    for (int i = 0; i < paint.n; i++) {
        const NwPaintItem *t = &paint.item[i];
        if (t->kind == NW_PAINT_MODEL && t->model == NW_MODEL_WUMPA) {
            wumpa = t;
            wumpas++;
        }
        if (t->kind != NW_PAINT_TEXT || t->x < x + 40.0f || t->x > x + 60.0f || bar_item(t)) {
            continue;
        }
        rows++;
        row = t->tone == NW_TONE_SELECTED ? t : row;
        for (int k = 0; k < paint.n; k++) {
            const NwPaintItem *o = &paint.item[k];
            CHECK(o->kind != NW_PAINT_RECT || o->layer == NW_LAYER_BACK || !layout_crosses(o, t));
        }
    }
    int count, shown = 0;
    const NwPauseRow *table = nw_pause_rows(&count);
    for (int i = 0; i < count; i++) {
        shown += nw_pause_shown(&table[i], in);
    }
    CHECK(rows == shown && wumpas == 1 && row && wumpa);
    if (row && wumpa) {
        CHECK(wumpa->x == x && wumpa->x + wumpa->w < row->x && !wumpa->dark);
        CHECK(SDL_fabsf(wumpa->y + wumpa->h * 0.5f - row->y - row->h * 0.5f) < 0.01f);
    }
}

static void pause_rows(void)
{
    for (size_t k = 0; k < SDL_arraysize(places); k++) {
        const Place *at = &places[k];
        NwMenuIn in = menu_in();
        in.in_hub = at->in_hub;
        in.time_trial = at->time_trial;
        in.desktop = at->desktop;
        save_of(false, nw_grades, NW_GRADE_COUNT, at->level);

        int count, shown = 0, n = 0;
        const NwPauseRow *rows = nw_pause_rows(&count);
        NwMenuAct acts[16];
        int pushes[16];
        for (int i = 0; i < count; i++) {
            if (nw_pause_shown(&rows[i], &in)) {
                CHECK(shown < 16);
                pushes[shown] = rows[i].push;
                acts[shown++] = rows[i].act;
            }
        }
        CHECK(shown == at->rows);
        CHECK(acts[0] == (at->time_trial ? NW_ACT_RESTART : NW_ACT_RESUME));
        CHECK(acts[shown - 1] == (at->desktop ? NW_ACT_DESKTOP : at->in_hub ? NW_ACT_TITLE : NW_ACT_WARP_ROOM));
        for (n = 0; n < shown; n++) {
            for (int way = 0; way < 2; way++) {
                NwMenu m = open_menu(&in, NW_SCREEN_PAUSE, 0);
                for (int i = 0; i < (way ? shown - n : n); i++) {
                    CHECK(tap(&m, &in, way ? UP : DOWN).sound == NW_SOUND_MOVE);
                }
                char row[72];
                SDL_strlcpy(row, chosen(&m, &in), sizeof(row));
                check_row(&in);
                NwMenuOut out = tap(&m, &in, CROSS);
                CHECK(out.sound == NW_SOUND_OK);
                if (pushes[n] == NW_SCREEN_NONE) {
                    CHECK(out.act == acts[n] && nw_menu_top(&m) == NW_SCREEN_PAUSE);
                    CHECK(tap(&m, &in, CROSS).act == NW_ACT_NONE);
                    continue;
                }
                if (pushes[n] != NW_SCREEN_QUESTION) {
                    CHECK(out.act == NW_ACT_NONE && acts[n] == NW_ACT_NONE && nw_menu_top(&m) == pushes[n]);
                    out = tap(&m, &in, TRIANGLE);
                    CHECK(out.act == NW_ACT_NONE && out.sound == NW_SOUND_BACK && nw_menu_top(&m) == NW_SCREEN_PAUSE);
                    CHECK(strcmp(chosen(&m, &in), row) == 0);
                    continue;
                }
                CHECK(out.act == NW_ACT_NONE && nw_menu_top(&m) == NW_SCREEN_QUESTION);
                NwMenu asked = m;

                out = tap(&m, &in, CROSS);
                CHECK(out.act == NW_ACT_NONE && nw_menu_top(&m) == NW_SCREEN_PAUSE);
                CHECK(strcmp(chosen(&m, &in), row) == 0);

                m = asked;
                tap(&m, &in, RIGHT);
                out = tap(&m, &in, TRIANGLE);
                CHECK(out.act == NW_ACT_NONE && out.sound == NW_SOUND_BACK && nw_menu_top(&m) == NW_SCREEN_PAUSE);

                static const uint16_t ways[] = { UP, DOWN, LEFT, RIGHT };
                for (size_t d = 0; d < SDL_arraysize(ways); d++) {
                    m = asked;
                    CHECK(tap(&m, &in, ways[d]).sound == NW_SOUND_MOVE);
                    NwMenu yes = m;
                    out = tap(&m, &in, CROSS);
                    CHECK(out.act == acts[n] && out.sound == NW_SOUND_OK && nw_menu_top(&m) == NW_SCREEN_QUESTION);
                    CHECK(tap(&m, &in, CROSS).act == NW_ACT_NONE);
                    tap(&yes, &in, ways[d]);
                    CHECK(tap(&yes, &in, CROSS).act == NW_ACT_NONE && nw_menu_top(&yes) == NW_SCREEN_PAUSE);
                }
            }
        }
        NwMenu m = open_menu(&in, NW_SCREEN_PAUSE, 0);
        tap(&m, &in, DOWN);
        CHECK(tap(&m, &in, TRIANGLE).act == NW_ACT_RESUME);
        nw_menu_open(&m, &in, NW_SCREEN_PAUSE, 0);
        NwMenu first = open_menu(&in, NW_SCREEN_PAUSE, 0);
        char row[72];
        SDL_strlcpy(row, chosen(&first, &in), sizeof(row));
        CHECK(strcmp(chosen(&m, &in), row) == 0);
    }
}

static void slots(void)
{
    NwMenuIn in = menu_in();
    save_of(false, nw_grades, NW_GRADE_COUNT, 0);
    words.resume = "RESUME";
    NwMenu m = open_menu(&in, NW_SCREEN_PAUSE, 0);
    nw_menu_draw(&m, &in, &paint);
    const NwPaintItem *item = painted("RESUME");
    CHECK(item != NULL);
    uint32_t slot = item ? item->slot : 0;
    float y = item ? item->y : 0.0f;
    in.time_trial = true;
    m = open_menu(&in, NW_SCREEN_PAUSE, 0);
    nw_menu_draw(&m, &in, &paint);
    item = painted("RESUME");
    CHECK(item && item->slot == slot && item->y > y && slot != 0);
}

static void check_words(const NwPaint *p, const char *what)
{
    for (int i = 0; i < p->n; i++) {
        const NwPaintItem *t = &p->item[i];
        if (t->kind != NW_PAINT_TEXT) {
            continue;
        }
        bool wide = t->slot >> 24 != NW_SCREEN_PAUSE;
        const bool page = t->slot >> 24 == NW_SCREEN_BUTTONS;
        float n = letters(t->text, t->raw), most = bar_item(t) ? 14.0f : page ? 64.0f : wide ? 44.0f : 30.0f;
        if (n > most || strstr(t->text, "(null)")) {
            fprintf(stderr, "%s: \"%s\" is %.1f letters of %.0f\n", what, t->text, n, most);
            failures++;
        }
    }
}

static void layout(void)
{
    static const float widths[] = { 960.0f, 1120.0f, 1152.0f, 1280.0f, 1680.0f, 2560.0f };
    static const NwGradeInfo four[] = { { 1, 3 }, { 2, 2 }, { 4, 1 }, { 0x1000, 1 } };
    int count;
    const NwPauseRow *table = nw_pause_rows(&count);
    NwPauseRow more[16];
    CHECK(count < 16);
    memcpy(more, table, (size_t)count * sizeof(*more));
    more[count] = (NwPauseRow){ NW_TEXT_GAME(resume), NW_PAUSE_ALWAYS, NW_SCREEN_NONE, 0, NW_ACT_NONE };
    int most = 0;
    for (int language = 0; language < NW_WORD_LANGUAGES; language++) {
        for (size_t w = 0; w < SDL_arraysize(widths); w++) {
            for (size_t k = 0; k < SDL_arraysize(places) * 4; k++) {
                const Place *at = &places[k / 4];
                bool all = k & 1, dev = k & 2;
                NwMenuIn in = menu_in();
                in.language = language;
                in.width = widths[w];
                in.in_hub = at->in_hub;
                in.time_trial = at->time_trial;
                in.desktop = at->desktop;
                save_of(all, dev ? four : nw_grades, dev ? 4 : NW_GRADE_COUNT, at->level);
                char what[128];
                SDL_snprintf(what, sizeof(what), "%s, language %d, width %.0f, %s, %d grades", at->name, language,
                             widths[w], all ? "all won" : "nothing won", progress.grades);
                NwMenu m = open_menu(&in, NW_SCREEN_PAUSE, 0);
                nw_menu_draw(&m, &in, &paint);
                failures += layout_wrong(&paint, what);
                check_words(&paint, what);
                char percent[16];
                SDL_snprintf(percent, sizeof(percent), "%d%%", progress.percent.won);
                const NwPaintItem *name = painted(progress.name), *number = painted(percent);
                CHECK(name && number && SDL_fabsf(name->y + name->h - number->y - number->h) < 0.01f);
                CHECK(!name || !number || name->x + name->w < number->x);
                most = SDL_max(most, paint.n);
                nw_paint_begin(&paint, in.width, in.measure);
                nw_pause_draw(more, count + 1, 1, &in, &paint);
                failures += layout_wrong(&paint, what);
                most = SDL_max(most, paint.n);
                for (int ask = 0; ask < NW_ASK_COUNT; ask++) {
                    m = open_menu(&in, NW_SCREEN_PAUSE, 0);
                    NwMenu q = open_menu(&in, NW_SCREEN_QUESTION, ask);
                    m.slot[m.depth++] = q.slot[0];
                    in.desktop = "WINDOWS";
                    nw_menu_draw(&m, &in, &paint);
                    in.desktop = at->desktop;
                    failures += layout_wrong(&paint, what);
                    check_words(&paint, what);
                }
            }
        }
    }
    printf("layout: at most %d items of %d\n", most, NW_PAINT_ITEMS);
}

static const NwPaintItem *under(const NwPaintItem *i)
{
    for (int k = 0; k < paint.n; k++) {
        const NwPaintItem *o = &paint.item[k];
        if (o->kind == NW_PAINT_RECT && o->layer == NW_LAYER_ON && o->h > 40.0f && layout_inside(i, o)) {
            return o;
        }
    }
    return NULL;
}

static void have(void)
{
    static const struct {
        const char *name;
        int level;
        uint32_t flags[2];
        const char *lit; /* labels and coloured gems, boxes, relics, this level */
    } saves[] = {
        { "nothing", 14, { 0, 0 }, "00 00000 00 0 000 0000" },
        { "one of each", 14, { 0x3A, 0x41 }, "11 10000 11 1 110 1111" },
        { "crystal", 14, { 0, 0x08 }, "10 00000 00 0 000 0000" },
        { "crate gem", 14, { 0, 0x10 }, "01 00000 10 0 000 0000" },
        { "clear gem", 14, { 0x20, 0 }, "01 00000 01 0 000 0010" },
        { "red", 14, { 0, 0x40 }, "01 10000 00 0 000 0000" },
        { "green", 14, { 0, 0x80 }, "01 01000 00 0 000 0000" },
        { "blue", 14, { 0, 0x100 }, "01 00100 00 0 000 0000" },
        { "yellow", 14, { 0, 0x200 }, "01 00010 00 0 000 0000" },
        { "purple", 14, { 0, 0x400 }, "01 00001 00 0 000 0000" },
        { "sapphire", 14, { 0, 0x01 }, "00 00000 00 1 100 0000" },
        { "gold", 14, { 0, 0x02 }, "00 00000 00 1 010 0000" },
        { "platinum", 14, { 0, 0x04 }, "00 00000 00 1 001 0000" },
        { "this crystal", 14, { 0x08, 0 }, "10 00000 00 0 000 1000" },
        { "this crate gem", 14, { 0x10, 0 }, "01 00000 10 0 000 0100" },
        { "this relic", 14, { 0x04, 0 }, "00 00000 00 1 001 0001" },
        { "no gem here", 0, { 0x10, 0 }, "01 00000 10 0 000 010" },
        { "bonus level", 27, { 0x20, 0 }, "01 00000 01 0 000 010" },
        { "boss", 21, { 0x800, 0 }, "00 00000 00 0 000" },
        { "warp room", 37, { 0, 0x08 }, "10 00000 00 0 000" },
    };
    static NwPaint two;
    nw_paint_begin(&two, 1280.0f, letters);
    nw_paint_socket(&two, NW_LAYER_ON, 0, 0.0f, 0.0f, 50.0f, 50.0f, false);
    nw_paint_socket(&two, NW_LAYER_ON, 1, 0.0f, 0.0f, 50.0f, 50.0f, true);
    CHECK(two.n == 10 && two.item[0].rgba[0] != two.item[5].rgba[0] && two.item[1].rgba[0] != two.item[6].rgba[0]);
    for (size_t s = 0; s < SDL_arraysize(saves); s++) {
        uint32_t flags[44] = { 0 };
        flags[saves[s].level] = saves[s].flags[0];
        flags[3] = saves[s].flags[1];
        nw_progress_count(&progress, nw_grades, NW_GRADE_COUNT, level_facts, flags, 44, saves[s].level);
        SDL_strlcpy(progress.name, "WWWWWWWW", sizeof(progress.name));
        NwMenuIn in = menu_in();
        NwMenu m = open_menu(&in, NW_SCREEN_PAUSE, 0);
        nw_menu_draw(&m, &in, &paint);
        char lit[64];
        int n = 0, sockets = 0, numbers = 0;
        for (int i = 0; i < paint.n; i++) {
            const NwPaintItem *o = &paint.item[i], *socket = o->kind == NW_PAINT_RECT ? NULL : under(o);
            if (o->kind == NW_PAINT_TEXT && socket && SDL_isdigit((unsigned char)o->text[0])) {
                numbers++;
                CHECK((o->tone == NW_TONE_DIM) == (SDL_atoi(o->text) == 0));
                CHECK((socket->rgba[0] == two.item[5].rgba[0]) == (SDL_atoi(o->text) != 0));
            }
            if (o->kind != NW_PAINT_MODEL || o->model == NW_MODEL_WUMPA) {
                CHECK(!o->dark);
                continue;
            }
            CHECK(o->size == o->w && o->size == o->h && o->size > 30.0f && n < 60);
            n += (n == 2 || n == 8 || n == 11 || n == 13 || n == 17) && (lit[n] = ' ');
            lit[n++] = o->dark ? '0' : '1';
            if (socket) {
                sockets++;
                CHECK(socket->rgba[0] == two.item[o->dark ? 0 : 5].rgba[0]);
                CHECK(socket[1].rgba[0] == two.item[o->dark ? 1 : 6].rgba[0]);
            }
        }
        lit[n] = 0;
        if (strcmp(lit, saves[s].lit) != 0) {
            fprintf(stderr, "%s: \"%s\", not \"%s\"\n", saves[s].name, lit, saves[s].lit);
            failures++;
        }
        CHECK(numbers == 5 && sockets == 10 + (n > 18 ? n - 18 : 0));
    }
}

static void covering(void)
{
    static const float widths[] = { 960.0f, 1280.0f, 2560.0f };
    static NwPaint alone;
    for (int k = 0; k < (int)SDL_arraysize(widths) * NW_ASK_COUNT; k++) {
        NwMenuIn in = menu_in();
        in.width = widths[k / NW_ASK_COUNT];
        save_of(true, nw_grades, NW_GRADE_COUNT, 0);
        NwMenu m = open_menu(&in, NW_SCREEN_PAUSE, 0);
        nw_menu_draw(&m, &in, &alone);
        NwMenu q = open_menu(&in, NW_SCREEN_QUESTION, k % NW_ASK_COUNT);
        m.slot[m.depth++] = q.slot[0];
        nw_menu_draw(&m, &in, &paint);
        int n = 0, bars = 0, again = 0, chosen = 0;
        for (int i = 0; i < alone.n; i++) {
            NwPaintItem was = alone.item[i];
            CHECK(!was.over);
            if (bar_item(&was)) {
                bars++;
                continue;
            }
            chosen += was.tone == NW_TONE_SELECTED;
            was.tone = was.tone == NW_TONE_SELECTED ? NW_TONE_TITLE : was.tone;
            CHECK(n < paint.n && memcmp(&was, &paint.item[n], sizeof(was)) == 0);
            n++;
        }
        CHECK(chosen == 1 && bars == 5);
        const NwPaintItem *dim = &paint.item[n];
        CHECK(n < paint.n && dim->kind == NW_PAINT_RECT && dim->x == 0.0f && dim->y == 0.0f && dim->w == in.width &&
              dim->h == NW_PAINT_HEIGHT && dim->rgba[0] >> 8 != 0 && (dim->rgba[0] & 0xFF) > 0x40);
        for (int i = n; i < paint.n; i++) {
            CHECK(paint.item[i].over && paint.item[i].slot >> 24 != NW_SCREEN_PAUSE);
            again += bar_item(&paint.item[i]);
        }
        CHECK(again == bars);
    }
}

static void version_line(void)
{
#define OVER(id, name) &nw_screen_##name.over,
    static const bool *const over[] = { NW_SCREENS(OVER) };
#undef OVER
    NwMenuIn in = menu_in();
    for (int k = 0; k < 2 * (NW_SCREEN_COUNT + 1); k++) {
        in.version = k & 1 ? "NUWORLD V1" : NULL;
        NwMenu m = open_menu(&in, NW_SCREEN_PAUSE, 0);
        if (k / 2 < NW_SCREEN_COUNT) {
            NwMenu more = open_menu(&in, k / 2, 0);
            m.slot[m.depth++] = more.slot[0];
        }
        nw_menu_draw(&m, &in, &paint);
        int lines = 0;
        for (int i = 0; i < paint.n; i++) {
            const NwPaintItem *t = &paint.item[i];
            if (layout_version(t)) {
                lines++;
                CHECK(t->tone == NW_TONE_DIM && t->size == 22.0f && t->x == 96.0f && t->y == 44.0f && t->raw);
                CHECK(strcmp(t->text, "NUWORLD V1") == 0 && !t->over);
            }
        }
        const bool pause = k / 2 == NW_SCREEN_COUNT || k / 2 == NW_SCREEN_PAUSE || *over[k / 2];
        CHECK(lines == (pause ? k & 1 : 0));
    }
}

static void painting(void)
{
    nw_paint_begin(&paint, 1280.0f, letters);
    CHECK(paint.left == 0.0f && paint.right == 1280.0f && paint.margin == 96.0f);
    float w = nw_paint_text(&paint, 1, NW_TONE_WHITE, NW_ALIGN_LEFT, 90.0f, 10.0f, 20.0f, 1000.0f, "ABCD", true);
    CHECK(SDL_fabsf(w - 205.5f) < 0.01f && paint.item[0].x == 10.0f && paint.item[0].y == 20.0f);
    CHECK(SDL_fabsf(paint.item[0].h - 65.0f) < 0.01f && paint.item[0].narrow == 1.0f);
    nw_paint_text(&paint, 2, NW_TONE_WHITE, NW_ALIGN_RIGHT, 90.0f, 500.0f, 20.0f, 150.0f, "ABCD", true);
    CHECK(SDL_fabsf(paint.item[1].x - 350.0f) < 0.01f && paint.item[1].size == 90.0f && paint.item[1].narrow > 0.72f);
    nw_paint_text(&paint, 3, NW_TONE_WHITE, NW_ALIGN_CENTRE, 90.0f, 500.0f, 20.0f, 96.0f, "ABCD", true);
    CHECK(SDL_fabsf(paint.item[2].x - 452.0f) < 0.01f && paint.item[2].size < 90.0f);
    CHECK(SDL_fabsf(paint.item[2].narrow - 0.72f) < 0.001f);
    CHECK(SDL_fabsf(paint.item[2].y + paint.item[2].h * 0.5f - 52.5f) < 0.01f);
    w = nw_paint_text(&paint, 4, NW_TONE_WHITE, NW_ALIGN_LEFT, 90.0f, 0.0f, 0.0f, 5.0f, "ABCD", true);
    CHECK(w > 5.0f && SDL_fabsf(paint.item[3].size - 19.8f) < 0.001f);
    nw_paint_text(&paint, 5, NW_TONE_WHITE, NW_ALIGN_LEFT, 10.0f, 0.0f, 0.0f, 500.0f, "ABCD", true);
    CHECK(SDL_fabsf(paint.item[4].size - 19.8f) < 0.001f);

    paint.n = 0;
    CHECK(nw_paint_lines(&paint, 6, NW_TONE_WHITE, NW_ALIGN_LEFT, 20.0f, 0.0f, 0.0f, 120.0f, 22.0f, 2,
                         "ONE TWO THREE", true) == 2);
    CHECK(strcmp(paint.item[0].text, "ONE TWO") == 0 && strcmp(paint.item[1].text, "THREE") == 0);
    CHECK(paint.item[1].y == 22.0f && paint.item[0].slot != paint.item[1].slot);
    paint.n = 0;
    CHECK(nw_paint_lines(&paint, 6, NW_TONE_WHITE, NW_ALIGN_LEFT, 20.0f, 0.0f, 0.0f, 500.0f, 22.0f, 2,
                         "ONE TWO THREE", true) == 1);
    CHECK(nw_paint_lines(&paint, 6, NW_TONE_WHITE, NW_ALIGN_LEFT, 20.0f, 0.0f, 0.0f, 20.0f, 22.0f, 3,
                         "ONE TWO", false) == 2);
    paint.n = 0;
    CHECK(nw_paint_lines(&paint, 6, NW_TONE_WHITE, NW_ALIGN_LEFT, 20.0f, 0.0f, 0.0f, 80.0f, 22.0f, 2,
                         "SIX-SEVEN", true) == 2);
    CHECK(strcmp(paint.item[0].text, "SIX-") == 0 && strcmp(paint.item[1].text, "SEVEN") == 0);
    paint.n = 0;
    CHECK(nw_paint_lines(&paint, 6, NW_TONE_WHITE, NW_ALIGN_LEFT, 20.0f, 0.0f, 0.0f, 120.0f, 22.0f, 2,
                         "ONE TWO-THREE", true) == 2);
    CHECK(strcmp(paint.item[0].text, "ONE") == 0 && strcmp(paint.item[1].text, "TWO-THREE") == 0);

    nw_paint_begin(&paint, 2560.0f, letters);
    CHECK(paint.left == 640.0f && paint.right == 1920.0f);
    for (int i = 0; i < NW_PAINT_ITEMS + 3; i++) {
        nw_paint_rect(&paint, NW_LAYER_PLATE, (uint32_t)i, 0.0f, 0.0f, 1.0f, 1.0f, 0);
    }
    CHECK(paint.n == NW_PAINT_ITEMS && paint.dropped == 3);
    nw_paint_begin(&paint, 960.0f, letters);
    CHECK(paint.left == 0.0f && paint.margin == 48.0f && paint.n == 0 && paint.dropped == 0);
}

static void words_table(void)
{
    for (int w = 0; w < NW_WORD_COUNT; w++) {
        for (int language = 0; language < NW_WORD_LANGUAGES; language++) {
            const char *s = nw_word((NwWord)w, language), *c = s;
            CHECK(s[0] && !strchr(s, '#'));
            while (*c) {
                if (*c == '%') {
                    c += 2;
                    continue;
                }
                Uint32 u = SDL_StepUTF8(&c, NULL);
                if ((u >= 'a' && u <= 'z') || (u >= 0xDF && u <= 0xFF) || u == SDL_INVALID_UNICODE_CODEPOINT) {
                    fprintf(stderr, "word %d, language %d: \"%s\"\n", w, language, s);
                    failures++;
                }
            }
        }
        CHECK(!nw_word((NwWord)w, NW_WORD_LANGUAGES)[0] && !nw_word((NwWord)w, -1)[0]);
    }
    CHECK(!nw_word(NW_WORD_COUNT, 0)[0]);
}

static void counting(void)
{
    static const NwGradeInfo four[] = { { 1, 3 }, { 2, 2 }, { 4, 1 }, { 0x1000, 9 } };
    NwProgress *g = &progress;
    save_of(true, nw_grades, NW_GRADE_COUNT, 0);
    CHECK(g->crystals.all == 25 && g->gems.all == 46 && g->crate_gems.all == 30 && g->clear_gems.all == 11);
    CHECK(g->relics.all == 30 && g->percent.all == 106 && g->percent.won == 106);
    int gems[NW_LEVEL_GEM_COUNT] = { 0 };
    for (int i = 0; i < 44; i++) {
        save_of(false, nw_grades, NW_GRADE_COUNT, i);
        CHECK(g->percent.won == 0 && g->best == -1 && !g->won.relic && !g->won.crystal);
        CHECK(g->won.gem == NW_LEVEL_GEM_NONE);
        bool level = level_facts[i].room >= 0 && !level_facts[i].boss;
        CHECK(g->can.relic == level && g->can.crate_gem == level);
        CHECK(g->can.crystal == (level && level_facts[i].room < 5));
        gems[g->can.gem]++;
    }
    CHECK(gems[NW_LEVEL_GEM_CLEAR] == 11);
    for (int i = NW_LEVEL_GEM_RED; i < NW_LEVEL_GEM_COUNT; i++) {
        CHECK(gems[i] == 1);
    }
    for (int n = 0; n < 2; n++) {
        const NwGradeInfo *grades = n ? four : nw_grades;
        int count = n ? 4 : NW_GRADE_COUNT;
        uint32_t flags[44] = { 0 };
        int want[NW_GRADES_MOST] = { 0 };
        for (int i = 0, k = 0; i < 44; i++) {
            if (level_facts[i].room >= 0 && !level_facts[i].boss) {
                int best = k++ % (count + 1) - 1;
                for (int j = 0; j <= best; j++) {
                    flags[i] |= grades[j].flag;
                }
                if (best >= 0) {
                    want[best]++;
                }
            } else {
                flags[i] = 7;
            }
        }
        int sum = 0;
        for (int i = 0; i < 44; i++) {
            nw_progress_count(g, grades, count, level_facts, flags, 44, i);
            if (g->can.relic) {
                CHECK(g->best == (flags[i] ? SDL_MostSignificantBitIndex32(flags[i] & 0x1000 ? 8 : flags[i]) : -1));
            }
        }
        CHECK(g->grades == count);
        for (int j = 0; j < count; j++) {
            CHECK(g->grade[j].won == want[j] && g->grade[j].object == grades[j].object);
            sum += want[j];
        }
        CHECK(g->relics.won == sum);
    }
}

#define LIST_TOP 186.0f
#define LIST_END 616.0f

static bool put(const NwRow *r, NwMenuView *v, int value)
{
    char *save = (char *)&v->save + r->field;
    if (r->home == NW_HOME_SETTINGS) {
        return nw_row_set(r, v, &v->s, value);
    }
    if (r->id == NW_ROW_AUTOSAVE && value == NW_AUTOSAVE_OVER_NEWER) {
        v->save.newer_autosave = false;
    }
    if (r->type == NW_TYPE_BOOL) {
        *(bool *)save = value != 0;
    } else {
        *(int *)save = r->kind == NW_KIND_SLIDER ? value : (int)r->choice[value].value;
    }
    return true;
}

static int next_row(int tab, int row, int by)
{
    do {
        row = (row + by + NW_ROW_COUNT) % NW_ROW_COUNT;
    } while (nw_row(row)->tab != tab || nw_row(row)->kind == NW_KIND_SECTION);
    return row;
}

static NwMenu open_options(const NwMenuIn *in, int tab, int row)
{
    NwMenu m = open_menu(in, NW_SCREEN_OPTIONS, 0);
    for (int i = 0; i < tab; i++) {
        tap(&m, in, R1);
    }
    for (int i = 0; i < NW_ROW_COUNT && nw_options_chosen(&m) != row; i++) {
        tap(&m, in, DOWN);
    }
    CHECK(nw_options_chosen(&m) == row);
    return m;
}

static const NwPaintItem *label_of(const NwMenuIn *in, int row)
{
    const float x = paint.left + paint.margin + 56.0f;
    const char *text = nw_row_label(nw_row(row), in).text;
    const bool section = nw_row(row)->kind == NW_KIND_SECTION;
    for (int i = 0; i < paint.n; i++) {
        const NwPaintItem *t = &paint.item[i];
        if (t->kind == NW_PAINT_TEXT && strcmp(t->text, text) == 0 && SDL_fabsf(t->x - x) < 0.01f && t->y > LIST_TOP &&
            (t->size == 20.0f) == section) {
            return t;
        }
    }
    return NULL;
}

static const NwPaintItem *value_of(const NwPaintItem *label)
{
    const NwPaintItem *value = NULL;
    const float end = paint.left + paint.margin + nw_paint_between(&paint, 540.0f, 704.0f);
    for (int i = 0; label && i < paint.n; i++) {
        const NwPaintItem *t = &paint.item[i];
        if (t->kind == NW_PAINT_TEXT && t != label && t->x > label->x && t->x + t->w < end &&
            SDL_fabsf(t->y + t->h * 0.5f - label->y - label->h * 0.5f) < 0.01f && strcmp(t->text, "<") != 0 &&
            strcmp(t->text, ">") != 0) {
            value = t;
        }
    }
    return value;
}

static void look_at(const NwMenu *m, const NwMenuIn *in, int row, int ahead)
{
    int wumpas = 0, lit = 0;
    nw_menu_draw(m, in, &paint);
    const NwRow *r = nw_row(row);
    const NwPaintItem *label = label_of(in, row);
    const bool open = nw_row_open(r, in->view, in->counted);
    CHECK(label && label->y > LIST_TOP && label->y + label->h < LIST_END && label_of(in, ahead));
    CHECK(!label || (label->tone == NW_TONE_SELECTED) == open);
    for (int i = 0; i < paint.n; i++) {
        const NwPaintItem *t = &paint.item[i];
        if (t->kind == NW_PAINT_MODEL) {
            wumpas++;
            CHECK(label && t->x + t->w < label->x);
            CHECK(label && SDL_fabsf(t->y + t->h * 0.5f - label->y - label->h * 0.5f) < 0.01f);
        }
        lit += t->tone == NW_TONE_SELECTED;
    }
    CHECK(wumpas == 1 && lit == (!open ? 1 : r->kind == NW_KIND_LINK ? 3 : value_of(label) ? 5 : 4));
    if (r->id == next_row(r->tab, NW_ROW_COUNT - 1, 1) && nw_row(r->id - 1)->kind == NW_KIND_SECTION) {
        CHECK(label_of(in, r->id - 1));
    }
}

static void walk(const NwMenuIn *in)
{
    NwMenu m = open_menu(in, NW_SCREEN_OPTIONS, 0);
    for (int tab = 0; tab < NW_TAB_COUNT; tab++) {
        const int first = next_row(tab, NW_ROW_COUNT - 1, 1), last = next_row(tab, first, -1);
        int row = first, seen = 0;
        look_at(&m, in, first, first);
        do {
            CHECK(tap(&m, in, DOWN).sound == NW_SOUND_MOVE);
            const int was = row;
            row = next_row(tab, row, 1);
            CHECK(nw_options_chosen(&m) == row);
            look_at(&m, in, row, row == last ? row : next_row(tab, row, 1));
            CHECK(row == first || label_of(in, was));
            seen++;
        } while (row != first && seen < NW_ROW_COUNT);
        do {
            CHECK(tap(&m, in, UP).sound == NW_SOUND_MOVE);
            row = next_row(tab, row, -1);
            CHECK(nw_options_chosen(&m) == row);
            look_at(&m, in, row, row == first ? row : next_row(tab, row, -1));
            seen--;
        } while (row != first && seen > -NW_ROW_COUNT);
        CHECK(seen == 0 && row == first);
        tap(&m, in, UP);
        CHECK(nw_options_chosen(&m) == last && tap(&m, in, R1).sound == NW_SOUND_MOVE);
    }
    const int first = next_row(0, NW_ROW_COUNT - 1, 1), last = next_row(NW_TAB_COUNT - 1, NW_ROW_COUNT - 1, 1);
    CHECK(nw_options_chosen(&m) == first && tap(&m, in, L1).sound == NW_SOUND_MOVE);
    CHECK(nw_options_chosen(&m) == last);
    look_at(&m, in, last, last);
}

static void options_rows(void)
{
    static const float widths[] = { 960.0f, 1152.0f, 1280.0f, 2560.0f };
    for (size_t w = 0; w < SDL_arraysize(widths) * 3; w++) {
        NwMenuIn in = menu_in();
        in.width = widths[w / 3];
        in.counted = w % 3 == 1;
        if (w % 3 == 2) {
            memset(&view, 0, sizeof(view));
        }
        walk(&in);
    }
}

static void options_visits(void)
{
    NwMenuIn in = menu_in();
    NwMenu m = open_menu(&in, NW_SCREEN_PAUSE, 0);
    char row[72];
    tap(&m, &in, DOWN);
    SDL_strlcpy(row, chosen(&m, &in), sizeof(row));
    for (int visit = 0; visit < 3; visit++) {
        CHECK(tap(&m, &in, CROSS).sound == NW_SOUND_OK && nw_menu_top(&m) == NW_SCREEN_OPTIONS);
        CHECK(nw_options_chosen(&m) == next_row(0, NW_ROW_COUNT - 1, 1));
        for (int i = 0; i <= visit; i++) {
            tap(&m, &in, R1);
            tap(&m, &in, DOWN);
        }
        NwMenuOut out = tap(&m, &in, TRIANGLE);
        CHECK(out.act == NW_ACT_NONE && out.sound == NW_SOUND_BACK && nw_menu_top(&m) == NW_SCREEN_PAUSE);
        CHECK(strcmp(chosen(&m, &in), row) == 0 && nw_options_chosen(&m) == NW_OPTIONS_NONE);
    }
}

static bool silent(const NwMenuOut *out)
{
    return out->act == NW_ACT_NONE && out->sound == NW_SOUND_NONE && !out->pop && out->push == NW_SCREEN_NONE;
}

static void options_change(void)
{
    static const uint16_t keys[] = { LEFT, RIGHT, CROSS };
    for (int row = 0; row < NW_ROW_COUNT; row++) {
        const NwRow *r = nw_row(row);
        if (r->tab == NW_TAB_NONE || r->kind == NW_KIND_SECTION || r->kind == NW_KIND_LINK) {
            continue;
        }
        NwMenuIn in = menu_in();
        view.f.android = row >= NW_ROW_TOUCH_SIZE && row <= NW_ROW_TOUCH_SHOULDERS;
        NwMenu m = open_options(&in, r->tab, row);
        for (int i = 0; i < 40; i++) {
            const uint16_t key = keys[random_bits() % 3];
            const int now = nw_row_get(r, &view), next = nw_row_step(r, &view, key == LEFT ? -1 : 1, false);
            NwMenuOut out = tap(&m, &in, key);
            CHECK(!m.done && nw_options_chosen(&m) == row);
            if (next == now || (key == CROSS && r->kind == NW_KIND_SLIDER)) {
                CHECK(silent(&out));
                continue;
            }
            CHECK(out.act == NW_ACT_SET && out.sound == NW_SOUND_MOVE && out.row == row && out.value == next);
            CHECK(put(r, &view, out.value) && nw_row_get(r, &view) == next);
        }
        in.counted = r->run == NW_RUN_FIXED;
        if (nw_row_open(r, &view, in.counted)) {
            memset(&view.f, 0, sizeof(view.f));
            memset(&view.save, 0, sizeof(view.save));
            view.s.window = NW_WINDOW_BORDERLESS;
        }
        for (size_t k = 0; k < SDL_arraysize(keys) && !nw_row_open(r, &view, in.counted); k++) {
            NwMenuOut out = tap(&m, &in, keys[k]);
            CHECK(silent(&out) && nw_options_chosen(&m) == row);
        }
    }
}

static void options_held(void)
{
    for (int row = 0; row < NW_ROW_COUNT; row++) {
        const NwRow *r = nw_row(row);
        const bool none = r->tab == NW_TAB_NONE || r->kind == NW_KIND_SECTION || r->kind == NW_KIND_LINK;
        for (int way = 0; way < 2 && !none; way++) {
            const uint16_t key = way ? RIGHT : LEFT;
            NwMenuIn in = menu_in();
            view.f.android = row >= NW_ROW_TOUCH_SIZE && row <= NW_ROW_TOUCH_SHOULDERS;
            NwMenu m = open_options(&in, r->tab, row);
            const int count = nw_row_count(r, &view);
            const bool slider = r->kind == NW_KIND_SLIDER, repeats = slider || count > 6;
            CHECK(put(r, &view, slider ? (way ? r->min : r->max) : way ? 0 : count - 1));
            int last = nw_row_get(r, &view), sets = 0;
            for (int t = 0; t < 400; t++) {
                NwMenuOut out;
                nw_menu_step(&m, &in, key, t ? 0 : key, &out);
                CHECK((out.act == NW_ACT_SET) == (out.sound == NW_SOUND_MOVE));
                if (out.act == NW_ACT_SET) {
                    CHECK(way ? out.value > last : out.value < last);
                    CHECK(put(r, &view, out.value));
                    last = out.value;
                    sets++;
                }
            }
            CHECK(repeats ? last == (slider ? (way ? r->max : r->min) : way ? count - 1 : 0) : sets == 1);
        }
    }
}

static bool shows(const NwMenu *m, const NwMenuIn *in, const char *line)
{
    char first[24];
    SDL_strlcpy(first, line, SDL_min(sizeof(first), (size_t)(strcspn(line, " ") + 1)));
    nw_menu_draw(m, in, &paint);
    for (int i = 0; i < paint.n; i++) {
        const NwPaintItem *t = &paint.item[i];
        if (t->kind == NW_PAINT_TEXT && strncmp(t->text, first, strlen(first)) == 0 && t->x > paint.width * 0.5f &&
            strncmp(t->text, line, strlen(t->text)) == 0) {
            return true;
        }
    }
    return false;
}

static void options_autosave(void)
{
    static const uint16_t all[] = { LEFT, RIGHT, CROSS, UP, DOWN, L1, R1, SQUARE, CIRCLE, TRIANGLE, START };
    static const uint16_t arms[] = { LEFT, RIGHT, CROSS };
    const NwRow *r = nw_row(NW_ROW_AUTOSAVE);
    const char *asked = nw_word(NW_WORD_NEWER_AUTOSAVE, 0), *help = nw_row_help(r, 0);
    for (size_t k = 0; k < SDL_arraysize(all) * SDL_arraysize(arms); k++) {
        const uint16_t key = all[k / SDL_arraysize(arms)];
        NwMenuIn in = menu_in();
        view.save.newer_autosave = true;
        NwMenu pause = open_menu(&in, NW_SCREEN_PAUSE, 0), m = open_options(&in, r->tab, r->id);
        pause.slot[pause.depth++] = m.slot[0];
        m = pause;
        CHECK(shows(&m, &in, help) && !shows(&m, &in, asked));
        NwMenu calm = m, plain = m;
        nw_menu_step(&calm, &in, 0, 0, &(NwMenuOut){ 0 });
        plain = calm;
        m = calm;
        NwMenuOut out = tap(&m, &in, arms[k % SDL_arraysize(arms)]);
        CHECK(out.act == NW_ACT_NONE && nw_menu_top(&m) == NW_SCREEN_OPTIONS && nw_options_chosen(&m) == r->id);
        CHECK(shows(&m, &in, asked) && !shows(&m, &in, help));
        const NwPaintItem *value = value_of(label_of(&in, r->id));
        CHECK(value && strcmp(value->text, words.off) == 0);
        for (int t = 0; t < 40; t++) {
            nw_menu_step(&m, &in, arms[k % SDL_arraysize(arms)], 0, &out);
            CHECK(silent(&out));
        }
        nw_menu_step(&m, &in, 0, 0, &out);
        CHECK(shows(&m, &in, asked));

        out = tap(&m, &in, key);
        if (key == CROSS) {
            CHECK(out.act == NW_ACT_SET && out.row == r->id && out.value == NW_AUTOSAVE_OVER_NEWER);
            CHECK(put(r, &view, out.value) && nw_row_get(r, &view) == NW_AUTOSAVE_ON);
            CHECK(shows(&m, &in, help) && !shows(&m, &in, asked));
            out = tap(&m, &in, CROSS);
            CHECK(out.act == NW_ACT_SET && out.value == NW_AUTOSAVE_OFF);
        } else if (key == LEFT || key == RIGHT) {
            CHECK(silent(&out) && shows(&m, &in, help) && !shows(&m, &in, asked));
            out = tap(&m, &in, key);
            CHECK(out.act == NW_ACT_NONE && shows(&m, &in, asked));
        } else {
            NwMenuOut usual = tap(&plain, &in, key);
            CHECK(memcmp(&out, &usual, sizeof(out)) == 0 && nw_menu_top(&m) == nw_menu_top(&plain));
            CHECK(nw_options_chosen(&m) == nw_options_chosen(&plain) && (key == START || !shows(&m, &in, asked)));
        }
    }
    NwMenuIn in = menu_in();
    NwMenu m = open_options(&in, r->tab, r->id);
    NwMenuOut out = tap(&m, &in, CROSS);
    CHECK(out.act == NW_ACT_SET && out.value == NW_AUTOSAVE_ON);
}

static NwPaintItem copy_of(const NwPaintItem *i)
{
    CHECK(i != NULL);
    return i ? *i : (NwPaintItem){ 0 };
}

static bool stays(const NwPaintItem *a, const NwPaintItem *b)
{
    return a->x == b->x && a->y == b->y && a->w == b->w && a->size == b->size && a->tone != b->tone;
}

static void check_still(const NwMenuIn *in, const NwMenu *m)
{
    const int row = nw_options_chosen(m);
    const bool open = nw_row_open(nw_row(row), in->view, in->counted);
    NwMenu after = *m;
    nw_menu_draw(&after, in, &paint);
    const NwPaintItem label = copy_of(label_of(in, row));
    const bool link = nw_row(row)->kind == NW_KIND_LINK;
    const NwPaintItem value = link ? label : copy_of(value_of(label_of(in, row)));
    tap(&after, in, DOWN);
    nw_menu_draw(&after, in, &paint);
    if (open && nw_options_chosen(&after) > row && label_of(in, row) && label_of(in, row)->y == label.y) {
        CHECK(stays(&label, label_of(in, row)));
        if (link) {
            return;
        }
        const NwPaintItem was = copy_of(value_of(label_of(in, row)));
        CHECK(stays(&value, &was));
    }
}

static int layout_options(const NwMenuIn *in, NwMenu *m, const char *what)
{
    nw_menu_draw(m, in, &paint);
    failures += layout_wrong(&paint, what);
    check_words(&paint, what);
    for (int i = 0; i < paint.n; i++) {
        const NwPaintItem *t = &paint.item[i];
        const bool list = t->kind != NW_PAINT_RECT && t->y > 180.0f && t->y < 640.0f;
        if (list && (t->y < LIST_TOP || t->y + t->h > LIST_END + 32.0f)) {
            fprintf(stderr, "%s: \"%s\" leaves the list\n", what, t->text);
            failures++;
        }
    }
    return paint.n;
}

static void options_layout(void)
{
    static const float widths[] = { 960.0f, 1120.0f, 1152.0f, 1280.0f, 1680.0f, 2560.0f };
    int most = 0;
    for (int k = 0; k < NW_WORD_LANGUAGES * (int)SDL_arraysize(widths) * 2; k++) {
        NwMenuIn in = menu_in();
        in.language = k / 2 % NW_WORD_LANGUAGES;
        in.width = widths[k / 2 / NW_WORD_LANGUAGES];
        in.counted = k & 1;
        SDL_strlcpy(view.f.card_used, "Slow Card", sizeof(view.f.card_used));
        view.save.newer_autosave = true;
        for (int tab = 0; tab < NW_TAB_COUNT; tab++) {
            const int first = next_row(tab, NW_ROW_COUNT - 1, 1);
            NwMenu m = open_options(&in, tab, first);
            int row = first;
            do {
                const NwRow *r = nw_row(row);
                char what[128];
                SDL_snprintf(what, sizeof(what), "%s, language %d, width %.0f%s", r->name, in.language, in.width,
                             in.counted ? ", counted" : "");
                const bool link = r->kind == NW_KIND_LINK;
                const int count = link ? 1 : r->kind == NW_KIND_SLIDER ? 2 : nw_row_count(r, &view);
                for (int i = 0; i < count; i++) {
                    CHECK(link || put(r, &view, r->kind != NW_KIND_SLIDER ? i : i ? r->max : r->min));
                    most = SDL_max(most, layout_options(&in, &m, what));
                }
                check_still(&in, &m);
                if (row == NW_ROW_AUTOSAVE && !in.counted) {
                    NwMenu armed = m;
                    put(r, &view, NW_AUTOSAVE_OFF);
                    view.save.newer_autosave = true;
                    tap(&armed, &in, CROSS);
                    CHECK(shows(&armed, &in, nw_word(NW_WORD_NEWER_AUTOSAVE, in.language)));
                    layout_options(&in, &armed, what);
                }
                tap(&m, &in, DOWN);
                row = next_row(tab, row, 1);
            } while (row != first);
        }
        view_of(&view, true);
        view.s.window = NW_WINDOW_BORDERLESS;
        NwMenu m = open_options(&in, NW_TAB_VIDEO, NW_ROW_RESOLUTION);
        layout_options(&in, &m, "borderless");
        CHECK(!shows(&m, &in, nw_word(NW_WORD_NOT_HERE, in.language)) || in.counted);
        view.f.android = true;
        layout_options(&in, &m, "android");
        CHECK(shows(&m, &in, nw_word(NW_WORD_NOT_HERE, in.language)));
        view.f.android = false;
        view.f.can_pick_card = false;
        m = open_options(&in, NW_TAB_VIDEO, NW_ROW_GRAPHICS_CARD);
        layout_options(&in, &m, "no card to pick");
        CHECK(shows(&m, &in, nw_word(NW_WORD_NOT_HERE, in.language)));
        memset(&view, 0, sizeof(view));
        for (int tab = 0; tab < NW_TAB_COUNT; tab++) {
            m = open_options(&in, tab, next_row(tab, NW_ROW_COUNT - 1, 1));
            layout_options(&in, &m, "before the first publish");
        }
    }
    printf("options: at most %d items of %d\n", most, NW_PAINT_ITEMS);
}

static void options_notes(void)
{
    NwMenuIn in = menu_in();
    const char *next = nw_word(NW_WORD_NEXT_START, 0), *here = nw_word(NW_WORD_NOT_HERE, 0);
    NwMenu m = open_options(&in, NW_TAB_VIDEO, NW_ROW_GRAPHICS_CARD);
    CHECK(!shows(&m, &in, next));
    CHECK(put(nw_row(NW_ROW_GRAPHICS_CARD), &view, 2) && shows(&m, &in, next) && !shows(&m, &in, here));
    SDL_strlcpy(view.f.card_used, "Slow Card", sizeof(view.f.card_used));
    CHECK(!shows(&m, &in, next));
    for (int row = 0; row < NW_ROW_COUNT; row++) {
        const NwRow *r = nw_row(row);
        if (r->tab == NW_TAB_NONE || r->kind == NW_KIND_SECTION) {
            continue;
        }
        view_of(&view, true);
        m = open_options(&in, r->tab, row);
        for (int k = 0; k < 2; k++) {
            in.counted = k;
            CHECK(shows(&m, &in, nw_row_help(r, 0)) && !shows(&m, &in, next));
            CHECK(shows(&m, &in, here) == !nw_row_open(r, &view, in.counted));
            char chip[24];
            SDL_snprintf(chip, sizeof(chip), "NUWORLD %d%%", r->nuworld);
            CHECK((painted(chip) != NULL) == (r->nuworld != 0));
        }
        in.counted = false;
    }
}

static NwPlace place_of(const NwMenu *m)
{
    NwPlace at;
    CHECK(nw_menu_top(m) == NW_SCREEN_LEVELS);
    memcpy(&at, m->slot[m->depth - 1].state, sizeof(at));
    return at;
}

static NwMenu open_levels(const NwMenuIn *in, int room, int card)
{
    const NwPlace was = progress.start;
    progress.start = (NwPlace){ room, card };
    const NwMenu m = open_menu(in, NW_SCREEN_LEVELS, 0);
    progress.start = was;
    return m;
}

static int cards_in(int room)
{
    int n = 0;
    for (int i = 0; i < NW_ROOM_CARDS; i++) {
        n += progress.room[room].card[i].level >= 0;
    }
    return n;
}

static void levels_moves(void)
{
    static const signed char grid[NW_ROOM_CARDS][4] = { { 0, 3, 0, 1 }, { 1, 4, 0, 2 }, { 2, 5, 1, 2 },
                                                        { 0, 3, 3, 4 }, { 1, 4, 3, 5 }, { 2, 5, 4, 5 } };
    static const uint16_t ways[] = { UP, DOWN, LEFT, RIGHT };
    NwMenuIn in = menu_in();
    for (int all = 0; all < 2; all++) {
        save_of(all, nw_grades, NW_GRADE_COUNT, 0);
        for (int k = 0; k < NW_ROOMS * NW_ROOM_CARDS; k++) {
            const int room = k / NW_ROOM_CARDS, card = k % NW_ROOM_CARDS, last = cards_in(room) - 1;
            CHECK(last == (room < NW_ROOMS - 1 ? 5 : 4));
            if (card > last) {
                continue;
            }
            const NwMenu m = open_levels(&in, room, card);
            for (size_t d = 0; d < SDL_arraysize(ways); d++) {
                NwMenu to = m;
                const NwMenuOut out = tap(&to, &in, ways[d]);
                const NwPlace at = place_of(&to);
                const int want = SDL_min(grid[card][d], last);
                CHECK(at.room == room && at.card == want && out.act == NW_ACT_NONE);
                CHECK(out.sound == (want != card ? NW_SOUND_MOVE : NW_SOUND_NONE));
                for (int t = 0; t < 100; t++) {
                    nw_menu_step(&to, &in, ways[d], t ? 0 : ways[d], &(NwMenuOut){ 0 });
                }
                const NwPlace end = place_of(&to);
                CHECK(end.room == room && end.card == SDL_min(grid[grid[end.card][d]][d], last));
            }
            for (int by = -1; by < 2; by += 2) {
                NwMenu to = m;
                int at_card = card;
                for (int i = 1; i <= NW_ROOMS; i++) {
                    CHECK(tap(&to, &in, by < 0 ? L1 : R1).sound == NW_SOUND_MOVE);
                    const NwPlace at = place_of(&to);
                    at_card = SDL_min(at_card, cards_in((room + by * i + NW_ROOMS * 2) % NW_ROOMS) - 1);
                    CHECK(at.room == (room + by * i + NW_ROOMS * 2) % NW_ROOMS && at.card == at_card);
                }
            }
            static const uint16_t nothing[] = { SQUARE, CIRCLE };
            for (size_t i = 0; i < SDL_arraysize(nothing); i++) {
                NwMenu to = m;
                const NwMenuOut out = tap(&to, &in, nothing[i]);
                CHECK(silent(&out) && memcmp(to.slot, m.slot, sizeof(m.slot)) == 0);
            }
        }
    }
}

static void levels_start(void)
{
    save_of(false, nw_grades, NW_GRADE_COUNT, 0);
    for (int level = -1; level < 44; level++) {
        NwPlace want = { 0, 0 };
        for (int k = 0; k < NW_ROOMS * NW_ROOM_CARDS; k++) {
            const int at = room_facts[k / NW_ROOM_CARDS].level[k % NW_ROOM_CARDS];
            want = level >= 0 && at == level ? (NwPlace){ k / NW_ROOM_CARDS, k % NW_ROOM_CARDS } : want;
        }
        nw_progress_start(&progress, level, -1, -1);
        CHECK(memcmp(&progress.start, &want, sizeof(want)) == 0);
    }
    for (int k = 0; k < 49; k++) {
        const int hub = k / 7 - 1, last = k % 7 - 1;
        nw_progress_start(&progress, 37, hub, last);
        CHECK(progress.start.room == (hub >= 0 ? hub : last >= 0 ? last : 0) && progress.start.card == 0);
    }
}

static void to_levels(NwMenu *m, const NwMenuIn *in)
{
    *m = open_menu(in, NW_SCREEN_PAUSE, 0);
    for (int i = 0; i < 8 && strcmp(chosen(m, in), nw_word(NW_WORD_LEVEL_SELECT, 0)) != 0; i++) {
        tap(m, in, DOWN);
    }
    CHECK(tap(m, in, CROSS).sound == NW_SOUND_OK && nw_menu_top(m) == NW_SCREEN_LEVELS);
}

static bool in_bar(const char *word)
{
    const NwPaintItem *t = painted(word);
    return t && bar_item(t);
}

static void levels_play(void)
{
    int plays = 0, stays = 0;
    for (int k = 0; k < 400; k++) {
        NwMenuIn in = menu_in();
        in.in_hub = k & 1;
        in.awards = k % 8 == 7;
        in.pictures = (uint64_t)random_bits() << 32 | random_bits();
        random_save(nw_grades, NW_GRADE_COUNT, (int)(random_bits() >> 8) % NW_LEVELS);
        for (int i = 0; i < NW_ROOMS * NW_ROOM_CARDS; i++) {
            const NwLevelCard *c = &progress.room[i / NW_ROOM_CARDS].card[i % NW_ROOM_CARDS];
            if (c->level < 0) {
                continue;
            }
            NwMenu m = open_levels(&in, i / NW_ROOM_CARDS, i % NW_ROOM_CARDS);
            const NwMenu was = m;
            nw_menu_draw(&m, &in, &paint);
            CHECK(in_bar(nw_word(NW_WORD_PLAY, 0)) == (c->open && !in.awards));
            NwMenuOut out = tap(&m, &in, CROSS);
            if (!c->open || in.awards) {
                CHECK(silent(&out) && memcmp(m.slot, was.slot, sizeof(m.slot)) == 0);
                stays++;
                continue;
            }
            CHECK(out.sound == NW_SOUND_OK);
            plays++;
            if (in.in_hub) {
                CHECK(out.act == NW_ACT_PLAY && out.value == c->level && m.done);
                continue;
            }
            CHECK(out.act == NW_ACT_NONE && nw_menu_top(&m) == NW_SCREEN_QUESTION);
            nw_menu_draw(&m, &in, &paint);
            CHECK(painted(nw_word(NW_WORD_LEVEL_SELECT, 0)) && painted(nw_word(NW_WORD_LEAVE, 0)));
            NwMenu yes = m;
            CHECK(tap(&m, &in, CROSS).act == NW_ACT_NONE && memcmp(&was.slot[0], &m.slot[0], sizeof(m.slot[0])) == 0);
            CHECK(nw_menu_top(&m) == NW_SCREEN_LEVELS && !m.done);
            tap(&yes, &in, RIGHT);
            out = tap(&yes, &in, CROSS);
            CHECK(out.act == NW_ACT_PLAY && out.value == c->level && yes.done);
        }
    }
    CHECK(plays > 1000 && stays > 1000);
}

static void levels_visits(void)
{
    NwMenuIn in = menu_in();
    save_of(true, nw_grades, NW_GRADE_COUNT, 12);
    NwMenu m;
    for (int visit = 0; visit < 3; visit++) {
        to_levels(&m, &in);
        const NwPlace at = place_of(&m);
        CHECK(at.room == 1 && at.card == 2);
        tap(&m, &in, visit ? R1 : LEFT);
        const NwMenuOut out = tap(&m, &in, TRIANGLE);
        CHECK(out.act == NW_ACT_NONE && out.sound == NW_SOUND_BACK && nw_menu_top(&m) == NW_SCREEN_PAUSE);
        CHECK(strcmp(chosen(&m, &in), nw_word(NW_WORD_LEVEL_SELECT, 0)) == 0);
    }
    in.counted = true;
    CHECK(strcmp(painted(nw_word(NW_WORD_LEVEL_SELECT, 0))->text, nw_word(NW_WORD_LEVEL_SELECT, 0)) == 0);
    NwMenuOut out = tap(&m, &in, CROSS);
    CHECK(silent(&out) && nw_menu_top(&m) == NW_SCREEN_PAUSE);
    nw_menu_draw(&m, &in, &paint);
    CHECK(painted(nw_word(NW_WORD_LEVEL_SELECT, 0))->tone == NW_TONE_DIM);
    in.counted = false;
    CHECK(tap(&m, &in, CROSS).sound == NW_SOUND_OK && tap(&m, &in, START).act == NW_ACT_RESUME);
}

static void levels_locks(void)
{
    int closed = 0;
    for (int k = 0; k < 3000; k++) {
        random_save(nw_grades, NW_GRADE_COUNT, 0);
        for (int i = 0; i < NW_ROOMS * NW_ROOM_CARDS; i++) {
            const int room = i / NW_ROOM_CARDS;
            NwLevelCard c = progress.room[room].card[i % NW_ROOM_CARDS];
            if (c.level < 0) {
                CHECK(room == NW_ROOMS - 1 && i % NW_ROOM_CARDS == NW_ROOM_CARDS - 1);
                continue;
            }
            CHECK(c.open ? c.locks == 0 : c.locks > 0 || (room == 0 && !progress.room[0].open));
            closed += c.locks;
            const NwRoomFacts was[2] = { room_facts[SDL_max(room, 1) - 1], room_facts[room] };
            uint32_t flags[44];
            int relics = progress.relics.won;
            memcpy(flags, level_flags, sizeof(flags));
            for (int l = 0; l < c.locks; l++) {
                const NwLock *lock = &c.lock[l];
                if (lock->kind == NW_LOCK_RELICS) {
                    CHECK(room == NW_ROOMS - 1 && lock->count.won == relics && lock->count.won < lock->count.all);
                    relics = lock->count.all;
                } else if (lock->kind == NW_LOCK_CRYSTALS) {
                    CHECK(c.boss && lock->count.won == progress.room[room].crystals.won && lock->count.all == 5);
                    room_facts[room].flags |= 2;
                } else {
                    const bool before = lock->boss != room_facts[room].level[NW_ROOM_CARDS - 1];
                    CHECK(lock->boss == room_facts[room - before].level[NW_ROOM_CARDS - 1]);
                    room_facts[room - before].flags |= 4;
                    room_facts[room - before + 1].flags |= 1;
                }
            }
            NwProgress after = progress;
            nw_progress_rooms(&after, nw_grades, room_facts, flags, level_times, relics);
            CHECK(after.room[room].card[i % NW_ROOM_CARDS].open || (room == 0 && !(was[1].flags & 1)));
            room_facts[SDL_max(room, 1) - 1] = was[0];
            room_facts[room] = was[1];
        }
    }
    CHECK(closed > 1000);
}

static void levels_status(void)
{
    static const NwGradeInfo four[] = { { 1, 3 }, { 2, 2 }, { 4, 1 }, { 0x1000, 1 } };
    int seen[NW_STATUS_TIME + 1] = { 0 }, needs[NW_NEED_NEXT_RELIC + 1] = { 0 }, most = 0;
    for (int k = 0; k < 4000; k++) {
        const bool dev = k & 1;
        random_save(dev ? four : nw_grades, dev ? 4 : NW_GRADE_COUNT, 0);
        for (int i = 0; i < NW_ROOMS * NW_ROOM_CARDS; i++) {
            const NwRoom *r = &progress.room[i / NW_ROOM_CARDS];
            const NwLevelCard *c = &r->card[i % NW_ROOM_CARDS];
            if (c->level < 0) {
                continue;
            }
            NwNeedRow row[NW_CARD_ROWS + 4];
            int missing, last = -1, counted = 0;
            const NwStatus status = nw_card_status(c, &missing);
            const int rows = nw_card_rows(c, progress.grades, row);
            CHECK(rows <= NW_CARD_ROWS && (!c->boss || rows == 0));
            for (int j = 0; j < rows; j++) {
                CHECK((int)row[j].need > last);
                last = (int)row[j].need;
                needs[last]++;
                counted += row[j].need != NW_NEED_NEXT_RELIC;
                const bool relic = row[j].need == NW_NEED_RELIC || row[j].need == NW_NEED_NEXT_RELIC;
                CHECK(relic == (row[j].grade >= 0) || row[j].need == NW_NEED_RELIC);
                CHECK(row[j].grade < 0 || (row[j].grade > c->best && c->time.grade[row[j].grade]));
                CHECK(row[j].after_crystal == (row[j].need == NW_NEED_RELIC && row[0].need == NW_NEED_CRYSTAL));
            }
            CHECK(counted == missing);
            const bool nothing = !c->won.crystal && !c->won.crate_gem && !c->won.gem && !c->won.relic;
            CHECK((status == NW_STATUS_LOCKED) == !c->open);
            CHECK((status == NW_STATUS_BEATEN) == (c->open && c->boss && c->beaten));
            CHECK((status == NW_STATUS_NONE) == (c->open && c->boss && !c->beaten));
            CHECK((status == NW_STATUS_NEW) == (c->open && !c->boss && nothing));
            CHECK((status == NW_STATUS_MISSING) == (c->open && !c->boss && !nothing && missing));
            seen[status]++;
            most = SDL_max(most, rows);
        }
    }
    CHECK(most == NW_CARD_ROWS);
    for (size_t i = 0; i < SDL_arraysize(seen); i++) {
        CHECK(seen[i] > 0);
    }
    for (size_t i = 0; i < SDL_arraysize(needs); i++) {
        CHECK(needs[i] > 0);
    }
}

static void levels_totals(void)
{
    for (int k = 0; k < 2000; k++) {
        random_save(nw_grades, NW_GRADE_COUNT, 0);
        NwCount crystals = { 0 }, crate_gems = { 0 }, gems = { 0 }, relics = { 0 };
        for (int r = 0; r < NW_ROOMS; r++) {
            const NwRoom *room = &progress.room[r];
            const NwCount from[] = { room->crystals, room->crate_gems, room->gems, room->relics };
            NwCount *const to[] = { &crystals, &crate_gems, &gems, &relics };
            for (size_t i = 0; i < SDL_arraysize(to); i++) {
                to[i]->won += from[i].won;
                to[i]->all += from[i].all;
            }
        }
        gems.won += crate_gems.won;
        gems.all += crate_gems.all;
        CHECK(memcmp(&crystals, &progress.crystals, sizeof(crystals)) == 0);
        CHECK(memcmp(&crate_gems, &progress.crate_gems, sizeof(crystals)) == 0);
        CHECK(memcmp(&gems, &progress.gems, sizeof(crystals)) == 0);
        CHECK(memcmp(&relics, &progress.relics, sizeof(crystals)) == 0);
    }
}

static void levels_pictures(void)
{
    NwMenuIn in = menu_in();
    save_of(true, nw_grades, NW_GRADE_COUNT, 0);
    for (int room = 0; room < NW_ROOMS; room++) {
        for (int card = 0; card < cards_in(room); card++) {
            const NwMenu m = open_levels(&in, room, card);
            for (int there = 0; there < 2; there++) {
                in.pictures = there ? UINT64_MAX : 0;
                nw_menu_draw(&m, &in, &paint);
                int asked[NW_LEVELS] = { 0 }, first = -1, numbers = 0;
                for (int i = 0; i < paint.n; i++) {
                    const NwPaintItem *t = &paint.item[i];
                    numbers += t->kind == NW_PAINT_TEXT && t->size == 64.0f;
                    if (t->kind == NW_PAINT_RECT && t->layer == NW_LAYER_PICTURE) {
                        first = first < 0 ? t->picture : first;
                        asked[t->picture]++;
                    }
                }
                CHECK(first == progress.room[room].card[card].level);
                for (int i = 0; i < cards_in(room); i++) {
                    CHECK(asked[progress.room[room].card[i].level] == 1 + (i == card));
                }
                CHECK(numbers == (there ? 0 : 5 + (card < 5)));
            }
        }
    }
}

static void levels_layout(void)
{
    static const float widths[] = { 960.0f, 1120.0f, 1152.0f, 1280.0f, 1680.0f, 2560.0f };
    static const NwGradeInfo four[] = { { 1, 3 }, { 2, 2 }, { 4, 1 }, { 0x1000, 1 } };
    int most = 0;
    for (int k = 0; k < NW_WORD_LANGUAGES * (int)SDL_arraysize(widths) * 16; k++) {
        const int kind = k / (NW_WORD_LANGUAGES * (int)SDL_arraysize(widths));
        const bool dev = kind & 1;
        NwMenuIn in = menu_in();
        in.language = k % NW_WORD_LANGUAGES;
        in.width = widths[k / NW_WORD_LANGUAGES % (int)SDL_arraysize(widths)];
        in.pictures = kind & 2 ? UINT64_MAX : 0;
        if (kind / 4 < 2) {
            save_of(kind / 4, dev ? four : nw_grades, dev ? 4 : NW_GRADE_COUNT, 0);
        } else {
            random_save(dev ? four : nw_grades, dev ? 4 : NW_GRADE_COUNT, 0);
        }
        for (int room = 0; room < NW_ROOMS; room++) {
            for (int card = 0; card < cards_in(room); card++) {
                const NwMenu m = open_levels(&in, room, card);
                char what[128];
                SDL_snprintf(what, sizeof(what), "room %d, card %d, language %d, width %.0f, case %d", room, card,
                             in.language, in.width, kind);
                nw_menu_draw(&m, &in, &paint);
                failures += layout_wrong(&paint, what);
                check_words(&paint, what);
                most = SDL_max(most, paint.n);
            }
        }
    }
    printf("levels: at most %d items of %d\n", most, NW_PAINT_ITEMS);
}

static const NwPaintItem *at_wumpa(bool value)
{
    const NwPaintItem *wumpa = NULL, *found = NULL;
    int wumpas = 0, left = 0;
    for (int i = 0; i < paint.n; i++) {
        if (paint.item[i].kind == NW_PAINT_MODEL) {
            wumpa = &paint.item[i];
            wumpas++;
        }
    }
    CHECK(wumpas == 1);
    for (int i = 0; wumpa && i < paint.n; i++) {
        const NwPaintItem *t = &paint.item[i];
        const bool label = SDL_fabsf(t->x - paint.left - paint.margin - 56.0f) < 0.01f;
        if (t->kind == NW_PAINT_TEXT && t->x < paint.width * 0.5f + 140.0f &&
            SDL_fabsf(t->y + t->h * 0.5f - wumpa->y - wumpa->h * 0.5f) < 0.01f) {
            left += label;
            found = label != value ? t : found;
        }
    }
    CHECK(left == 1);
    return found;
}

static int page_count(int tab)
{
    return tab ? NW_CONTROL_TARGETS : NW_CONTROL_BUTTONS;
}

static int bind(NwBindWhat what, int tab, int target)
{
    return nw_bind_value((NwBind){ what, tab != 0, target });
}

static NwMenu open_page(const NwMenuIn *in, int tab, int row)
{
    NwMenu m = open_menu(in, NW_SCREEN_BUTTONS, 0);
    for (int i = 0; i < tab; i++) {
        tap(&m, in, R1);
    }
    for (int i = 0; i < row; i++) {
        tap(&m, in, DOWN);
    }
    return m;
}

static bool page_is_on(const NwMenu *m, const NwMenuIn *in, int tab, int row)
{
    NwMenu copy = *m;
    const NwMenuOut out = tap(&copy, in, CROSS);
    if (row == page_count(tab)) {
        nw_menu_draw(m, in, &paint);
        return out.act == NW_ACT_NONE && out.sound == NW_SOUND_OK && nw_menu_top(&copy) == NW_SCREEN_QUESTION &&
               strcmp(at_wumpa(false)->text, nw_word(NW_WORD_DEFAULTS, in->language)) == 0;
    }
    return out.act == NW_ACT_SET && out.sound == NW_SOUND_OK && out.row == NW_ROW_BUTTONS &&
           out.value == bind(NW_BIND_LISTEN, tab, row) && nw_menu_top(&copy) == NW_SCREEN_BUTTONS && !copy.done &&
           memcmp(copy.slot, m->slot, sizeof(m->slot)) == 0;
}

static void page_in_view(const NwMenu *m, const NwMenuIn *in)
{
    nw_menu_draw(m, in, &paint);
    const NwPaintItem *label = at_wumpa(false);
    CHECK(label && label->y > LIST_TOP && label->y + label->h < LIST_END && label->tone == NW_TONE_SELECTED);
}

static void page_rows(void)
{
    static const uint16_t nothing[] = { LEFT, RIGHT, CIRCLE };
    for (int k = 0; k < 4; k++) {
        NwMenuIn in = menu_in();
        in.width = k & 1 ? 960.0f : 1280.0f;
        if (k & 2) {
            memset(&view, 0, sizeof(view));
        }
        for (int tab = 0; tab < 2; tab++) {
            const int all = page_count(tab) + 1;
            NwMenu m = open_page(&in, tab, 0);
            for (int i = 0; i < all * 2; i++) {
                CHECK(page_is_on(&m, &in, tab, i % all));
                page_in_view(&m, &in);
                for (size_t n = 0; n < SDL_arraysize(nothing); n++) {
                    const NwMenuOut out = tap(&m, &in, nothing[n]);
                    CHECK(silent(&out));
                }
                NwMenu other = m;
                CHECK(tap(&other, &in, i & 1 ? L1 : R1).sound == NW_SOUND_MOVE && page_is_on(&other, &in, !tab, 0));
                CHECK(tap(&m, &in, DOWN).sound == NW_SOUND_MOVE);
            }
            for (int i = all * 2; i-- > 0;) {
                CHECK(tap(&m, &in, UP).sound == NW_SOUND_MOVE && page_is_on(&m, &in, tab, i % all));
                page_in_view(&m, &in);
            }
            NwMenuOut out;
            int moves = 0;
            for (int t = 0; t < 400; t++) {
                nw_menu_step(&m, &in, DOWN, t ? 0 : DOWN, &out);
                moves += out.sound == NW_SOUND_MOVE;
            }
            CHECK(moves > 50);
        }
    }
}

static void page_clears(void)
{
    for (int tab = 0; tab < 2; tab++) {
        for (int row = 0; row <= page_count(tab); row++) {
            NwMenuIn in = menu_in();
            NwMenu m = open_page(&in, tab, row);
            NwControls c = view.s.controls;
            const bool last = row == page_count(tab), can = !last && nw_controls_change(&c, tab, row, 0);
            NwMenuOut out = tap(&m, &in, SQUARE);
            if (last || !(tab ? view.s.controls.keys : view.s.controls.pad)[row][0]) {
                CHECK(silent(&out));
                continue;
            }
            CHECK(out.act == NW_ACT_SET && out.row == NW_ROW_BUTTONS && out.value == bind(NW_BIND_CLEAR, tab, row));
            CHECK(out.sound == (can ? NW_SOUND_MOVE : NW_SOUND_NONE) && !m.done && page_is_on(&m, &in, tab, row));
            CHECK(nw_row_set(nw_row(out.row), &view, &view.s, out.value) == can);
            CHECK(memcmp(&view.s.controls, &c, sizeof(c)) == 0);
            memset(tab ? view.s.controls.keys[row] : view.s.controls.pad[row], 0, sizeof(c.pad[0]));
            out = tap(&m, &in, SQUARE);
            CHECK(silent(&out));
        }
    }
}

static void page_question(void)
{
    for (int tab = 0; tab < 2; tab++) {
        NwMenuIn in = menu_in();
        view.s.controls.left_deadzone = 33;
        view.s.controls.trigger_press = 66;
        NwMenu m = open_page(&in, tab, page_count(tab));
        const NwMenu on = m;
        CHECK(tap(&m, &in, CROSS).sound == NW_SOUND_OK && nw_menu_top(&m) == NW_SCREEN_QUESTION);
        nw_menu_draw(&m, &in, &paint);
        CHECK(painted(nw_word(NW_WORD_DEFAULTS_HELP, 0)) && painted(nw_word(NW_WORD_DEFAULTS, 0)));
        const NwMenu asked = m;
        NwMenuOut out = tap(&m, &in, CROSS);
        CHECK(out.act == NW_ACT_NONE && page_is_on(&m, &in, tab, page_count(tab)));
        m = asked;
        tap(&m, &in, RIGHT);
        out = tap(&m, &in, TRIANGLE);
        CHECK(out.act == NW_ACT_NONE && memcmp(m.slot[0].state, on.slot[0].state, sizeof(on.slot[0].state)) == 0);
        m = asked;
        tap(&m, &in, RIGHT);
        out = tap(&m, &in, CROSS);
        CHECK(out.act == NW_ACT_SET && out.row == NW_ROW_BUTTONS && out.value == bind(NW_BIND_DEFAULTS, tab, 0));
        CHECK(out.sound == NW_SOUND_OK && !m.done && page_is_on(&m, &in, tab, page_count(tab)));
        NwControls c = view.s.controls, defaults;
        nw_controls_defaults(&defaults);
        memset(c.pad, 1, sizeof(c.pad));
        memset(c.keys, 1, sizeof(c.keys));
        view.s.controls = c;
        CHECK(nw_row_set(nw_row(out.row), &view, &view.s, out.value));
        memcpy(tab ? (void *)c.keys : (void *)c.pad, tab ? (void *)defaults.keys : (void *)defaults.pad,
               tab ? sizeof(c.keys) : sizeof(c.pad));
        CHECK(memcmp(&view.s.controls, &c, sizeof(c)) == 0);
        m = asked;
        CHECK(tap(&m, &in, START).act == NW_ACT_RESUME);
    }
}

static void options_links(void)
{
    static const uint16_t keys[] = { LEFT, RIGHT, CROSS };
    int links = 0;
    for (int row = 0; row < NW_ROW_COUNT; row++) {
        const NwRow *r = nw_row(row);
        if (r->kind != NW_KIND_LINK) {
            continue;
        }
        links++;
        NwMenuIn in = menu_in();
        NwMenu m = open_options(&in, r->tab, row);
        nw_menu_draw(&m, &in, &paint);
        const NwPaintItem *more = painted(">");
        CHECK(more && more->tone == NW_TONE_SELECTED && !painted("<") && painted(nw_word(NW_WORD_SELECT, 0)));
        tap(&m, &in, UP);
        nw_menu_draw(&m, &in, &paint);
        int gold = 0;
        for (int i = 0; i < paint.n; i++) {
            gold += strcmp(paint.item[i].text, ">") == 0 && paint.item[i].tone == NW_TONE_LABEL;
        }
        CHECK(gold == 1);
        tap(&m, &in, DOWN);
        for (int k = 0; k < 6; k++) {
            in.counted = k < 3;
            NwMenuOut out = tap(&m, &in, keys[k % 3]);
            if (k < 5) {
                CHECK(silent(&out) && nw_options_chosen(&m) == row);
                continue;
            }
            CHECK(out.act == NW_ACT_NONE && out.sound == NW_SOUND_OK && nw_menu_top(&m) == NW_SCREEN_BUTTONS);
        }
        tap(&m, &in, R1);
        tap(&m, &in, DOWN);
        in.counted = true;
        CHECK(page_is_on(&m, &in, 1, 1));
        NwMenuOut out = tap(&m, &in, TRIANGLE);
        CHECK(out.act == NW_ACT_NONE && out.sound == NW_SOUND_BACK && nw_options_chosen(&m) == row);
        in.counted = false;
        CHECK(tap(&m, &in, CROSS).sound == NW_SOUND_OK && page_is_on(&m, &in, 0, 0));
    }
    CHECK(links > 0);
}

static bool page_texts(const NwMenu *m, const NwMenuIn *in, NwWord word)
{
    return shows(m, in, nw_word(word, in->language));
}

static void page_facts(void)
{
    NwMenuIn in = menu_in();
    const NwWord cards[] = { NW_WORD_PRESS_BUTTON, NW_WORD_PRESS_KEY, NW_WORD_CANCELS, NW_WORD_NEEDED, NW_WORD_NO_PAD };
    for (int k = 0; k < 2 * 2 * 2 * 3; k++) {
        const int tab = k & 1, listens = k / 8;
        for (int row = 0; row <= page_count(tab); row++) {
            NwMenu m = open_page(&in, tab, row);
            const int target = (row + 1) % (listens ? page_count(listens - 1) : 1);
            view.f.listening = listens ? bind(NW_BIND_LISTEN, listens - 1, target) : 0;
            view.f.refused = k & 2;
            view.f.has_pad = k & 4;
            const NwWord first = listens == 1               ? NW_WORD_PRESS_BUTTON
                                 : listens                  ? NW_WORD_PRESS_KEY
                                 : view.f.refused           ? NW_WORD_NEEDED
                                 : !tab && !view.f.has_pad  ? NW_WORD_NO_PAD
                                                            : NW_WORD_COUNT;
            for (size_t i = 0; i < SDL_arraysize(cards); i++) {
                const bool on = cards[i] == first || (listens && cards[i] == NW_WORD_CANCELS);
                CHECK(page_texts(&m, &in, cards[i]) == on);
            }
            CHECK(page_texts(&m, &in, NW_WORD_DEFAULTS_HELP) == (first == NW_WORD_COUNT && row == page_count(tab)));
            int dots = 0, bars = 0, plates = 0;
            nw_menu_draw(&m, &in, &paint);
            for (int i = 0; i < paint.n; i++) {
                const NwPaintItem *t = &paint.item[i];
                bars += bar_item(t) && t->kind == NW_PAINT_TEXT;
                plates += t->kind == NW_PAINT_RECT && t->layer == NW_LAYER_PLATE && !bar_item(t);
                if (strcmp(t->text, "...") == 0) {
                    dots++;
                    CHECK(t->tone == NW_TONE_SELECTED);
                }
            }
            CHECK(bars == (listens ? 0 : row == page_count(tab) ? 4 : 6));
            CHECK((plates > 0) == (first != NW_WORD_COUNT || row == page_count(tab)));
            if (row < page_count(tab)) {
                CHECK(strcmp(at_wumpa(true)->text, "...") != 0 && dots <= 1);
                view.f.listening = listens ? bind(NW_BIND_LISTEN, listens - 1, row) : 0;
                nw_menu_draw(&m, &in, &paint);
                CHECK((strcmp(at_wumpa(true)->text, "...") == 0) == (listens == tab + 1));
            }
            view.f.listening = 0;
        }
    }
}

static const char *page_value(const NwMenuIn *in, int tab, int row)
{
    const NwMenu m = open_page(in, tab, row);
    nw_menu_draw(&m, in, &paint);
    return at_wumpa(true)->text;
}

static void name_key(int at, uint16_t key, const char *name)
{
    view.f.key[at].source = key;
    SDL_strlcpy(view.f.key[at].name, name, sizeof(view.f.key[at].name));
}

static void page_values(void)
{
    static const struct {
        const char *name, *drawn;
    } keys[] = {
        { "Left Shift", "LEFT SHIFT" }, { "Z", "Z" },           { "ö", "Ö" },     { "Ü", "Ü" },     { "[", NULL },
        { "Keypad #", NULL },           { "", NULL },           { "Ж", NULL },    { "ß", "ß" },     { "é", "É" },
        { ";", NULL },                  { "Keypad +", "KEYPAD +" }, { "Å", NULL }, { "÷", NULL }, { "!", NULL },
    };
    NwMenuIn in = menu_in();
    uint16_t *bound = view.s.controls.keys[5];
    memset(bound, 0, sizeof(view.s.controls.keys[5]));
    CHECK(strcmp(page_value(&in, 1, 5), "-") == 0);
    for (size_t i = 0; i < SDL_arraysize(keys); i++) {
        bound[0] = 77;
        name_key(3, 77, keys[i].name);
        CHECK(strcmp(page_value(&in, 1, 5), keys[i].drawn ? keys[i].drawn : "KEY 77") == 0);
    }
    name_key(3, 78, "OLD");
    CHECK(strcmp(page_value(&in, 1, 5), "KEY 77") == 0);
    name_key(9, 77, "A");
    name_key(8, 80, "B");
    bound[1] = 80;
    bound[2] = 81;
    CHECK(strcmp(page_value(&in, 1, 5), "A / B / KEY 81") == 0);

    for (int style = 0; style <= NW_PROMPT_STYLES; style++) {
        for (int language = 0; language < NW_WORD_LANGUAGES; language++) {
            char name[SDL_GAMEPAD_BUTTON_COUNT + 2][64];
            in.language = language;
            view.f.pad_style = (NwPromptStyle)style;
            for (int i = 0; i < (int)SDL_arraysize(name); i++) {
                const int button = i - 2, source = i < 2 ? NW_CONTROL_TRIGGER + SDL_GAMEPAD_AXIS_LEFT_TRIGGER + i
                                                        : 1 + button;
                nw_buttons_name(&in, false, (uint16_t)source, name[i], sizeof(name[i]));
                CHECK(name[i][0]);
                for (int j = 0; j < i; j++) {
                    CHECK(strcmp(name[i], name[j]) != 0);
                }
            }
        }
    }
}

static void longest(NwMenuView *v, int tab)
{
    for (int i = 0; i < page_count(tab); i++) {
        for (int j = 0; j < NW_CONTROL_BINDS; j++) {
            const int n = i * NW_CONTROL_BINDS + j;
            if (tab) {
                v->s.controls.keys[i][j] = (uint16_t)(100 + n);
                name_key(n, (uint16_t)(100 + n), n % 3 ? "Keypad MemSubtract Wide" : "ÀÀÀÀ");
            } else {
                v->s.controls.pad[i][j] = (uint16_t)(1 + (i + (n % 2 ? SDL_GAMEPAD_BUTTON_DPAD_UP : 0) + j) %
                                                             SDL_GAMEPAD_BUTTON_COUNT);
            }
        }
    }
}

static void page_layout(void)
{
    static const float widths[] = { 960.0f, 1120.0f, 1152.0f, 1280.0f, 1680.0f, 2560.0f };
    int most = 0;
    for (int k = 0; k < NW_WORD_LANGUAGES * (int)SDL_arraysize(widths) * (NW_PROMPT_STYLES + 4); k++) {
        const int what = k / (NW_WORD_LANGUAGES * (int)SDL_arraysize(widths));
        NwMenuIn in = menu_in();
        in.language = k % NW_WORD_LANGUAGES;
        in.width = widths[k / NW_WORD_LANGUAGES % (int)SDL_arraysize(widths)];
        view.f.has_pad = what != NW_PROMPT_STYLES;
        view.f.refused = what == NW_PROMPT_STYLES + 1;
        view.f.pad_style = (NwPromptStyle)(what < NW_PROMPT_STYLES ? what : 0);
        for (int tab = 0; tab < 2; tab++) {
            if (what & 1) {
                longest(&view, tab);
            }
            NwMenu m = open_page(&in, tab, 0);
            for (int row = 0; row <= page_count(tab); row++) {
                char name[128];
                if (what >= NW_PROMPT_STYLES + 2) {
                    view.f.listening = bind(NW_BIND_LISTEN, what - NW_PROMPT_STYLES - 2, row % NW_CONTROL_BUTTONS);
                }
                SDL_snprintf(name, sizeof(name), "page %d, row %d, language %d, width %.0f, case %d", tab, row,
                             in.language, in.width, what);
                most = SDL_max(most, layout_options(&in, &m, name));
                const NwPaintItem label = copy_of(at_wumpa(false));
                const NwPaintItem value = row < page_count(tab) ? copy_of(at_wumpa(true)) : label;
                NwMenu ask = m;
                tap(&m, &in, DOWN);
                nw_menu_draw(&m, &in, &paint);
                for (int i = 0; i < paint.n && row + 1 < page_count(tab); i++) {
                    const NwPaintItem *t = &paint.item[i];
                    if ((t->slot == label.slot || t->slot == value.slot) && t->kind == NW_PAINT_TEXT) {
                        const NwPaintItem *was = t->slot == label.slot ? &label : &value;
                        CHECK(t->x == was->x && t->w == was->w && t->size == was->size);
                    }
                }
                if (row == page_count(tab) && !view.f.listening) {
                    tap(&ask, &in, CROSS);
                    nw_menu_draw(&ask, &in, &paint);
                    failures += layout_wrong(&paint, name);
                    check_words(&paint, name);
                }
            }
        }
    }
    printf("buttons: at most %d items of %d\n", most, NW_PAINT_ITEMS);
}

static NwMenuAct touches(const NwMenuOut *out)
{
    const NwRow *r = nw_row(out->row);
    return out->act == NW_ACT_SET && (r->home != NW_HOME_SAVE || r->id == NW_ROW_AUTOSAVE) ? NW_ACT_NONE : out->act;
}

static void carry_out(const NwMenuOut *out, NwMenuView *v)
{
    NwBind b;
    if (out->act == NW_ACT_SET && nw_row(out->row)->kind == NW_KIND_LINK) {
        CHECK(nw_bind_of(out->value, &b));
        v->f.listening = b.what == NW_BIND_LISTEN ? out->value : v->f.listening;
        v->f.refused = !nw_row_set(nw_row(out->row), v, &v->s, out->value);
        return;
    }
    CHECK(out->act != NW_ACT_SET || put(nw_row(out->row), v, out->value));
}

static void other_facts(NwMenuView *v)
{
    const uint32_t r = random_bits();
    if (r % 64 == 0) {
        v->f.listening = 0;
        v->f.refused = r >> 8 & 1;
        v->f.has_pad = r >> 9 & 1;
        v->f.pad_style = (NwPromptStyle)((r >> 10) % NW_PROMPT_STYLES);
    } else if (r % 64 == 1) {
        const bool keys = r >> 8 & 1;
        const int target = (int)((r >> 9) % (keys ? NW_CONTROL_TARGETS : NW_CONTROL_BUTTONS));
        nw_controls_bind(keys ? v->s.controls.keys : v->s.controls.pad, page_count(keys), target,
                         (uint16_t)((r >> 16) % 24));
    } else if (r % 64 == 2) {
        v->f.listening = bind(NW_BIND_LISTEN, r >> 8 & 1, (int)((r >> 9) % NW_CONTROL_BUTTONS));
    }
}

static int path_to(int row, uint16_t *keys)
{
    const NwRow *r = nw_row(row);
    int n = 0;
    keys[n++] = DOWN;
    keys[n++] = CROSS;
    for (int i = 0; i < r->tab; i++) {
        keys[n++] = R1;
    }
    for (int i = next_row(r->tab, NW_ROW_COUNT - 1, 1); i != row; i = next_row(r->tab, i, 1)) {
        keys[n++] = DOWN;
    }
    keys[n++] = CROSS;
    return n;
}

static int path_down(uint16_t *keys)
{
    int n = 0, count;
    nw_pause_rows(&count);
    for (int i = (int)(random_bits() >> 8) % count; i > 0; i--) {
        keys[n++] = DOWN;
    }
    keys[n++] = CROSS;
    return n;
}

static int any_row(bool link)
{
    int row;
    do {
        row = (int)(random_bits() >> 8) % NW_ROW_COUNT;
    } while (nw_row(row)->tab == NW_TAB_NONE || nw_row(row)->kind == NW_KIND_SECTION ||
             (link && nw_row(row)->kind != NW_KIND_LINK));
    return row;
}

static void two_machines(void)
{
    NwMenuIn a = menu_in(), b = menu_in();
    NwGameWords other = words;
    other.level = "X";
    save_of(false, nw_grades, NW_GRADE_COUNT, 0);
    b.game = &other;
    b.language = 2;
    b.width = 2560.0f;
    b.measure = wider;
    b.desktop = "LINUX";
    b.tick = 977;
    b.version = NULL;
    static NwMenuView there;
    view_of(&there, false);
    b.view = &there;
    there.save = view.save;
    there.save.newer_autosave = there.save.can_autosave = true;
    view.save.can_autosave = false;
    there.s.window = NW_WINDOW_BORDERLESS;
    there.s.fog = 75;
    there.s.movement = (NwMovement)NW_MOVEMENT_RETAIL;
    NwMenu ma, mb;
    int acts[NW_ACT_COUNT] = { 0 }, screens[NW_SCREEN_COUNT] = { 0 }, bad = 0, sets = 0, binds = 0;
    int row = NW_OPTIONS_NONE;
    uint16_t held = 0, path[NW_ROW_COUNT + NW_TAB_COUNT + 3];
    int step = 0, steps = 0;
    nw_menu_open(&ma, &a, NW_SCREEN_PAUSE, 0);
    nw_menu_open(&mb, &b, NW_SCREEN_PAUSE, 0);
    for (int i = 0; i < 200000 && !bad; i++) {
        uint16_t was = held;
        uint32_t r = random_bits();
        if (step < steps * 2) {
            held = step & 1 ? path[step / 2] : 0;
            step++;
        } else if (r % 3 == 0) {
            held ^= (uint16_t)(1u << (r >> 8 & 15));
        } else if (r % 7 == 0) {
            held = 0;
        }
        NwMenuOut oa, ob;
        nw_menu_step(&ma, &a, held, held & (uint16_t)~was, &oa);
        nw_menu_step(&mb, &b, held, held & (uint16_t)~was, &ob);
        a.tick++;
        b.tick++;
        b.pictures = (uint64_t)random_bits() << 32 | random_bits();
        nw_menu_draw(&mb, &b, &paint);
        const bool set = touches(&oa) || touches(&ob);
        bad += touches(&oa) != touches(&ob) || (set && (oa.row != ob.row || oa.value != ob.value));
        const int now = nw_options_chosen(&ma);
        bad += (now == NW_OPTIONS_NONE || now != row) && oa.sound != ob.sound && !(oa.act | ob.act);
        bad += now != nw_options_chosen(&mb) || ma.depth != mb.depth || ma.done != mb.done;
        row = now;
        sets += set;
        carry_out(&oa, &view);
        carry_out(&ob, &there);
        other_facts(&view);
        other_facts(&there);
        for (int d = 0; d < ma.depth; d++) {
            bad += ma.slot[d].screen != mb.slot[d].screen;
            bad += ma.slot[d].screen != NW_SCREEN_OPTIONS &&
                   memcmp(ma.slot[d].state, mb.slot[d].state, sizeof(ma.slot[d].state)) != 0;
        }
        binds += oa.act == NW_ACT_SET && oa.row == NW_ROW_BUTTONS && nw_menu_top(&ma) == NW_SCREEN_BUTTONS;
        screens[nw_menu_top(&ma)]++;
        acts[oa.act]++;
        if (ma.done || i % 997 == 0) {
            static const bool hubs[] = { false, true, false };
            a.in_hub = b.in_hub = hubs[i % 3];
            a.time_trial = b.time_trial = i % 3 == 2;
            a.counted = b.counted = i % 5 == 0;
            a.awards = b.awards = i % 7 == 0;
            random_save(nw_grades, NW_GRADE_COUNT, i % 44);
            nw_progress_start(&progress, i % 44, i % NW_ROOMS, -1);
            nw_menu_open(&ma, &a, NW_SCREEN_PAUSE, 0);
            nw_menu_open(&mb, &b, NW_SCREEN_PAUSE, 0);
            step = 0;
            steps = i % 8 == 0 ? 0 : i % 8 < 5 ? path_to(any_row(i & 1), path) : path_down(path);
        }
    }
    CHECK(bad == 0 && sets > 50 && binds > 50);
    for (int i = 0; i < NW_ACT_COUNT; i++) {
        CHECK(acts[i] > 0);
    }
    for (int i = 0; i < NW_SCREEN_COUNT; i++) {
        CHECK(screens[i] > 0);
    }
}

static void border(const char *dir)
{
    int count = 0, lines = 0;
    char **files = SDL_GlobDirectory(dir, "*", 0, &count);
    CHECK(files && count > 10);
    for (int i = 0; files && i < count; i++) {
        char path[1024];
        SDL_snprintf(path, sizeof(path), "%s/%s", dir, files[i]);
        char *text = SDL_LoadFile(path, NULL), *save = NULL;
        CHECK(text != NULL);
        for (char *l = text ? SDL_strtok_r(text, "\r\n", &save) : NULL; l; l = SDL_strtok_r(NULL, "\r\n", &save)) {
            char name[256];
            if (sscanf(l, " # include \"%255[^\"]", name) != 1 && sscanf(l, " # include <%255[^>]", name) != 1) {
                continue;
            }
            lines++;
            bool registry = SDL_strncmp(files[i], "registry.", 9) == 0;
            bool ours = SDL_strncmp(name, "menus/", 6) == 0, sdl = SDL_strcmp(name, "SDL3/SDL.h") == 0;
            bool plain = !SDL_strchr(name, '/') && !SDL_strstr(name, "gl") && !SDL_strstr(name, "GL");
            if (!ours && !sdl && !plain && !(registry && SDL_strcmp(name, "frontend/settings.h") == 0)) {
                fprintf(stderr, "%s includes %s\n", files[i], name);
                failures++;
            }
        }
        SDL_free(text);
    }
    CHECK(lines > count);
    SDL_free(files);
}

int main(int argc, char **argv)
{
    CHECK(argc == 2);
    facts();
    keys();
    stack();
    pause_rows();
    slots();
    painting();
    layout();
    options_rows();
    options_visits();
    options_change();
    options_held();
    options_autosave();
    options_notes();
    options_layout();
    options_links();
    page_rows();
    page_clears();
    page_question();
    page_facts();
    page_values();
    page_layout();
    levels_moves();
    levels_start();
    levels_play();
    levels_visits();
    levels_locks();
    levels_status();
    levels_totals();
    levels_pictures();
    levels_layout();
    have();
    covering();
    version_line();
    words_table();
    counting();
    two_machines();
    if (argc == 2) {
        border(argv[1]);
    }
    if (failures) {
        fprintf(stderr, "menus: %d failures\n", failures);
        return 1;
    }
    puts("menus: ok");
    return 0;
}
