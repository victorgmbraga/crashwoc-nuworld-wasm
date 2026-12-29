#include "frontend/menulink.h"

#include <SDL3/SDL.h>

#include "frontend/video.h"
#include "menus/link.h"
#include "platform/input.h"
#include "platform/launcher.h"

#define NW_MENULINK_SETTLE_MS 500
#define NW_MENULINK_LISTEN_MS 5000

static struct {
    NwSettings *settings, held;
    bool play, waits[NW_ROW_COUNT];
    uint64_t since[NW_ROW_COUNT];
    int listening;
    bool refused;
    uint64_t listens;
    NwMenuView view;
} nw_menulink;

static void nw_menulink_copy(const NwRow *r, NwSettings *to, const NwSettings *from)
{
    SDL_memcpy((char *)to + r->field, (const char *)from + r->field, r->size);
}

static void nw_menulink_names(NwKeyName *name, const NwControls *c)
{
    for (int i = 0; i < NW_CONTROL_TARGETS * NW_CONTROL_BINDS; i++) {
        const uint16_t key = c->keys[i / NW_CONTROL_BINDS][i % NW_CONTROL_BINDS];
        if (key) {
            name[i].source = key;
            SDL_strlcpy(name[i].name, SDL_GetKeyName(SDL_GetKeyFromScancode((SDL_Scancode)key, SDL_KMOD_NONE, true)),
                        sizeof(name[i].name));
        }
    }
}

static void nw_menulink_facts(bool sizes)
{
    NwMenuFacts *f = &nw_menulink.view.f;
    const NwMovement custom = f->custom;
    *f = *nw_video_facts(nw_menulink.view.s.window, sizes);
    f->play = nw_menulink.play;
    f->launcher = nw_launcher_on();
    f->custom = custom;
    if (nw_link_open()) {
        f->listening = nw_menulink.listening;
        f->refused = nw_menulink.refused;
        f->has_pad = nw_input_has_pad();
        f->pad_style = nw_input_pad_style();
        nw_menulink_names(f->key, &nw_menulink.view.s.controls);
    }
}

static void nw_menulink_keep_custom(void)
{
    if (nw_movement_profile(&nw_menulink.settings->movement) == NW_MOVEMENT_PROFILE_CUSTOM) {
        nw_menulink.view.f.custom = nw_menulink.settings->movement;
    }
}

static void nw_menulink_listen(int value, uint64_t ms)
{
    NwBind b;
    nw_menulink.listening = 0;
    if (nw_bind_of(value, &b) && (b.keys || nw_input_has_pad())) {
        nw_menulink.listening = value;
        nw_menulink.listens = ms;
    }
    nw_input_listen(NW_INPUT_OWNER_MENU, !nw_menulink.listening ? NW_INPUT_LISTEN_OFF
                                         : b.keys               ? NW_INPUT_LISTEN_KEYS
                                                                : NW_INPUT_LISTEN_PAD);
}

static void nw_menulink_hear(uint64_t ms)
{
    const bool open = nw_link_open();
    nw_menulink.refused &= open;
    if (!nw_menulink.listening) {
        return;
    }
    NwBind b;
    const int heard = nw_input_heard(NW_INPUT_OWNER_MENU);
    if (open && heard > 0 && nw_bind_of(nw_menulink.listening, &b)) {
        nw_menulink.refused = !nw_controls_change(&nw_menulink.settings->controls, b.keys, b.target, (uint16_t)heard);
    }
    if (!open || heard >= 0 || ms - nw_menulink.listens >= NW_MENULINK_LISTEN_MS) {
        nw_menulink_listen(0, ms);
    }
}

static void nw_menulink_take(uint64_t ms)
{
    NwMenuView *v = &nw_menulink.view;
    NwLinkChange c;
    while (nw_link_take(&c)) {
        const NwRow *r = nw_row(c.row);
        NwBind b;
        if (r->kind == NW_KIND_LINK && nw_bind_of(c.value, &b) && b.what == NW_BIND_LISTEN) {
            nw_menulink_listen(c.value, ms);
            continue;
        }
        const bool set = nw_row_set(r, v, &v->s, c.value);
        nw_menulink.refused = r->kind == NW_KIND_LINK ? !set : nw_menulink.refused;
        if (!set) {
            continue;
        }
        if (r->when == NW_WHEN_SETTLED) {
            nw_menulink_copy(r, &nw_menulink.held, &v->s);
            nw_menulink.waits[r->id] = true;
            nw_menulink.since[r->id] = ms;
        } else {
            nw_menulink_copy(r, nw_menulink.settings, &v->s);
        }
    }
}

static void nw_menulink_settle(uint64_t ms, bool now)
{
    for (int i = 0; i < NW_ROW_COUNT; i++) {
        if (nw_menulink.waits[i] && (now || ms - nw_menulink.since[i] >= NW_MENULINK_SETTLE_MS)) {
            nw_menulink.waits[i] = false;
            nw_menulink_copy(nw_row(i), nw_menulink.settings, &nw_menulink.held);
        }
    }
}

static void nw_menulink_look(void)
{
    nw_menulink.view.s = *nw_menulink.settings;
    for (int i = 0; i < NW_ROW_COUNT; i++) {
        if (nw_menulink.waits[i]) {
            nw_menulink_copy(nw_row(i), &nw_menulink.view.s, &nw_menulink.held);
        }
    }
    nw_menulink_keep_custom();
}

void nw_menulink_start(NwSettings *s, bool play)
{
    SDL_zero(nw_menulink);
    nw_menulink.settings = s;
    nw_menulink.play = play;
    nw_menulink_look();
    nw_menulink_facts(true);
    nw_link_publish(&nw_menulink.view.s, &nw_menulink.view.f);
}

void nw_menulink_frame(uint64_t ms)
{
    nw_menulink_hear(ms);
    nw_menulink_look();
    nw_menulink_take(ms);
    nw_menulink_settle(ms, false);
    nw_menulink_facts(nw_link_open());
    nw_link_publish(&nw_menulink.view.s, &nw_menulink.view.f);
}

void nw_menulink_finish(void)
{
    nw_menulink_look();
    nw_menulink_take(0);
    nw_menulink_settle(0, true);
}
