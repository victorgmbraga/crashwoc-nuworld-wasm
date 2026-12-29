#include "frontend/rowpanel.h"

#include <SDL3/SDL.h>

#include "frontend/debug.h"
#include "platform/launcher.h"
#include "port/options.h"

static struct {
    NwSettings *settings;
    bool play, nuworld;
} nw_rowpanel;

void nw_rowpanel_start(NwSettings *s, bool play, bool nuworld)
{
    nw_rowpanel.settings = s;
    nw_rowpanel.play = play;
    nw_rowpanel.nuworld = nuworld;
}

static bool nw_rowpanel_on(const NwRow *r, const char *panel)
{
    return r->panel && SDL_strcmp(r->panel, panel) == 0 && nw_row_shown(r, nw_rowpanel.play, nw_rowpanel.nuworld) &&
           !(r->id == NW_ROW_UPDATES && nw_launcher_on());
}

void nw_rowpanel_menu(const char *menu)
{
    int count;
    const NwRow *r = nw_rows(&count);
    for (int i = 0; i < count; i++, r++) {
        if (!nw_rowpanel_on(r, menu)) {
            continue;
        }
        if (r->kind == NW_KIND_SECTION) {
            nw_debug_section(menu, r->name);
        } else if (r->kind == NW_KIND_TOGGLE) {
            nw_debug_toggle(menu, r->name, (bool *)((char *)nw_rowpanel.settings + r->field));
        }
    }
}

static void nw_rowpanel_save(NwMenuView *v)
{
    v->save = (NwSaveOptions){ .music = nw_options_volume(true), .sfx = nw_options_volume(false) };
}

static void nw_rowpanel_set(const NwRow *r, NwMenuView *v, int value)
{
    if (r->home == NW_HOME_SAVE) {
        nw_options_set_volume(r->id == NW_ROW_MUSIC, value);
        nw_rowpanel_save(v);
    } else if (nw_row_set(r, v, nw_rowpanel.settings, value)) {
        v->s = *nw_rowpanel.settings;
    }
}

static bool nw_rowpanel_combo(const NwRow *r, const NwMenuView *v, int *value)
{
    char names[NW_MENU_CHOICES + 1][24];
    const char *items[NW_MENU_CHOICES + 1];
    int count = SDL_min(nw_row_count(r, v), NW_MENU_CHOICES), current = *value;
    for (int i = 0; i < count; i++) {
        items[i] = nw_row_name(r, v, i, names[i], sizeof(names[i]));
    }
    if (current < 0) {
        items[count] = nw_row_name(r, v, -1, names[count], sizeof(names[count]));
        current = count++;
    }
    *value = current;
    return nw_debug_combo(r->name, value, items, count) && *value != current;
}

static void nw_rowpanel_row(const NwRow *r, NwMenuView *v)
{
    int value = nw_row_get(r, v);
    bool on = value != 0, changed;
    if (r->choice) {
        changed = nw_rowpanel_combo(r, v, &value);
    } else if (r->kind == NW_KIND_TOGGLE) {
        changed = nw_debug_checkbox(r->name, &on);
        value = on;
    } else {
        changed = nw_debug_slider_int(r->name, &value, r->min, r->max);
    }
    if (changed) {
        nw_rowpanel_set(r, v, value);
    }
    if (r->hint) {
        nw_debug_tooltip(r->hint);
    }
}

void nw_rowpanel_draw(const char *panel, const NwMenuFacts *facts, NwRowNoteFn note)
{
    int count;
    const NwRow *r = nw_rows(&count);
    NwMenuView v = { .s = *nw_rowpanel.settings };
    if (facts) {
        v.f = *facts;
    }
    nw_rowpanel_save(&v);
    for (int i = 0; i < count; i++, r++) {
        if (!nw_rowpanel_on(r, panel)) {
            continue;
        }
        if (r->kind == NW_KIND_SECTION) {
            nw_debug_heading(r->name);
        } else if (nw_row_open(r, &v, false)) {
            nw_rowpanel_row(r, &v);
        }
        if (note) {
            note(r, &v);
        }
    }
}
