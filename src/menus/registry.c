#include "menus/registry.h"

#include <SDL3/SDL.h>

#define NW_ROW_HOLDS_FROM 7

static const NwChoice nw_row_offon[] = { { 0, "Off", NW_VALUE_OFF }, { 1, "On", NW_VALUE_ON } };
static const NwChoice nw_row_looks[] = { { 0, "Retail", NW_VALUE_RETAIL }, { 1, "Enhanced", NW_VALUE_ENHANCED } };
static const NwChoice nw_row_windows[] = { { NW_WINDOW_WINDOWED, "Windowed", NW_VALUE_WINDOWED },
                                           { NW_WINDOW_BORDERLESS, "Borderless", NW_VALUE_BORDERLESS },
                                           { NW_WINDOW_FULLSCREEN, "Fullscreen", NW_VALUE_FULLSCREEN } };
static const NwChoice nw_row_resolutions[] = { { 0, "auto", NW_VALUE_AUTO } };
static const NwChoice nw_row_vsyncs[] = { { NW_VSYNC_OFF, "Off", NW_VALUE_OFF },
                                          { NW_VSYNC_ON, "On", NW_VALUE_ON },
                                          { NW_VSYNC_ADAPTIVE, "Adaptive", NW_VALUE_ADAPTIVE } };
static const NwChoice nw_row_rates[] = { { 0, "Display refresh", NW_VALUE_REFRESH },
                                         { .value = 60, .name = "60" },
                                         { .value = 120, .name = "120" },
                                         { .value = 240, .name = "240" } };
static const NwChoice nw_row_aspects[] = { { 0, "auto", NW_VALUE_AUTO },
                                           { .value = 4.0f / 3.0f, .name = "4:3" },
                                           { .value = 16.0f / 9.0f, .name = "16:9" },
                                           { .value = 16.0f / 10.0f, .name = "16:10" },
                                           { .value = 21.0f / 9.0f, .name = "21:9" },
                                           { .value = 32.0f / 9.0f, .name = "32:9" } };
static const NwChoice nw_row_huds[] = { { 0, "at the edges", NW_VALUE_EDGES },
                                        { 16.0f / 9.0f, "inside 16:9", NW_VALUE_INSIDE_WIDE },
                                        { 4.0f / 3.0f, "inside 4:3", NW_VALUE_INSIDE_OLD } };
static const NwChoice nw_row_cards[] = { { 0, "Auto", NW_VALUE_AUTO } };
static const NwChoice nw_row_scales[] = { { 0, "auto", NW_VALUE_AUTO },
                                          { .value = 1, .name = "1x (PS2)" },
                                          { .value = 2, .name = "2x" },
                                          { .value = 3, .name = "3x" },
                                          { .value = 4, .name = "4x" },
                                          { .value = 5, .name = "5x" },
                                          { .value = 6, .name = "6x" },
                                          { .value = 7, .name = "7x" },
                                          { .value = 8, .name = "8x" } };
static const NwChoice nw_row_samples[] = { { 0, "Off", NW_VALUE_OFF },
                                           { .value = 2, .name = "2x" },
                                           { .value = 4, .name = "4x" },
                                           { .value = 8, .name = "8x" } };
static const NwChoice nw_row_filters[] = { { NW_FILTER_RETAIL, "Retail", NW_VALUE_RETAIL },
                                           { .value = NW_FILTER_NEAREST, .name = "Nearest" },
                                           { NW_FILTER_BILINEAR, "Bilinear", NW_VALUE_BILINEAR } };
static const NwChoice nw_row_prompts[] = { { NW_PROMPTS_AUTO, "Auto", NW_VALUE_AUTO },
                                           { .value = NW_PROMPTS_XBOX, .name = "Xbox" },
                                           { .value = NW_PROMPTS_PLAYSTATION, .name = "PlayStation" },
                                           { .value = NW_PROMPTS_NINTENDO, .name = "Nintendo" },
                                           { .value = NW_PROMPTS_DECK, .name = "Steam Deck" },
                                           { NW_PROMPTS_KEYBOARD, "Keyboard", NW_VALUE_KEYBOARD } };
static const NwChoice nw_row_touch_moves[] = { { 0, "Stick", NW_VALUE_STICK }, { 1, "D-pad", NW_VALUE_D_PAD } };
static const NwChoice nw_row_touch_shoulders[] = { { 0, "Hold", NW_VALUE_HOLD }, { 1, "Toggle", NW_VALUE_TOGGLE } };
static const NwChoice nw_row_profiles[] = { { NW_MOVEMENT_PROFILE_RETAIL, "Retail", NW_VALUE_RETAIL },
                                            { .value = NW_MOVEMENT_PROFILE_NHANCED, .name = "N. Hanced" },
                                            { NW_MOVEMENT_PROFILE_CUSTOM, "Custom", NW_VALUE_CUSTOM } };
static const NwChoice nw_row_languages[] = { { .value = 0, .name = "English" }, { .value = 1, .name = "French" },
                                             { .value = 2, .name = "German" },  { .value = 3, .name = "Italian" },
                                             { .value = 4, .name = "Spanish" }, { .value = 5, .name = "Dutch" } };

_Static_assert(SDL_arraysize(nw_row_windows) == NW_WINDOW_MODES, "a name per window mode");
_Static_assert(SDL_arraysize(nw_row_vsyncs) == NW_VSYNC_MODES, "a name per vsync mode");
_Static_assert(SDL_arraysize(nw_row_scales) == NW_BACKEND_SCALE_MAX + 1, "a name per scale");
_Static_assert(SDL_arraysize(nw_row_filters) == NW_FILTERS, "a name per filter");
_Static_assert(SDL_arraysize(nw_row_prompts) == NW_PROMPT_STYLES, "a name per prompt style");

#define NW_ROW_IN_SETTINGS NwSettings
#define NW_ROW_IN_SAVE NwSaveOptions
#define NW_ROW_FIELD(in, f) \
    .field = offsetof(in, f), .size = sizeof(((in *)0)->f), \
    .type = _Generic(((in *)0)->f, \
        bool: NW_TYPE_BOOL, \
        int: NW_TYPE_INT, \
        unsigned: NW_TYPE_INT, \
        float: NW_TYPE_FLOAT, \
        char *: NW_TYPE_TEXT, \
        NwMovement: NW_TYPE_MOVEMENT, \
        NwControls: NW_TYPE_CONTROLS, \
        NwResolution: NW_TYPE_SIZE)
#define NW_CHOICES(list) .choice = list, .choices = SDL_arraysize(list)
#define NW_ROW_SECTION(id_, tab_, panel_, name_, ...) \
    [NW_ROW_##id_] = { .id = NW_ROW_##id_, .tab = NW_TAB_##tab_, .panel = panel_, .name = name_, __VA_ARGS__ },
#define NW_ROW_SETTING(id_, tab_, kind_, home_, when_, run_, panel_, name_, field_, ...) \
    [NW_ROW_##id_] = { .id = NW_ROW_##id_, .tab = NW_TAB_##tab_, .kind = NW_KIND_##kind_, .home = NW_HOME_##home_, \
                       .when = NW_WHEN_##when_, .run = NW_RUN_##run_, .panel = panel_, .name = name_, \
                       NW_ROW_FIELD(NW_ROW_IN_##home_, field_), __VA_ARGS__ },

static const NwRow nw_row_table[NW_ROW_COUNT] = { NW_ROWS(NW_ROW_SECTION, NW_ROW_SETTING) };

const NwRow *nw_rows(int *count)
{
    *count = NW_ROW_COUNT;
    return nw_row_table;
}

const NwRow *nw_row(int id)
{
    return id >= 0 && id < NW_ROW_COUNT ? &nw_row_table[id] : NULL;
}

bool nw_row_shown(const NwRow *r, bool play, bool nuworld)
{
    return r->shown == NW_MENU_PLAY ? play : r->shown != NW_MENU_NUWORLD || nuworld;
}

bool nw_row_open(const NwRow *r, const NwMenuView *v, bool counted)
{
    if (counted && r->run == NW_RUN_FIXED) {
        return false;
    }
    if (v->f.in_page &&
        (r->id == NW_ROW_WINDOW || r->id == NW_ROW_RESOLUTION || r->id == NW_ROW_VSYNC ||
         r->id == NW_ROW_GRAPHICS_CARD || r->id == NW_ROW_DISCORD || r->id == NW_ROW_UPDATES)) {
        return false;
    }
    if (v->f.android && (r->id == NW_ROW_WINDOW || r->id == NW_ROW_RESOLUTION || r->id == NW_ROW_VSYNC ||
                         r->id == NW_ROW_GRAPHICS_CARD || r->id == NW_ROW_DISCORD)) {
        return false;
    }
    switch (r->id) {
    case NW_ROW_RESOLUTION: return v->s.window != NW_WINDOW_BORDERLESS;
    case NW_ROW_GRAPHICS_CARD: return v->f.can_pick_card;
    case NW_ROW_UPDATES: return v->f.play && !v->f.launcher;
    case NW_ROW_LANGUAGE: return v->save.can_language;
    case NW_ROW_AUTOSAVE: return v->save.can_autosave;
    case NW_ROW_TOUCH_SIZE:
    case NW_ROW_TOUCH_OPACITY:
    case NW_ROW_TOUCH_MOVEMENT:
    case NW_ROW_TOUCH_SHOULDERS: return v->f.android;
    default: return r->shown != NW_MENU_PLAY || v->f.play;
    }
}

bool nw_row_waits(const NwRow *r, const NwMenuView *v)
{
    return r->when == NW_WHEN_NEXT_START && SDL_strcmp((const char *)&v->s + r->field, v->f.card_used) != 0;
}

int nw_row_count(const NwRow *r, const NwMenuView *v)
{
    int more = r->id == NW_ROW_RESOLUTION ? v->f.resolutions : r->id == NW_ROW_GRAPHICS_CARD ? v->f.cards : 0;
    return r->kind == NW_KIND_TOGGLE ? 2 : r->choices + more;
}

static const void *nw_row_field(const NwRow *r, const NwMenuView *v)
{
    return (r->home == NW_HOME_SAVE ? (const char *)&v->save : (const char *)&v->s) + r->field;
}

static NwResolution nw_row_resolution(const NwRow *r, const NwMenuView *v, int index)
{
    return index < r->choices ? (NwResolution){ 0, 0 } : v->f.resolution[index - r->choices];
}

static const char *nw_row_text(const NwRow *r, const NwMenuView *v, int index)
{
    return index < r->choices ? "auto" : v->f.card[index - r->choices];
}

static float nw_row_number(const NwRow *r, const void *field)
{
    return r->type == NW_TYPE_BOOL       ? *(const bool *)field
           : r->type == NW_TYPE_FLOAT    ? *(const float *)field
           : r->type == NW_TYPE_MOVEMENT ? (float)nw_movement_profile(field)
                                         : (float)*(const int *)field;
}

static bool nw_row_is(const NwRow *r, const NwMenuView *v, const void *field, int index)
{
    if (r->type == NW_TYPE_SIZE) {
        NwResolution a = *(const NwResolution *)field, b = nw_row_resolution(r, v, index);
        return a.w == b.w && a.h == b.h;
    }
    if (r->type == NW_TYPE_TEXT) {
        return SDL_strcmp(field, nw_row_text(r, v, index)) == 0;
    }
    return SDL_fabsf(nw_row_number(r, field) - r->choice[index].value) < 0.001f;
}

int nw_row_get(const NwRow *r, const NwMenuView *v)
{
    const void *field = nw_row_field(r, v);
    if (r->kind == NW_KIND_LINK) {
        return 0;
    }
    if (r->kind == NW_KIND_TOGGLE) {
        return *(const bool *)field;
    }
    if (r->kind == NW_KIND_SLIDER) {
        return *(const int *)field;
    }
    for (int i = 0, n = nw_row_count(r, v); i < n; i++) {
        if (nw_row_is(r, v, field, i)) {
            return i;
        }
    }
    return -1;
}

static bool nw_row_can(const NwRow *r, const NwMenuView *v, int index)
{
    return r->id != NW_ROW_PROFILE || index != NW_MOVEMENT_PROFILE_CUSTOM ||
           nw_movement_profile(&v->f.custom) == NW_MOVEMENT_PROFILE_CUSTOM;
}

static int nw_row_nearest(const NwRow *r, float value, int by)
{
    int best = -1;
    for (int i = 0; i < r->choices; i++) {
        float d = (r->choice[i].value - value) * (float)by;
        if (d > 0.0f && (best < 0 || d < (r->choice[best].value - value) * (float)by)) {
            best = i;
        }
    }
    return best;
}

int nw_row_step(const NwRow *r, const NwMenuView *v, int by, bool again)
{
    const int now = nw_row_get(r, v);
    if (r->kind == NW_KIND_LINK) {
        return now;
    }
    if (r->kind == NW_KIND_SLIDER) {
        int steps = by > 0 ? now / r->step + 1 : (now + r->step - 1) / r->step - 1;
        return SDL_clamp(steps * r->step, r->min, r->max);
    }
    const int count = nw_row_count(r, v);
    if (again && count < NW_ROW_HOLDS_FROM) {
        return now;
    }
    if (now < 0 && (r->type == NW_TYPE_INT || r->type == NW_TYPE_FLOAT)) {
        int near = nw_row_nearest(r, nw_row_number(r, nw_row_field(r, v)), by);
        if (near >= 0) {
            return near;
        }
    }
    int next = now < 0 && by < 0 ? count : now;
    do {
        next += by;
        if (next < 0 || next >= count) {
            if (again) {
                return now;
            }
            next = by > 0 ? 0 : count - 1;
        }
    } while (next != now && !nw_row_can(r, v, next));
    return next;
}

static void nw_row_set_movement(const NwMenuView *v, NwMovement *m, int value)
{
    *m = value == NW_MOVEMENT_PROFILE_CUSTOM   ? v->f.custom
         : value == NW_MOVEMENT_PROFILE_RETAIL ? (NwMovement)NW_MOVEMENT_RETAIL
                                               : (NwMovement)NW_MOVEMENT_NHANCED;
}

int nw_bind_value(NwBind b)
{
    return 1 + (int)b.what + NW_BIND_WHATS * (b.keys + 2 * b.target);
}

bool nw_bind_of(int value, NwBind *b)
{
    const int rest = (value - 1) / NW_BIND_WHATS;
    *b = (NwBind){ (NwBindWhat)((value - 1) % NW_BIND_WHATS), rest % 2 != 0, rest / 2 };
    return value > 0 && b->target < (b->keys ? NW_CONTROL_TARGETS : NW_CONTROL_BUTTONS);
}

static bool nw_row_set_controls(NwControls *c, int value)
{
    NwBind b;
    if (!nw_bind_of(value, &b) || b.what == NW_BIND_LISTEN) {
        return false;
    }
    if (b.what == NW_BIND_CLEAR) {
        return nw_controls_change(c, b.keys, b.target, 0);
    }
    nw_controls_reset(c, b.keys);
    return true;
}

bool nw_row_set(const NwRow *r, const NwMenuView *v, NwSettings *s, int value)
{
    void *field = (char *)s + r->field;
    if (r->home != NW_HOME_SETTINGS) {
        return false;
    }
    if (r->kind == NW_KIND_SLIDER) {
        *(int *)field = SDL_clamp(value, r->min, r->max);
        return true;
    }
    if (r->kind == NW_KIND_LINK) {
        return nw_row_set_controls(field, value);
    }
    if (value < 0 || value >= nw_row_count(r, v) || !nw_row_can(r, v, value)) {
        return false;
    }
    if (r->type == NW_TYPE_MOVEMENT) {
        nw_row_set_movement(v, field, value);
    } else if (r->kind == NW_KIND_TOGGLE) {
        *(bool *)field = value != 0;
    } else if (r->type == NW_TYPE_SIZE) {
        *(NwResolution *)field = nw_row_resolution(r, v, value);
    } else if (r->type == NW_TYPE_TEXT) {
        SDL_memset(field, 0, r->size);
        SDL_strlcpy(field, nw_row_text(r, v, value), r->size);
    } else if (r->type == NW_TYPE_BOOL) {
        *(bool *)field = r->choice[value].value != 0.0f;
    } else if (r->type == NW_TYPE_FLOAT) {
        *(float *)field = r->choice[value].value;
    } else {
        *(int *)field = (int)r->choice[value].value;
    }
    return true;
}

const char *nw_row_name(const NwRow *r, const NwMenuView *v, int index, char *buf, size_t size)
{
    const void *field = nw_row_field(r, v);
    if (index >= nw_row_count(r, v)) {
        return "";
    }
    if (index >= 0 && r->kind == NW_KIND_TOGGLE) {
        return (r->choice ? r->choice : nw_row_offon)[index].name;
    }
    if (index >= 0 && index < r->choices) {
        return r->choice[index].name;
    }
    if (r->type == NW_TYPE_TEXT) {
        return index < 0 ? field : nw_row_text(r, v, index);
    }
    if (r->type == NW_TYPE_SIZE) {
        NwResolution res = index < 0 ? *(const NwResolution *)field : nw_row_resolution(r, v, index);
        SDL_snprintf(buf, size, "%dx%d", res.w, res.h);
        return buf;
    }
    if (r->type == NW_TYPE_FLOAT) {
        SDL_snprintf(buf, size, "%.4g", *(const float *)field);
        return buf;
    }
    if (r->type == NW_TYPE_INT) {
        SDL_snprintf(buf, size, "%d", *(const int *)field);
        return buf;
    }
    return "";
}
