#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "frontend/settings.h"
#include "menus/rowtext.h"
#include "platform/paths.h"

static int failures;
static char root[1100];

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            fprintf(stderr, "%s:%d: CHECK(%s) failed; last error: %s\n", __FILE__, __LINE__, #cond, SDL_GetError()); \
            failures++; \
        } \
    } while (0)

#define CHECK_ROW(r, cond) \
    do { \
        if (!(cond)) { \
            fprintf(stderr, "%s:%d: %s, %s: CHECK(%s) failed\n", __FILE__, __LINE__, (r)->panel ? (r)->panel : "", \
                    (r)->name, #cond); \
            failures++; \
        } \
    } while (0)

static void start(NwMenuView *v, bool facts)
{
    static const char *const cards[] = { "Quite Fast Card With A Long Name", "Slow Card" };
    memset(v, 0, sizeof(*v));
    nw_settings_defaults(&v->s);
    if (!facts) {
        return;
    }
    v->f.resolutions = NW_MENU_SIZES;
    for (int i = 0; i < NW_MENU_SIZES; i++) {
        v->f.resolution[i] = (NwResolution){ 3840 - 40 * i, 2160 - 30 * i };
    }
    v->f.cards = (int)SDL_arraysize(cards);
    for (int i = 0; i < v->f.cards; i++) {
        SDL_strlcpy(v->f.card[i], cards[i], sizeof(v->f.card[i]));
    }
    v->f.can_pick_card = true;
    v->f.custom = v->s.movement;
    v->f.custom.monkey_bar_speed++;
}

static bool same(const void *a, const void *b)
{
    return memcmp(a, b, sizeof(NwSettings)) == 0;
}

static bool saved(size_t field)
{
#define UNSAVED(type, f, def) &&field != offsetof(NwSettings, f)
    return true NW_GAME_SWITCHES_UNSAVED(UNSAVED);
#undef UNSAVED
}

static bool in_panel(const NwRow *r, const char *panel)
{
    return r->panel && panel && strcmp(r->panel, panel) == 0;
}

static void table(void)
{
    int count;
    const NwRow *rows = nw_rows(&count);
    NwMenuView v;
    start(&v, true);
    CHECK(count == NW_ROW_COUNT && !nw_row(-1) && !nw_row(count));
    for (int i = 0; i < count; i++) {
        const NwRow *r = &rows[i];
        CHECK(r->name && r->name[0]);
        CHECK_ROW(r, r->panel ? r->panel[0] != '\0' : r->tab != NW_TAB_NONE);
        CHECK_ROW(r, r->id == i && nw_row(i) == r);
        CHECK_ROW(r, r->tab < NW_TAB_COUNT || r->tab == NW_TAB_NONE);
        CHECK_ROW(r, (r->kind == NW_KIND_SECTION) == (r->home == NW_HOME_NONE));
        CHECK_ROW(r, r->kind != NW_KIND_TOGGLE || (r->type == NW_TYPE_BOOL && nw_row_count(r, &v) == 2));
        CHECK_ROW(r, r->kind != NW_KIND_TOGGLE || !r->choice || r->choices == 2);
        CHECK_ROW(r, r->kind != NW_KIND_SLIDER || (r->type == NW_TYPE_INT && r->min < r->max && r->step > 0));
        CHECK_ROW(r, r->kind != NW_KIND_CHOICE || (nw_row_count(r, &v) >= 2 && nw_row_count(r, &v) <= NW_MENU_CHOICES));
        for (int j = 0; j < i; j++) {
            const NwRow *q = &rows[j];
            bool heads = r->kind == NW_KIND_SECTION, head = q->kind == NW_KIND_SECTION;
            CHECK_ROW(r, heads != head || !in_panel(q, r->panel) || strcmp(r->name, q->name) != 0);
            CHECK_ROW(r, heads || head || r->home != q->home || r->field != q->field);
        }
        if (r->kind == NW_KIND_SECTION) {
            int own = 0, shown[4] = { 0 };
            CHECK_ROW(r, r->tab != NW_TAB_NONE && i + 1 < count && rows[i + 1].tab == r->tab);
            for (int j = i + 1; j < count && rows[j].kind != NW_KIND_SECTION; j++) {
                bool mine = in_panel(&rows[j], r->panel);
                own += mine;
                for (int k = 0; k < 4; k++) {
                    shown[k] += mine && nw_row_shown(&rows[j], k & 1, k & 2);
                }
            }
            CHECK_ROW(r, !r->panel || own > 0);
            for (int k = 0; r->panel && k < 4; k++) {
                CHECK_ROW(r, nw_row_shown(r, k & 1, k & 2) == (shown[k] > 0));
            }
        }
    }
}

static int rows_of(size_t field)
{
    int count, n = 0;
    const NwRow *r = nw_rows(&count);
    for (int i = 0; i < count; i++) {
        n += r[i].home == NW_HOME_SETTINGS && r[i].field == field;
    }
    return n;
}

static int wanted(const char *name)
{
    static const char *const hidden[] = { "hub_gem" };
    for (size_t i = 0; i < SDL_arraysize(hidden); i++) {
        if (strcmp(name, hidden[i]) == 0) {
            return 0;
        }
    }
    return 1;
}

static void switches(void)
{
#define LISTED(type, f, def) CHECK(rows_of(offsetof(NwSettings, f)) == wanted(#f));
    NW_GAME_SWITCHES(LISTED)
    NW_GAME_SWITCHES_UNSAVED(LISTED)
#undef LISTED
    CHECK(rows_of(offsetof(NwSettings, hardware_speed)) == 1);
    CHECK(rows_of(offsetof(NwSettings, discord)) == 1);
    CHECK(rows_of(offsetof(NwSettings, updates)) == 1);
}

static char *file_text(const NwSettings *s)
{
    char path[1200];
    SDL_snprintf(path, sizeof(path), "%s%s", root, NW_PATHS_SETTINGS);
    return nw_settings_save(s, root) ? SDL_LoadFile(path, NULL) : NULL;
}

static int changed_line(const NwSettings *was, const NwSettings *now, char *word, size_t size)
{
    char *a = file_text(was), *b = file_text(now);
    int lines = 0;
    word[0] = '\0';
    CHECK(a && b);
    for (const char *p = a, *q = b; p && q && *p && *q;) {
        size_t m = strcspn(p, "\n"), n = strcspn(q, "\n");
        if (m != n || memcmp(p, q, n) != 0) {
            const char *is = SDL_strnstr(q, " = ", n);
            lines++;
            if (is) {
                size_t len = n - (size_t)(is + 3 - q), quoted = is[3] == '"';
                SDL_strlcpy(word, is + 3 + quoted, SDL_min(size, len - 2 * quoted + 1));
            }
        }
        p += m + (p[m] != '\0');
        q += n + (q[n] != '\0');
    }
    SDL_free(a);
    SDL_free(b);
    return lines;
}

static void in_file(const NwRow *r, const NwMenuView *v, const NwSettings *was, int value)
{
    NwMenuView back = *v, def = *v;
    char word[NW_GPU_NAME], buf[32];
    bool kept = saved(r->field);
    CHECK_ROW(r, nw_settings_equal(was, &v->s) == !kept);
    const int lines = changed_line(was, &v->s, word, sizeof(word));
    CHECK_ROW(r, r->type == NW_TYPE_MOVEMENT ? lines > 0 : lines == kept);
    nw_settings_defaults(&back.s);
    nw_settings_defaults(&def.s);
    CHECK_ROW(r, nw_settings_load(&back.s, root));
    CHECK_ROW(r, nw_row_get(r, &back) == (kept ? value : nw_row_get(r, &def)));
    if (!kept || r->kind == NW_KIND_SLIDER || r->type == NW_TYPE_MOVEMENT) {
        return;
    }
    if (r->type == NW_TYPE_BOOL) {
        CHECK_ROW(r, strcmp(word, value ? "true" : "false") == 0);
    } else if (strcmp(word, "0") != 0) {
        CHECK_ROW(r, SDL_strcasestr(nw_row_name(r, v, value, buf, sizeof(buf)), word));
    }
}

static void values(void)
{
    int count;
    const NwRow *r = nw_rows(&count);
    for (int i = 0; i < count; i++, r++) {
        NwMenuView v, clean;
        NwSettings was;
        int list[NW_MENU_CHOICES], n = 0;
        start(&v, true);
        clean = v;
        if (r->home != NW_HOME_SETTINGS) {
            memcpy(&was, &v.s, sizeof(was));
            CHECK_ROW(r, !nw_row_set(r, &v, &v.s, 0) && !nw_row_set(r, &v, &v.s, 1) && same(&was, &v.s));
            continue;
        }
        if (r->kind == NW_KIND_SLIDER) {
            list[n++] = r->min;
            list[n++] = (r->min + r->max) / 2;
            list[n++] = r->max;
        }
        for (int k = 0; r->kind != NW_KIND_SLIDER && k < SDL_min(nw_row_count(r, &v), NW_MENU_CHOICES); k++) {
            list[n++] = k;
        }
        for (int k = 0; k < n; k++) {
            CHECK_ROW(r, nw_row_set(r, &v, &v.s, list[(k + 1) % n]));
            memcpy(&was, &v.s, sizeof(was));
            CHECK_ROW(r, nw_row_set(r, &v, &v.s, list[k]) && nw_row_get(r, &v) == list[k]);
            in_file(r, &v, &was, list[k]);
            memcpy((char *)&was + r->field, (char *)&v.s + r->field, r->size);
            CHECK_ROW(r, same(&was, &v.s));
            CHECK_ROW(r, nw_row_set(r, &clean, &clean.s, list[k]) && same(&clean.s, &v.s));
            start(&clean, true);
        }
        memcpy(&was, &v.s, sizeof(was));
        if (r->kind == NW_KIND_SLIDER) {
            CHECK_ROW(r, nw_row_set(r, &v, &v.s, r->min - 1) && nw_row_get(r, &v) == r->min);
            CHECK_ROW(r, nw_row_set(r, &v, &v.s, r->max + 1) && nw_row_get(r, &v) == r->max);
        } else {
            CHECK_ROW(r, !nw_row_set(r, &v, &v.s, -1) && !nw_row_set(r, &v, &v.s, n) && same(&was, &v.s));
        }
    }
}

static void own(const NwMenuView *v, int id, const char *name)
{
    const NwRow *r = nw_row(id);
    NwSettings s;
    char buf[32];
    memcpy(&s, &v->s, sizeof(s));
    CHECK_ROW(r, nw_row_get(r, v) == -1);
    CHECK_ROW(r, strcmp(nw_row_name(r, v, -1, buf, sizeof(buf)), name) == 0);
    CHECK_ROW(r, !nw_row_set(r, v, &s, -1) && !nw_row_set(r, v, &s, nw_row_count(r, v)) && same(&s, &v->s));
    CHECK_ROW(r, nw_row_set(r, v, &s, 0) && !same(&s, &v->s));
    CHECK_ROW(r, nw_row_waits(r, v) == (id == NW_ROW_GRAPHICS_CARD));
}

static void own_values(bool facts)
{
    NwMenuView v;
    start(&v, facts);
    v.s.fps = 75;
    v.s.msaa = 3;
    v.s.aspect = 2.39f;
    v.s.hud = 1.6f;
    v.s.resolution = (NwResolution){ 1234, 567 };
    SDL_strlcpy(v.s.gpu, "Old Card", sizeof(v.s.gpu));
    own(&v, NW_ROW_FRAME_RATE, "75");
    own(&v, NW_ROW_MSAA, "3");
    own(&v, NW_ROW_ASPECT, "2.39");
    own(&v, NW_ROW_HUD, "1.6");
    own(&v, NW_ROW_RESOLUTION, "1234x567");
    own(&v, NW_ROW_GRAPHICS_CARD, "Old Card");
}

static bool named(int id, int index, const char *name)
{
    NwMenuView v;
    char buf[32];
    start(&v, true);
    return strcmp(nw_row_name(nw_row(id), &v, index, buf, sizeof(buf)), name) == 0;
}

static void names(void)
{
    int count;
    const NwRow *r = nw_rows(&count);
    for (int i = 0; i < count; i++) {
        CHECK_ROW(r + i, r[i].kind != NW_KIND_TOGGLE || (named(i, 0, "Off") && named(i, 1, "On") && named(i, 2, "")));
    }
    CHECK(named(NW_ROW_GEMS, 0, "Retail") && named(NW_ROW_GEMS, 1, "Enhanced"));
    CHECK(named(NW_ROW_MSAA, 0, "Off"));
    CHECK(named(NW_ROW_RESOLUTION, 1, "3840x2160") && named(NW_ROW_GRAPHICS_CARD, 2, "Slow Card"));
}

static void no_facts(void)
{
    static const int ids[] = { NW_ROW_RESOLUTION, NW_ROW_GRAPHICS_CARD };
    NwMenuView v;
    char buf[32];
    start(&v, false);
    for (size_t i = 0; i < SDL_arraysize(ids); i++) {
        const NwRow *r = nw_row(ids[i]);
        CHECK_ROW(r, nw_row_count(r, &v) == 1 && nw_row_get(r, &v) == 0);
        CHECK_ROW(r, SDL_strcasecmp(nw_row_name(r, &v, 0, buf, sizeof(buf)), "auto") == 0);
        CHECK_ROW(r, nw_row_set(r, &v, &v.s, 0) && !nw_row_set(r, &v, &v.s, 1) && nw_row_get(r, &v) == 0);
    }
    own_values(false);
}

static void save_rows(void)
{
    NwMenuView v;
    start(&v, true);
    v.save = (NwSaveOptions){ .music = 35, .sfx = 60, .language = 4, .surround = true };
    CHECK(nw_row_get(nw_row(NW_ROW_MUSIC), &v) == 35 && nw_row_get(nw_row(NW_ROW_SFX), &v) == 60);
    CHECK(nw_row_get(nw_row(NW_ROW_LANGUAGE), &v) == 4 && nw_row_get(nw_row(NW_ROW_SURROUND), &v) == 1);
    CHECK(nw_row_get(nw_row(NW_ROW_AUTOSAVE), &v) == 0);
}

static void put(const NwRow *r, NwMenuView *v, int value)
{
    char *save = (char *)&v->save + r->field;
    if (r->home == NW_HOME_SETTINGS) {
        CHECK_ROW(r, nw_row_set(r, v, &v->s, value));
    } else if (r->type == NW_TYPE_BOOL) {
        *(bool *)save = value != 0;
    } else {
        *(int *)save = r->kind == NW_KIND_SLIDER ? value : (int)r->choice[value].value;
    }
    CHECK_ROW(r, nw_row_get(r, v) == value);
}

static void step_slider(const NwRow *r, NwMenuView *v)
{
    for (int value = r->min; value <= r->max; value++) {
        int up = value + 1, down = value - 1;
        while (up % r->step && up < r->max) {
            up++;
        }
        while (down % r->step && down > r->min) {
            down--;
        }
        put(r, v, value);
        for (int again = 0; again < 2; again++) {
            CHECK_ROW(r, nw_row_step(r, v, 1, again) == SDL_min(up, r->max));
            CHECK_ROW(r, nw_row_step(r, v, -1, again) == SDL_max(down, r->min));
        }
    }
}

static void step_choice(const NwRow *r, NwMenuView *v, int count)
{
    const bool holds = nw_row_count(r, v) > 6;
    for (int value = 0; value < count; value++) {
        const int up = (value + 1) % count, down = (value + count - 1) % count;
        put(r, v, value);
        CHECK_ROW(r, nw_row_step(r, v, 1, false) == up && nw_row_step(r, v, -1, false) == down);
        CHECK_ROW(r, nw_row_step(r, v, 1, true) == (holds && up ? up : value));
        CHECK_ROW(r, nw_row_step(r, v, -1, true) == (holds && value ? down : value));
    }
}

static void steps(void)
{
    int count;
    const NwRow *r = nw_rows(&count);
    for (int i = 0; i < count; i++, r++) {
        NwMenuView v;
        start(&v, true);
        if (r->kind == NW_KIND_SLIDER) {
            step_slider(r, &v);
        } else if (r->kind != NW_KIND_SECTION) {
            step_choice(r, &v, nw_row_count(r, &v));
        }
    }
}

static void steps_from_own_values(void)
{
    static const struct {
        int row, left, right;
    } from[] = { { NW_ROW_FRAME_RATE, 1, 2 }, { NW_ROW_MSAA, 1, 2 }, { NW_ROW_ASPECT, 4, 5 }, { NW_ROW_HUD, 2, 1 },
                 { NW_ROW_RESOLUTION, NW_MENU_SIZES, 0 }, { NW_ROW_GRAPHICS_CARD, 2, 0 } };
    NwMenuView v;
    start(&v, true);
    v.s.fps = 75;
    v.s.msaa = 3;
    v.s.aspect = 2.39f;
    v.s.hud = 1.6f;
    v.s.resolution = (NwResolution){ 1234, 567 };
    SDL_strlcpy(v.s.gpu, "Old Card", sizeof(v.s.gpu));
    for (size_t i = 0; i < SDL_arraysize(from); i++) {
        const NwRow *r = nw_row(from[i].row);
        CHECK_ROW(r, nw_row_get(r, &v) == -1);
        CHECK_ROW(r, nw_row_step(r, &v, -1, false) == from[i].left && nw_row_step(r, &v, 1, false) == from[i].right);
    }
    v.s.fps = 500;
    v.s.msaa = 16;
    CHECK(nw_row_step(nw_row(NW_ROW_FRAME_RATE), &v, 1, false) == 0);
    CHECK(nw_row_step(nw_row(NW_ROW_FRAME_RATE), &v, -1, false) == 3);
    CHECK(nw_row_step(nw_row(NW_ROW_MSAA), &v, 1, false) == 0);
}

static void profile(void)
{
    const NwRow *r = nw_row(NW_ROW_PROFILE);
    const int retail = NW_MOVEMENT_PROFILE_RETAIL, enhanced = NW_MOVEMENT_PROFILE_NHANCED;
    const int custom = NW_MOVEMENT_PROFILE_CUSTOM;
    NwMenuView v;
    NwMovement mine;
    start(&v, true);
    mine = v.f.custom;
    put(r, &v, custom);
    CHECK(memcmp(&v.s.movement, &mine, sizeof(mine)) == 0);
    put(r, &v, retail);
    CHECK(memcmp(&v.s.movement, &mine, sizeof(mine)) != 0);
    CHECK(nw_row_step(r, &v, -1, false) == custom);
    memset(&v.f.custom, 0, sizeof(v.f.custom));
    CHECK(nw_row_step(r, &v, -1, false) == enhanced && nw_row_step(r, &v, 1, false) == enhanced);
    CHECK(!nw_row_set(r, &v, &v.s, custom) && nw_row_get(r, &v) == retail);
    put(r, &v, enhanced);
    CHECK(nw_row_step(r, &v, -1, false) == retail && nw_row_step(r, &v, 1, false) == retail);
    v.s.movement = mine;
    CHECK(nw_row_get(r, &v) == custom);
    CHECK(nw_row_step(r, &v, -1, false) == enhanced && nw_row_step(r, &v, 1, false) == retail);
}

static void marks(void)
{
    int count, marked = 0;
    const NwRow *r = nw_rows(&count);
    NwMenuView v;
    start(&v, true);
    for (int i = 0; i < count; i++, r++) {
        if (r->nuworld) {
            CHECK_ROW(r, r->kind == NW_KIND_SLIDER && nw_row_get(r, &v) == r->nuworld && r->ps2 != r->nuworld);
            marked++;
        }
    }
    CHECK(marked > 0);
}

static NwGameWords game_words(void)
{
    static const char *const languages[] = { "ENGLISH", "FRANCAIS", "DEUTSCH", "ITALIANO", "ESPANOL", "NEDERLANDS" };
    NwGameWords w = {
        .warp_room = "WARP ROOM", .on = "ON", .off = "OFF", .surround = "SURROUND", .language = "LANGUAGE"
    };
    memcpy(w.languages, languages, sizeof(w.languages));
    return w;
}

static void texts(void)
{
    int count;
    const NwRow *rows = nw_rows(&count);
    const NwGameWords words = game_words();
    NwMenuView v;
    start(&v, true);
    v.save.surround = true;
    NwMenuIn in = { .game = &words, .view = &v };
    for (in.language = 0; in.language < NW_WORD_LANGUAGES; in.language++) {
        for (int i = 0; i < NW_TAB_COUNT; i++) {
            CHECK(nw_tab_word(i, in.language)[0]);
        }
        for (int i = 0; i < count; i++) {
            const NwRow *r = &rows[i];
            char buf[72];
            if (r->tab == NW_TAB_NONE) {
                continue;
            }
            CHECK_ROW(r, nw_row_label(r, &in).text && nw_row_label(r, &in).text[0]);
            CHECK_ROW(r, (nw_row_help(r, in.language)[0] != '\0') == (r->kind != NW_KIND_SECTION));
            for (int k = 0; r->kind != NW_KIND_SECTION && k < nw_row_count(r, &v); k++) {
                put(r, &v, r->kind == NW_KIND_SLIDER ? r->min : k);
                CHECK_ROW(r, nw_row_value(r, &in, buf, sizeof(buf)).text[0]);
            }
        }
    }
    CHECK(!nw_tab_word(-1, 0)[0] && !nw_tab_word(NW_TAB_COUNT, 0)[0] && !nw_tab_word(0, NW_WORD_LANGUAGES)[0]);
}

static bool reads(const NwMenuView *v, int id, const char *text)
{
    const NwGameWords words = game_words();
    const NwMenuIn in = { .game = &words, .view = v, .language = 2 };
    char buf[72];
    const char *is = nw_row_value(nw_row(id), &in, buf, sizeof(buf)).text;
    if (strcmp(is, text) != 0) {
        fprintf(stderr, "%s: \"%s\", not \"%s\"\n", nw_row(id)->name, is, text);
    }
    return strcmp(is, text) == 0;
}

static void value_texts(void)
{
    NwMenuView v;
    start(&v, true);
    v.s.window = NW_WINDOW_WINDOWED;
    v.s.vsync = NW_VSYNC_ADAPTIVE;
    v.s.scale = 4;
    v.s.msaa = 0;
    v.s.filter = NW_FILTER_NEAREST;
    v.s.aspect = 16.0f / 9.0f;
    v.s.resolution = (NwResolution){ 1920, 1080 };
    v.s.controls.prompts = NW_PROMPTS_XBOX;
    v.s.draw_distance = 375;
    v.s.fps = 75;
    SDL_strlcpy(v.s.gpu, "Radeon\xC2\xAE [Pro] W6800@x2", sizeof(v.s.gpu));
    v.save.language = 4;
    CHECK(reads(&v, NW_ROW_WINDOW, "FENSTER") && reads(&v, NW_ROW_VSYNC, "ADAPTIV"));
    CHECK(reads(&v, NW_ROW_INTERNAL_SCALE, "4X") && reads(&v, NW_ROW_MSAA, "OFF"));
    CHECK(reads(&v, NW_ROW_TEXTURE_FILTER, "NEAREST") && reads(&v, NW_ROW_ASPECT, "16:9"));
    CHECK(reads(&v, NW_ROW_RESOLUTION, "1920X1080") && reads(&v, NW_ROW_PROMPTS, "XBOX"));
    CHECK(reads(&v, NW_ROW_DRAW_DISTANCE, "375%") && reads(&v, NW_ROW_FRAME_RATE, "75"));
    CHECK(reads(&v, NW_ROW_GRAPHICS_CARD, "RADEON PRO W6800X2") && reads(&v, NW_ROW_LANGUAGE, "ESPANOL"));
    put(nw_row(NW_ROW_PROFILE), &v, NW_MOVEMENT_PROFILE_NHANCED);
    CHECK(reads(&v, NW_ROW_PROFILE, "N. HANCED"));
}

static void open_rows(void)
{
    int count;
    const NwRow *r = nw_rows(&count);
    NwMenuView v;
    start(&v, true);
    static const int desktop[] = { NW_ROW_WINDOW, NW_ROW_RESOLUTION, NW_ROW_VSYNC, NW_ROW_GRAPHICS_CARD, NW_ROW_DISCORD };
    for (int k = 0; k < 128 * NW_WINDOW_MODES; k++) {
        const bool counted = k & 16;
        v.s.window = (NwWindowMode)(k / 128);
        v.f.launcher = k & 64;
        v.f.android = k & 32;
        v.f.can_pick_card = k & 1;
        v.f.play = k & 2;
        v.save.can_language = k & 4;
        v.save.can_autosave = k & 8;
        for (int i = 0; i < count; i++) {
            bool open = i == NW_ROW_RESOLUTION           ? v.s.window != NW_WINDOW_BORDERLESS
                        : i == NW_ROW_GRAPHICS_CARD      ? v.f.can_pick_card
                        : i == NW_ROW_LANGUAGE           ? v.save.can_language
                        : i == NW_ROW_AUTOSAVE           ? v.save.can_autosave
                        : i >= NW_ROW_TOUCH_SIZE && i <= NW_ROW_TOUCH_SHOULDERS ? v.f.android
                        : i == NW_ROW_UPDATES            ? v.f.play && !v.f.launcher
                        : r[i].shown == NW_MENU_PLAY     ? v.f.play
                                                         : true;
            for (size_t d = 0; d < SDL_arraysize(desktop); d++) {
                open = open && !(v.f.android && i == desktop[d]);
            }
            CHECK_ROW(&r[i], nw_row_open(&r[i], &v, counted) == (open && !(counted && r[i].run == NW_RUN_FIXED)));
            bool page = i == NW_ROW_WINDOW || i == NW_ROW_RESOLUTION || i == NW_ROW_VSYNC ||
                        i == NW_ROW_GRAPHICS_CARD || i == NW_ROW_DISCORD || i == NW_ROW_UPDATES;
            v.f.in_page = true;
            CHECK_ROW(&r[i], nw_row_open(&r[i], &v, false) == (open && !page));
            v.f.in_page = false;
        }
    }
}

static void shown_rows(void)
{
    static const int play[] = { NW_ROW_DISCORD, NW_ROW_UPDATES };
    static const int nuworld[] = { NW_ROW_WARP_ROOM, NW_ROW_BOSS_PICS, NW_ROW_LEVEL_PREVIEWS, NW_ROW_LASER_GATES,
        NW_ROW_HITBOXES };
    static const int always[] = { NW_ROW_WINDOW, NW_ROW_MUSIC, NW_ROW_AIR_INDICATOR, NW_ROW_HARDWARE_SPEED };
    for (int k = 0; k < 4; k++) {
        bool p = k & 1, n = k & 2;
        for (size_t i = 0; i < SDL_arraysize(play); i++) {
            CHECK_ROW(nw_row(play[i]), nw_row_shown(nw_row(play[i]), p, n) == p);
        }
        for (size_t i = 0; i < SDL_arraysize(nuworld); i++) {
            CHECK_ROW(nw_row(nuworld[i]), nw_row_shown(nw_row(nuworld[i]), p, n) == n);
        }
        for (size_t i = 0; i < SDL_arraysize(always); i++) {
            CHECK_ROW(nw_row(always[i]), nw_row_shown(nw_row(always[i]), p, n));
        }
    }
}

int main(int argc, char *argv[])
{
    if (argc != 2) {
        fprintf(stderr, "usage: test_menurows <scratch dir>\n");
        return 2;
    }
    if (!nw_paths_remove_tree(argv[1]) || !SDL_CreateDirectory(argv[1])) {
        fprintf(stderr, "%s: %s\n", argv[1], SDL_GetError());
        return 1;
    }
    SDL_snprintf(root, sizeof(root), "%s/", argv[1]);
    table();
    switches();
    values();
    own_values(true);
    names();
    no_facts();
    save_rows();
    steps();
    steps_from_own_values();
    profile();
    marks();
    texts();
    value_texts();
    open_rows();
    shown_rows();
    if (failures) {
        fprintf(stderr, "menurows: %d checks failed\n", failures);
        return 1;
    }
    printf("menurows: all checks passed\n");
    return 0;
}
