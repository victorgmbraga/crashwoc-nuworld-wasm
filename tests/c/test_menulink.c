#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "frontend/menulink.h"
#include "frontend/video.h"
#include "menus/link.h"
#include "platform/input.h"

#define TOGETHER 300000

static int failures;

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); \
            failures++; \
        } \
    } while (0)

static NwMenuFacts facts;
static NwWindowMode sizes_of;
static int sizes_read;

const NwMenuFacts *nw_video_facts(NwWindowMode mode, bool sizes)
{
    if (sizes) {
        sizes_of = mode;
        sizes_read++;
    }
    return &facts;
}

static struct {
    NwInputListen what;
    int asked, heard;
    bool pad;
    NwPromptStyle style;
} input = { .heard = -1 };

void nw_input_listen(NwInputOwner who, NwInputListen what)
{
    CHECK(who == NW_INPUT_OWNER_MENU);
    input.what = what;
    input.heard = -1;
    input.asked += what != NW_INPUT_LISTEN_OFF;
}

int nw_input_heard(NwInputOwner who)
{
    CHECK(who == NW_INPUT_OWNER_MENU);
    const int heard = input.heard;
    input.heard = -1;
    return heard;
}

bool nw_input_has_pad(void)
{
    return input.pad;
}

NwPromptStyle nw_input_pad_style(void)
{
    return input.style;
}

static void press(int source)
{
    input.what = NW_INPUT_LISTEN_OFF;
    input.heard = source;
}

static int value_of(int row)
{
    NwMenuView v;
    memset(&v, 0, sizeof(v));
    nw_link_view(&v);
    return nw_row_get(nw_row(row), &v);
}

static void before_the_first(void)
{
    static const char zero[sizeof(NwMenuView)];
    NwMenuView v;
    NwLinkChange c;
    memset(&v, 0, sizeof(v));
    nw_link_view(&v);
    CHECK(memcmp(&v, zero, sizeof(v)) == 0 && !nw_link_take(&c) && !nw_link_open());
    CHECK(nw_link_ask(NW_ROW_MASTER, 40) && value_of(NW_ROW_MASTER) == 40);
    CHECK(nw_link_take(&c) && c.row == NW_ROW_MASTER && c.value == 40 && !nw_link_take(&c));
}

static void order(void)
{
    NwSettings s;
    NwLinkChange c;
    nw_settings_defaults(&s);
    nw_link_publish(&s, &facts);
    CHECK(value_of(NW_ROW_MASTER) == s.master_volume && value_of(NW_ROW_VOICE) == s.voice_volume);
    CHECK(nw_link_ask(NW_ROW_MASTER, 10) && nw_link_ask(NW_ROW_VOICE, 20) && nw_link_ask(NW_ROW_MASTER, 30));
    CHECK(value_of(NW_ROW_MASTER) == 30 && value_of(NW_ROW_VOICE) == 20);
    nw_link_publish(&s, &facts);
    CHECK(value_of(NW_ROW_MASTER) == 30 && value_of(NW_ROW_VOICE) == 20);
    CHECK(nw_link_take(&c) && c.row == NW_ROW_MASTER && c.value == 10);
    CHECK(nw_link_take(&c) && c.row == NW_ROW_VOICE && c.value == 20);
    s.voice_volume = 20;
    s.master_volume = 10;
    CHECK(value_of(NW_ROW_MASTER) == 30);
    nw_link_publish(&s, &facts);
    CHECK(value_of(NW_ROW_MASTER) == 30 && value_of(NW_ROW_VOICE) == 20);
    CHECK(nw_link_take(&c) && c.row == NW_ROW_MASTER && c.value == 30 && !nw_link_take(&c));
    s.master_volume = 30;
    nw_link_publish(&s, &facts);
    s.master_volume = 70;
    nw_link_publish(&s, &facts);
    CHECK(value_of(NW_ROW_MASTER) == 70);
}

static void full(void)
{
    NwSettings s;
    NwLinkChange c;
    nw_settings_defaults(&s);
    nw_link_publish(&s, &facts);
    for (int i = 0; i < NW_LINK_CHANGES; i++) {
        CHECK(nw_link_ask(NW_ROW_MASTER, i));
    }
    CHECK(!nw_link_ask(NW_ROW_MASTER, 99) && !nw_link_ask(NW_ROW_VOICE, 10));
    CHECK(value_of(NW_ROW_MASTER) == NW_LINK_CHANGES - 1 && value_of(NW_ROW_VOICE) == s.voice_volume);
    CHECK(nw_link_take(&c) && c.value == 0 && !nw_link_ask(NW_ROW_MASTER, 99));
    nw_link_publish(&s, &facts);
    CHECK(nw_link_ask(NW_ROW_MASTER, 99) && !nw_link_ask(NW_ROW_MASTER, 98));
    for (int i = 1; i <= NW_LINK_CHANGES; i++) {
        CHECK(nw_link_take(&c) && c.value == (i < NW_LINK_CHANGES ? i : 99));
    }
    CHECK(!nw_link_take(&c));
    nw_link_publish(&s, &facts);
}

typedef struct Taker {
    int last, taken, wrong;
    SDL_AtomicInt all;
} Taker;

static int SDLCALL take_all(void *user)
{
    Taker *t = user;
    NwSettings s;
    nw_settings_defaults(&s);
    for (bool more = true; more;) {
        NwLinkChange c;
        more = !SDL_GetAtomicInt(&t->all);
        while (nw_link_take(&c)) {
            t->wrong += c.row != NW_ROW_FRAME_RATE || c.value != (t->last + 1) % 4;
            t->last = c.value;
            t->taken++;
        }
        const NwMenuView v = { .s = s };
        nw_row_set(nw_row(NW_ROW_FRAME_RATE), &v, &s, SDL_max(t->last, 0));
        nw_link_publish(&s, &facts);
    }
    return 0;
}

static void two_threads(void)
{
    Taker t = { .last = -1 };
    int wrong = 0;
    SDL_Thread *thread = SDL_CreateThread(take_all, "taker", &t);
    CHECK(thread != NULL);
    for (int i = 0; thread && i < TOGETHER; i++) {
        while (!nw_link_ask(NW_ROW_FRAME_RATE, i % 4)) {
            SDL_CPUPauseInstruction();
        }
        wrong += value_of(NW_ROW_FRAME_RATE) != i % 4;
    }
    SDL_SetAtomicInt(&t.all, 1);
    SDL_WaitThread(thread, NULL);
    CHECK(t.taken == TOGETHER && t.wrong == 0 && wrong == 0);
}

static void set(NwSettings *s, int row, int value)
{
    NwMenuView v = { .s = *s, .f = facts };
    CHECK(nw_row_set(nw_row(row), &v, s, value));
}

static void frames(void)
{
    static NwSettings s;
    nw_settings_defaults(&s);
    set(&s, NW_ROW_WINDOW, NW_WINDOW_WINDOWED);
    sizes_read = 0;
    nw_menulink_start(&s, true);
    CHECK(sizes_read == 1 && sizes_of == NW_WINDOW_WINDOWED && value_of(NW_ROW_MASTER) == s.master_volume);
    nw_menulink_frame(1000);
    CHECK(sizes_read == 1);
    nw_link_set_open(true);
    CHECK(nw_link_ask(NW_ROW_MASTER, 30));
    nw_menulink_frame(1016);
    CHECK(s.master_volume == 30 && value_of(NW_ROW_MASTER) == 30 && sizes_read == 2);
    s.master_volume = 80;
    nw_menulink_frame(1032);
    CHECK(s.master_volume == 80 && value_of(NW_ROW_MASTER) == 80);
    nw_link_set_open(false);
    nw_menulink_frame(1048);
    CHECK(sizes_read == 3);

    NwMenuView v;
    nw_link_view(&v);
    CHECK(v.f.play && v.f.cards == facts.cards && v.f.resolutions == facts.resolutions);
    CHECK(SDL_setenv_unsafe("RECOMPLAUNCHER", "1", 1) == 0);
    nw_menulink_start(&s, false);
    nw_link_view(&v);
    CHECK(!v.f.play && v.f.launcher);
    CHECK(SDL_unsetenv_unsafe("RECOMPLAUNCHER") == 0);
}

static void held(void)
{
    static NwSettings s;
    int applied = 0;
    nw_settings_defaults(&s);
    set(&s, NW_ROW_WINDOW, NW_WINDOW_WINDOWED);
    set(&s, NW_ROW_RESOLUTION, 0);
    nw_menulink_start(&s, true);
    nw_link_set_open(true);
    NwSettings was = s;
    for (int i = 0; i < 90; i++) {
        const uint64_t ms = 5000 + (uint64_t)i * 16;
        if (i < 20) {
            CHECK(nw_link_ask(NW_ROW_RESOLUTION, 1 + i % facts.resolutions));
        }
        if (i == 25) {
            CHECK(nw_link_ask(NW_ROW_MASTER, 20));
        }
        nw_menulink_frame(ms);
        CHECK(value_of(NW_ROW_RESOLUTION) == 1 + SDL_min(i, 19) % facts.resolutions);
        CHECK(i != 25 || (s.master_volume == 20 && s.resolution.w == was.resolution.w));
        CHECK((s.resolution.w != was.resolution.w) == (i == 19 + 32));
        applied += s.resolution.w != was.resolution.w;
        was = s;
    }
    CHECK(applied == 1 && s.resolution.w == facts.resolution[19 % facts.resolutions].w);

    CHECK(nw_link_ask(NW_ROW_WINDOW, NW_WINDOW_BORDERLESS));
    nw_menulink_frame(9000);
    CHECK(s.window == NW_WINDOW_WINDOWED && value_of(NW_ROW_WINDOW) == NW_WINDOW_BORDERLESS);
    CHECK(sizes_of == NW_WINDOW_BORDERLESS);
    nw_menulink_frame(9499);
    CHECK(s.window == NW_WINDOW_WINDOWED);
    nw_menulink_frame(9500);
    CHECK(s.window == NW_WINDOW_BORDERLESS && value_of(NW_ROW_WINDOW) == NW_WINDOW_BORDERLESS);

    CHECK(nw_link_ask(NW_ROW_WINDOW, NW_WINDOW_WINDOWED));
    nw_menulink_frame(9600);
    CHECK(nw_link_ask(NW_ROW_RESOLUTION, 2) && nw_link_ask(NW_ROW_VOICE, 40));
    nw_menulink_finish();
    CHECK(s.window == NW_WINDOW_WINDOWED && s.resolution.w == facts.resolution[1].w && s.voice_volume == 40);
    nw_link_set_open(false);
}

static bool moves(const NwSettings *s, const NwMovement *m)
{
    return memcmp(&s->movement, m, sizeof(*m)) == 0;
}

static void custom(void)
{
    static NwSettings s;
    NwMenuView v;
    nw_settings_defaults(&s);
    set(&s, NW_ROW_PROFILE, NW_MOVEMENT_PROFILE_NHANCED);
    nw_menulink_start(&s, true);
    CHECK(nw_link_ask(NW_ROW_PROFILE, NW_MOVEMENT_PROFILE_CUSTOM) && value_of(NW_ROW_PROFILE) == 1);
    nw_menulink_frame(100);
    CHECK(value_of(NW_ROW_PROFILE) == NW_MOVEMENT_PROFILE_NHANCED);

    s.movement.monkey_bar_speed += 1;
    NwMovement mine = s.movement;
    nw_menulink_frame(116);
    nw_link_view(&v);
    CHECK(value_of(NW_ROW_PROFILE) == NW_MOVEMENT_PROFILE_CUSTOM && memcmp(&v.f.custom, &mine, sizeof(mine)) == 0);
    CHECK(nw_link_ask(NW_ROW_PROFILE, NW_MOVEMENT_PROFILE_RETAIL));
    nw_menulink_frame(132);
    CHECK(value_of(NW_ROW_PROFILE) == NW_MOVEMENT_PROFILE_RETAIL && !moves(&s, &mine));
    CHECK(nw_link_ask(NW_ROW_PROFILE, NW_MOVEMENT_PROFILE_NHANCED));
    nw_menulink_frame(148);
    CHECK(nw_link_ask(NW_ROW_PROFILE, NW_MOVEMENT_PROFILE_CUSTOM));
    nw_menulink_frame(164);
    CHECK(moves(&s, &mine) && value_of(NW_ROW_PROFILE) == NW_MOVEMENT_PROFILE_CUSTOM);

    s.movement.monkey_bar_speed += 1;
    mine = s.movement;
    CHECK(nw_link_ask(NW_ROW_PROFILE, NW_MOVEMENT_PROFILE_RETAIL));
    nw_menulink_frame(180);
    CHECK(!moves(&s, &mine) && nw_link_ask(NW_ROW_PROFILE, NW_MOVEMENT_PROFILE_CUSTOM));
    nw_menulink_frame(196);
    CHECK(moves(&s, &mine));
}

typedef struct Buttons {
    NwSettings s, was;
    uint64_t ms;
    int applied;
} Buttons;

static NwMenuView frame(Buttons *b)
{
    static NwMenuView v;
    nw_menulink_frame(b->ms += 16);
    b->applied += memcmp(&b->s, &b->was, sizeof(b->s)) != 0;
    b->was = b->s;
    nw_link_view(&v);
    return v;
}

static int bind(NwBindWhat what, bool keys, int target)
{
    return nw_bind_value((NwBind){ what, keys, target });
}

static int ask(NwBindWhat what, bool keys, int target)
{
    const int value = bind(what, keys, target);
    CHECK(nw_link_ask(NW_ROW_BUTTONS, value));
    return value;
}

static void buttons_start(Buttons *b)
{
    memset(b, 0, sizeof(*b));
    nw_settings_defaults(&b->s);
    b->was = b->s;
    b->ms = 20000;
    input.pad = true;
    input.style = NW_PROMPTS_NINTENDO;
    input.what = NW_INPUT_LISTEN_OFF;
    input.heard = -1;
    nw_menulink_start(&b->s, true);
    nw_link_set_open(true);
}

static void buttons_heard(void)
{
    static Buttons b;
    buttons_start(&b);
    NwMenuView v = frame(&b);
    CHECK(v.f.has_pad && v.f.pad_style == NW_PROMPTS_NINTENDO && !v.f.listening && !v.f.refused);
    for (int keys = 0; keys < 2; keys++) {
        const int circle = NW_CONTROL_CROSS + 1, source = keys ? SDL_SCANCODE_P : 1 + SDL_GAMEPAD_BUTTON_MISC1;
        const int value = ask(NW_BIND_LISTEN, keys, circle);
        b.applied = 0;
        v = frame(&b);
        CHECK(input.what == (keys ? NW_INPUT_LISTEN_KEYS : NW_INPUT_LISTEN_PAD) && v.f.listening == value);
        CHECK(frame(&b).f.listening == value && b.applied == 0);
        press(source);
        v = frame(&b);
        CHECK(!v.f.listening && !v.f.refused && b.applied == 1);
        CHECK((keys ? b.s.controls.keys : b.s.controls.pad)[circle][0] == source);
        CHECK(memcmp(&v.s.controls, &b.s.controls, sizeof(v.s.controls)) == 0);
        press(source + 1);
        frame(&b);
        CHECK(b.applied == 1);
        input.heard = -1;
    }
    NwSettings defaults;
    nw_settings_defaults(&defaults);
    b.s.controls.rumble = b.was.controls.rumble = 30;
    ask(NW_BIND_DEFAULTS, false, 0);
    frame(&b);
    CHECK(memcmp(b.s.controls.pad, defaults.controls.pad, sizeof(defaults.controls.pad)) == 0);
    CHECK(b.s.controls.keys[1][0] == SDL_SCANCODE_P && b.s.controls.rumble == 30);
    nw_link_set_open(false);
}

static void buttons_end(void)
{
    static Buttons b;
    for (int keys = 0; keys < 2; keys++) {
        buttons_start(&b);
        const int value = ask(NW_BIND_LISTEN, keys, 2);
        CHECK(frame(&b).f.listening == value);
        const uint64_t since = b.ms;
        while (b.ms + 16 < since + 5000) {
            CHECK(frame(&b).f.listening == value && input.what);
        }
        CHECK(!frame(&b).f.listening && !input.what && b.applied == 0);

        ask(NW_BIND_LISTEN, keys, 2);
        frame(&b);
        press(0);
        CHECK(!frame(&b).f.listening && b.applied == 0);

        ask(NW_BIND_LISTEN, keys, 2);
        frame(&b);
        nw_link_set_open(false);
        input.heard = 9;
        CHECK(!frame(&b).f.listening && !input.what && b.applied == 0);
        nw_link_set_open(true);
        CHECK(!frame(&b).f.listening && !input.what && b.applied == 0);

        ask(NW_BIND_LISTEN, keys, 2);
        frame(&b);
        nw_link_set_open(false);
        frame(&b);
        CHECK(!input.what);
        nw_link_set_open(true);
        CHECK(!frame(&b).f.listening);
    }
    input.pad = false;
    input.asked = 0;
    ask(NW_BIND_LISTEN, false, 2);
    NwMenuView v = frame(&b);
    CHECK(!v.f.listening && !v.f.has_pad && !input.asked);
    const int value = ask(NW_BIND_LISTEN, true, 2);
    CHECK(frame(&b).f.listening == value && input.asked == 1);
    nw_link_set_open(false);
    frame(&b);
}

static void buttons_refused(void)
{
    static Buttons b;
    buttons_start(&b);
    const int cross = b.s.controls.pad[NW_CONTROL_CROSS][0], circle = NW_CONTROL_CROSS + 1;
    ask(NW_BIND_LISTEN, false, circle);
    frame(&b);
    press(cross);
    CHECK(frame(&b).f.refused && b.applied == 0 && frame(&b).f.refused);
    ask(NW_BIND_LISTEN, false, circle);
    CHECK(frame(&b).f.refused);
    press(1 + SDL_GAMEPAD_BUTTON_MISC1);
    CHECK(!frame(&b).f.refused && b.applied == 1);
    ask(NW_BIND_CLEAR, false, NW_CONTROL_UP);
    CHECK(frame(&b).f.refused && b.applied == 1);
    ask(NW_BIND_CLEAR, false, circle);
    CHECK(!frame(&b).f.refused && b.applied == 2 && !b.s.controls.pad[circle][0]);
    ask(NW_BIND_CLEAR, true, NW_CONTROL_START);
    CHECK(frame(&b).f.refused);
    ask(NW_BIND_DEFAULTS, true, 0);
    CHECK(!frame(&b).f.refused);
    ask(NW_BIND_CLEAR, true, NW_CONTROL_START);
    CHECK(frame(&b).f.refused);
    CHECK(nw_link_ask(NW_ROW_MASTER, 30));
    CHECK(frame(&b).f.refused);
    nw_link_set_open(false);
    CHECK(!frame(&b).f.refused);
    nw_link_set_open(true);
    CHECK(!frame(&b).f.refused);
    nw_link_set_open(false);
}

static bool named(const NwMenuView *v)
{
    int bound = 0, right = 0;
    for (int i = 0; i < NW_CONTROL_TARGETS * NW_CONTROL_BINDS; i++) {
        const uint16_t key = v->s.controls.keys[i / NW_CONTROL_BINDS][i % NW_CONTROL_BINDS];
        const char *name = SDL_GetKeyName(SDL_GetKeyFromScancode((SDL_Scancode)key, SDL_KMOD_NONE, true));
        bound += key != 0;
        for (int j = 0; key && name[0] && j < (int)SDL_arraysize(v->f.key); j++) {
            if (v->f.key[j].source == key) {
                right += strcmp(v->f.key[j].name, name) == 0;
                break;
            }
        }
    }
    return bound > 0 && right == bound;
}

static void buttons_names(void)
{
    static Buttons b;
    static const NwKeyName none[NW_CONTROL_TARGETS * NW_CONTROL_BINDS];
    buttons_start(&b);
    nw_link_set_open(false);
    NwMenuView v = frame(&b);
    CHECK(memcmp(v.f.key, none, sizeof(none)) == 0 && !v.f.has_pad);
    nw_link_set_open(true);
    v = frame(&b);
    CHECK(named(&v));
    ask(NW_BIND_LISTEN, true, NW_CONTROL_CROSS);
    frame(&b);
    press(SDL_SCANCODE_KP_7);
    v = frame(&b);
    CHECK(v.s.controls.keys[NW_CONTROL_CROSS][0] == SDL_SCANCODE_KP_7 && named(&v));
    nw_controls_bind(b.s.controls.keys, NW_CONTROL_TARGETS, NW_CONTROL_CROSS, SDL_SCANCODE_M);
    v = frame(&b);
    CHECK(v.s.controls.keys[NW_CONTROL_CROSS][0] == SDL_SCANCODE_M && named(&v));
    ask(NW_BIND_CLEAR, true, NW_CONTROL_CROSS + 1);
    nw_link_view(&v);
    CHECK(!v.s.controls.keys[NW_CONTROL_CROSS + 1][0] && named(&v));
    ask(NW_BIND_CLEAR, true, NW_CONTROL_UP);
    ask(NW_BIND_LISTEN, true, NW_CONTROL_UP);
    nw_link_view(&v);
    CHECK(v.s.controls.keys[NW_CONTROL_UP][0] == SDL_SCANCODE_UP && !v.f.listening);
    frame(&b);
    nw_link_set_open(false);
    frame(&b);
}

static void buttons_full(void)
{
    static Buttons b;
    buttons_start(&b);
    for (int i = 0; i < NW_LINK_CHANGES - 1; i++) {
        CHECK(nw_link_ask(NW_ROW_MASTER, i));
    }
    const int value = ask(NW_BIND_LISTEN, true, 4);
    CHECK(!nw_link_ask(NW_ROW_BUTTONS, bind(NW_BIND_CLEAR, true, 5)));
    const NwMenuView v = frame(&b);
    CHECK(v.f.listening == value && v.s.controls.keys[5][0] && b.s.master_volume == NW_LINK_CHANGES - 2);
    nw_link_set_open(false);
    frame(&b);
}

static void values(void)
{
    static bool seen[2000];
    NwBind b;
    CHECK(!nw_bind_of(0, &b) && !nw_bind_of(-1, &b));
    for (int what = 0; what < NW_BIND_WHATS; what++) {
        for (int keys = 0; keys < 2; keys++) {
            for (int target = 0; target < NW_CONTROL_TARGETS; target++) {
                const int value = bind((NwBindWhat)what, keys, target);
                const bool fits = keys || target < NW_CONTROL_BUTTONS;
                CHECK(value > 0 && value < (int)SDL_arraysize(seen) && !seen[value]);
                CHECK(nw_bind_of(value, &b) == fits);
                CHECK((int)b.what == what && b.keys == (keys != 0) && b.target == target);
                seen[value] = true;
            }
        }
    }
}

int main(void)
{
    facts.resolutions = 12;
    for (int i = 0; i < facts.resolutions; i++) {
        facts.resolution[i] = (NwResolution){ 2560 - 80 * i, 1440 - 40 * i };
    }
    before_the_first();
    order();
    full();
    two_threads();
    frames();
    held();
    custom();
    values();
    buttons_heard();
    buttons_end();
    buttons_refused();
    buttons_names();
    buttons_full();
    if (failures) {
        fprintf(stderr, "menulink: %d checks failed\n", failures);
        return 1;
    }
    printf("menulink: all checks passed\n");
    return 0;
}
