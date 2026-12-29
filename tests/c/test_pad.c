#include <stdio.h>

#include <SDL3/SDL.h>

#include "frontend/menulink.h"
#include "frontend/video.h"
#include "game/gametypes.h"
#include "menus/link.h"
#include "menus/list.h"
#include "menus/menu.h"
#include "nups2/ps2ctl.h"
#include "platform/input.h"
#include "platform/touch.h"
#include "port/nameentry.h"
#include "port/padscript.h"
#include "web/web.h"

static int failures;

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++; \
        } \
    } while (0)

static const NwPadInput idle = { 0, 0x80, 0x80, 0x80, 0x80, 0, 0 };

/* NuPs2ReadPad steps its setup once per call; a DualShock 2 is ready well within 16. */
static void read_until_valid(struct nupad_s *pad)
{
    for (int i = 0; i < 16 && !pad->valid; i++) {
        NuPs2ReadPad(pad);
    }
}

static struct nupad_s *first;

static void test_shim(void)
{
    nw_pad_set(&idle);
    struct nupad_s *pad = first = NuPs2OpenPad(0, 0);
    CHECK(pad != NULL);
    if (!pad) {
        return;
    }
    read_until_valid(pad);
    CHECK(pad->valid && pad->analogue_sticks && pad->analogue_buttons);
    CHECK(pad->rdata.read_id == 0x79);
    CHECK(pad->paddata == 0 && pad->ldx == 0 && pad->ldy == 0);

    NwPadInput in = { NW_PAD_CROSS | NW_PAD_L2, 0xFF, 0x00, 0x80, 0x80, 0xFF, 0 };
    nw_pad_set(&in);
    NuPs2ReadPad(pad);
    CHECK(pad->paddata == (NW_PAD_CROSS | NW_PAD_L2));
    CHECK(pad->paddata_db == (NW_PAD_CROSS | NW_PAD_L2));
    CHECK(pad->rdata.l_alg_x == 0xFF && pad->rdata.l_alg_y == 0x00);
    CHECK(pad->ldx == 0x7F && pad->ldy == 0x80);
    CHECK(pad->rdata.r_algpad_d == 0xFF && pad->rdata.r_algpad_l == 0 && pad->rdata.l2_alg == 0xFF);
    NuPs2ReadPad(pad);
    CHECK(pad->paddata == (NW_PAD_CROSS | NW_PAD_L2) && pad->paddata_db == 0);
    nw_pad_set(&idle);
    NuPs2ReadPad(pad);
    CHECK(pad->valid && pad->paddata == 0 && pad->ldx == 0);
    uint8_t small, big;
    NuPs2PadSetMotors(pad, 3, 200);
    nw_pad_motors(&small, &big);
    CHECK(small == 1 && big == 200);

    struct nupad_s *second = NuPs2OpenPad(1, 0);
    CHECK(second != NULL);
    if (second) {
        read_until_valid(second);
        CHECK(!second->valid && second->paddata == 0);
        NuPs2PadSetMotors(second, 0, 0);
        nw_pad_motors(&small, &big);
        CHECK(small == 1 && big == 200);
    }
}

static Uint16 rumble_low, rumble_high;

static bool rumble(void *user, Uint16 low, Uint16 high)
{
    (void)user;
    rumble_low = low;
    rumble_high = high;
    return true;
}

static void test_gamepad(void)
{
    if (!SDL_Init(SDL_INIT_GAMEPAD)) {
        fprintf(stderr, "test_pad: SDL_Init: %s\n", SDL_GetError());
        failures++;
        return;
    }
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.name = "nuworld test pad";
    desc.Rumble = rumble;
    SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
    SDL_Gamepad *gamepad = id ? SDL_OpenGamepad(id) : NULL;
    CHECK(gamepad != NULL);
    if (!gamepad) {
        fprintf(stderr, "test_pad: virtual gamepad: %s\n", SDL_GetError());
        SDL_Quit();
        return;
    }
    SDL_Joystick *joystick = SDL_GetGamepadJoystick(gamepad);
    SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_SOUTH, true);
    SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_WEST, true);
    SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_START, true);
    SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_DPAD_LEFT, true);
    SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFTX, SDL_JOYSTICK_AXIS_MAX);
    SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFTY, SDL_JOYSTICK_AXIS_MIN);
    SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_RIGHTX, 0);
    SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_RIGHTY, 0);
    SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_JOYSTICK_AXIS_MIN);
    SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, SDL_JOYSTICK_AXIS_MAX);
    SDL_UpdateGamepads();

    NwControls c;
    nw_controls_defaults(&c);
    NwPadInput in;
    nw_input_gamepad(gamepad, &c, &in);
    CHECK(in.buttons == (NW_PAD_CROSS | NW_PAD_SQUARE | NW_PAD_START | NW_PAD_LEFT | NW_PAD_R2));
    CHECK(in.lx == 0xFF && in.ly == 0x00 && in.rx == 0x80 && in.ry == 0x80);
    CHECK(in.l2 == 0x00 && in.r2 == 0xFF);

    nw_controls_bind(c.pad, NW_CONTROL_BUTTONS, 0, NW_CONTROL_TRIGGER + SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
    nw_controls_bind(c.pad, NW_CONTROL_BUTTONS, 6, 1 + SDL_GAMEPAD_BUTTON_SOUTH);
    c.pad[2][1] = 1 + SDL_GAMEPAD_BUTTON_NORTH;
    CHECK(c.pad[7][0] == 0 && c.pad[0][1] == 0);
    nw_input_gamepad(gamepad, &c, &in);
    CHECK(in.buttons == (NW_PAD_CROSS | NW_PAD_L2 | NW_PAD_SQUARE | NW_PAD_START | NW_PAD_LEFT));
    CHECK(in.l2 == 0xFF && in.r2 == 0x00);
    SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_WEST, false);
    SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_NORTH, true);
    SDL_UpdateGamepads();
    nw_input_gamepad(gamepad, &c, &in);
    CHECK(in.buttons & NW_PAD_SQUARE);

    nw_controls_defaults(&c);
    SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFTX, 6000);
    SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFTY, 0);
    SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_RIGHTX, 0);
    SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_RIGHTY, SDL_JOYSTICK_AXIS_MAX);
    SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 0); /* half way */
    SDL_UpdateGamepads();
    nw_input_gamepad(gamepad, &c, &in);
    CHECK(in.lx == (6000 + 32768) >> 8 && in.ly == 0x80 && in.ry == 0xFF);
    CHECK(in.r2 >= 0x7F && in.r2 <= 0x80 && (in.buttons & NW_PAD_R2));
    c.left_deadzone = c.right_deadzone = 20;
    c.trigger_press = 60;
    nw_input_gamepad(gamepad, &c, &in);
    CHECK(in.lx == 0x80 && in.ly == 0x80 && in.rx == 0x80 && in.ry == 0xFF);
    CHECK(in.r2 >= 0x7F && in.r2 <= 0x80 && !(in.buttons & NW_PAD_R2));
    SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFTX, 16384);
    SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_RIGHTY, 0);
    SDL_UpdateGamepads();
    nw_input_gamepad(gamepad, &c, &in);
    CHECK(in.lx > 0xA0 && in.lx < 0xC0 && in.ry == 0x80); /* (0.5 - 0.2) / 0.8 of the reach */

    SDL_Event e = { .gdevice = { .type = SDL_EVENT_GAMEPAD_ADDED, .which = id } };
    nw_input_event(&e);
    CHECK(nw_input_pad_name() != NULL && SDL_strcmp(nw_input_pad_label(1 + SDL_GAMEPAD_BUTTON_SOUTH), "A") == 0);

    /* The motors test_shim left on (small, big 200). */
    nw_controls_defaults(&c);
    c.rumble = 50;
    nw_input_set_controls(&c);
    nw_input_poll(false, false);
    CHECK(rumble_low == 200 * 0x101 / 2 && rumble_high == 0xFFFF / 2);
    c.rumble = 0;
    nw_input_set_controls(&c);
    nw_input_poll(false, false);
    CHECK(rumble_low == 0 && rumble_high == 0);
    nw_input_shutdown();

    SDL_CloseGamepad(gamepad);
    SDL_DetachVirtualJoystick(id);
    SDL_Quit();
}

static void test_keyboard(void)
{
    static bool keys[SDL_SCANCODE_COUNT];
    NwControls c;
    nw_controls_defaults(&c);
    NwPadInput in = idle;
    keys[SDL_SCANCODE_SPACE] = true;
    nw_input_keyboard(keys, &c, &in);
    CHECK(in.buttons == NW_PAD_CROSS && in.lx == 0x80 && in.ly == 0x80);

    keys[SDL_SCANCODE_SPACE] = false;
    keys[SDL_SCANCODE_W] = keys[SDL_SCANCODE_D] = keys[SDL_SCANCODE_3] = true;
    in = idle;
    nw_input_keyboard(keys, &c, &in);
    CHECK(in.buttons == NW_PAD_R2 && in.r2 == 0xFF && in.l2 == 0);
    CHECK(in.lx == 0xFF && in.ly == 0x00);

    keys[SDL_SCANCODE_W] = keys[SDL_SCANCODE_D] = keys[SDL_SCANCODE_3] = false;
    keys[SDL_SCANCODE_A] = keys[SDL_SCANCODE_RETURN] = true;
    in = (NwPadInput){ NW_PAD_SQUARE, 0xC0, 0x40, 0x80, 0x80, 0, 0 };
    nw_input_keyboard(keys, &c, &in);
    CHECK(in.buttons == (NW_PAD_SQUARE | NW_PAD_START));
    CHECK(in.lx == 0x00 && in.ly == 0x40);

    keys[SDL_SCANCODE_D] = true;
    in = (NwPadInput){ 0, 0xC0, 0x40, 0x80, 0x80, 0, 0 };
    nw_input_keyboard(keys, &c, &in);
    CHECK(in.lx == 0xC0);

    SDL_zeroa(keys);
    nw_controls_bind(c.keys, NW_CONTROL_TARGETS, 3, SDL_SCANCODE_SPACE);
    nw_controls_bind(c.keys, NW_CONTROL_TARGETS, NW_CONTROL_STICKS + 7, SDL_SCANCODE_L);
    nw_controls_bind(c.keys, NW_CONTROL_TARGETS, 11, SDL_SCANCODE_P);
    CHECK(c.keys[0][0] == 0 && c.keys[3][0] == SDL_SCANCODE_SPACE && c.keys[3][1] == 0);
    keys[SDL_SCANCODE_SPACE] = keys[SDL_SCANCODE_L] = keys[SDL_SCANCODE_ESCAPE] = keys[SDL_SCANCODE_W] = true;
    in = idle;
    nw_input_keyboard(keys, &c, &in);
    CHECK(in.buttons == NW_PAD_TRIANGLE && in.rx == 0xFF && in.ry == 0x80 && in.ly == 0x00);
    keys[SDL_SCANCODE_P] = true;
    nw_input_keyboard(keys, &c, &in);
    CHECK(in.buttons == (NW_PAD_TRIANGLE | NW_PAD_START));
}

typedef struct Hands {
    SDL_JoystickID id;
    SDL_Joystick *joystick;
    bool *keys;
    NwControls c;
} Hands;

static Hands hands;

static bool plug(void)
{
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.name = "nuworld test pad";
    desc.Rumble = rumble;
    hands.id = SDL_AttachVirtualJoystick(&desc);
    SDL_Event e = { .gdevice = { .type = SDL_EVENT_GAMEPAD_ADDED, .which = hands.id } };
    nw_input_event(&e);
    hands.joystick = SDL_OpenJoystick(hands.id);
    CHECK(nw_input_has_pad() && hands.joystick);
    return hands.joystick != NULL;
}

static void unplug(void)
{
    SDL_Event e = { .gdevice = { .type = SDL_EVENT_GAMEPAD_REMOVED, .which = hands.id } };
    SDL_CloseJoystick(hands.joystick);
    SDL_DetachVirtualJoystick(hands.id);
    nw_input_event(&e);
}

static void apply(void)
{
    nw_input_set_controls(&hands.c);
}

static bool hands_on(void)
{
    if (!SDL_Init(SDL_INIT_GAMEPAD)) {
        fprintf(stderr, "test_pad: SDL_Init: %s\n", SDL_GetError());
        failures++;
        return false;
    }
    hands.keys = (bool *)(uintptr_t)SDL_GetKeyboardState(NULL);
    SDL_memset(hands.keys, 0, SDL_SCANCODE_COUNT);
    nw_controls_defaults(&hands.c);
    apply();
    return plug();
}

static void hands_off(void)
{
    SDL_memset(hands.keys, 0, SDL_SCANCODE_COUNT);
    unplug();
    nw_input_shutdown();
    SDL_Quit();
}

static void button(int b, bool down)
{
    SDL_SetJoystickVirtualButton(hands.joystick, b, down);
    SDL_UpdateGamepads();
    SDL_Event e = { .gbutton = { .type = down ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP,
                                 .which = hands.id, .button = (Uint8)b } };
    nw_input_event(&e);
}

static void pull(int axis, int percent)
{
    const int all = SDL_JOYSTICK_AXIS_MAX - SDL_JOYSTICK_AXIS_MIN;
    SDL_SetJoystickVirtualAxis(hands.joystick, axis, (Sint16)(SDL_JOYSTICK_AXIS_MIN + all * percent / 100));
    SDL_UpdateGamepads();
    SDL_Event e = { .gaxis = { .type = SDL_EVENT_GAMEPAD_AXIS_MOTION, .which = hands.id, .axis = (Uint8)axis,
                               .value = (Sint16)(SDL_JOYSTICK_AXIS_MAX * percent / 100) } };
    nw_input_event(&e);
}

static void trigger(int percent)
{
    pull(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, percent);
}

static void key(SDL_Scancode k, bool down)
{
    hands.keys[k] = down;
    SDL_Event e = { .key = { .type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP, .scancode = k, .down = down } };
    nw_input_event(&e);
}

static void press(bool keys, uint16_t source, bool down)
{
    if (keys) {
        key((SDL_Scancode)source, down);
    } else if (source >= NW_CONTROL_TRIGGER) {
        pull(source - NW_CONTROL_TRIGGER, down ? 100 : 0);
    } else {
        button(source - 1, down);
    }
}

static uint16_t poll(void)
{
    nw_input_poll(true, false);
    return nw_input_last().buttons;
}

static int heard(void)
{
    return nw_input_heard(NW_INPUT_OWNER_MENU);
}

static void listen(NwInputListen what)
{
    nw_input_listen(NW_INPUT_OWNER_MENU, what);
}

static void bind(bool keys, int target, int source)
{
    CHECK(nw_controls_change(&hands.c, keys, target, (uint16_t)source));
    apply();
}

static void test_tap(void)
{
    CHECK(SDL_Init(SDL_INIT_GAMEPAD));
    struct nupad_s *pad = first;
    nw_input_release();
    nw_input_poll(false, false);
    NuPs2ReadPad(pad);
    nw_input_tap(NW_PAD_START);
    nw_input_poll(false, false);
    nw_input_poll(false, false);
    CHECK(nw_input_last().buttons == NW_PAD_START);
    NuPs2ReadPad(pad);
    CHECK(pad->paddata_db == NW_PAD_START);
    nw_input_poll(false, false);
    CHECK(nw_input_last().buttons == 0);
    NuPs2ReadPad(pad);
    CHECK(pad->paddata == 0);
    nw_input_tap(NW_PAD_TRIANGLE);
    nw_input_poll(false, false);
    nw_input_release();
    CHECK(nw_input_last().buttons == 0);
    NuPs2ReadPad(pad);
    CHECK(pad->paddata == 0);
    nw_input_poll(false, false);
    CHECK(nw_input_last().buttons == 0);
    nw_input_tap(NW_PAD_TRIANGLE);
    nw_input_poll(false, false);
    SDL_Delay(550);
    nw_input_poll(false, false);
    CHECK(nw_input_last().buttons == 0);
    nw_input_shutdown();
    SDL_Quit();
}

static void test_released_pad(void)
{
    if (!hands_on()) {
        return;
    }
    button(SDL_GAMEPAD_BUTTON_SOUTH, true);
    nw_input_poll(false, false);
    CHECK(nw_input_last().buttons == NW_PAD_CROSS);
    nw_input_release();
    CHECK(nw_input_last().buttons == 0);
    button(SDL_GAMEPAD_BUTTON_SOUTH, false);
    nw_input_poll(false, false);
    CHECK(nw_input_last().buttons == 0);
    button(SDL_GAMEPAD_BUTTON_EAST, true);
    nw_input_poll(false, false);
    CHECK(nw_input_last().buttons == NW_PAD_CIRCLE);
    hands_off();
}

static void test_listen(void)
{
    if (!hands_on()) {
        return;
    }
    const int south = SDL_GAMEPAD_BUTTON_SOUTH, east = SDL_GAMEPAD_BUTTON_EAST;
    CHECK(heard() == -1 && poll() == 0);

    button(south, true);
    CHECK(poll() == NW_PAD_CROSS);
    listen(NW_INPUT_LISTEN_PAD);
    CHECK(poll() == 0);
    button(east, true);
    CHECK(poll() == 0 && heard() == 1 + east && heard() == -1);
    bind(false, NW_CONTROL_CROSS, 1 + east);
    CHECK(poll() == 0);
    button(east, false);
    bind(false, NW_CONTROL_UP, 1 + south);
    CHECK(poll() == 0 && poll() == 0);
    button(south, false);
    CHECK(poll() == 0);
    button(east, true);
    CHECK(poll() == NW_PAD_CROSS);
    button(east, false);
    CHECK(poll() == 0);
    nw_controls_defaults(&hands.c);
    apply();

    listen(NW_INPUT_LISTEN_PAD);
    button(SDL_GAMEPAD_BUTTON_WEST, true);
    CHECK(heard() == 1 + SDL_GAMEPAD_BUTTON_WEST && poll() == 0);
    button(south, true);
    button(SDL_GAMEPAD_BUTTON_WEST, false);
    CHECK(poll() == 0 && poll() == 0);
    button(south, false);
    CHECK(poll() == 0);
    button(south, true);
    CHECK(poll() == NW_PAD_CROSS);
    button(south, false);

    SDL_Event e = { .key = { .type = SDL_EVENT_KEY_DOWN, .scancode = SDL_SCANCODE_Q, .repeat = true } };
    listen(NW_INPUT_LISTEN_KEYS);
    hands.keys[SDL_SCANCODE_Q] = true;
    nw_input_event(&e);
    CHECK(heard() == -1);
    key(SDL_SCANCODE_Q, false);
    key(SDL_SCANCODE_Q, true);
    CHECK(heard() == SDL_SCANCODE_Q && heard() == -1 && poll() == 0);
    bind(true, NW_CONTROL_CROSS, SDL_SCANCODE_Q);
    CHECK(poll() == 0 && poll() == 0);
    key(SDL_SCANCODE_Q, false);
    CHECK(poll() == 0);
    key(SDL_SCANCODE_Q, true);
    CHECK(poll() == NW_PAD_CROSS);
    key(SDL_SCANCODE_Q, false);

    listen(NW_INPUT_LISTEN_KEYS);
    e.key = (SDL_KeyboardEvent){ .type = SDL_EVENT_KEY_DOWN, .scancode = SDL_SCANCODE_PRINTSCREEN };
    nw_input_event(&e);
    CHECK(heard() == -1);
    for (int k = SDL_SCANCODE_F1; k <= SDL_SCANCODE_F12; k++) {
        key((SDL_Scancode)k, true);
        key((SDL_Scancode)k, false);
    }
    CHECK(heard() == -1);
    key(SDL_SCANCODE_F13, true);
    CHECK(heard() == SDL_SCANCODE_F13);
    key(SDL_SCANCODE_F13, false);
    CHECK(poll() == 0);

    const NwInputListen both[] = { NW_INPUT_LISTEN_PAD, NW_INPUT_LISTEN_KEYS };
    for (int i = 0; i < 2; i++) {
        listen(both[i]);
        key(SDL_SCANCODE_ESCAPE, true);
        CHECK(heard() == 0 && poll() == 0 && poll() == 0);
        key(SDL_SCANCODE_ESCAPE, false);
        CHECK(poll() == 0);
        key(SDL_SCANCODE_ESCAPE, true);
        CHECK(poll() == NW_PAD_START);
        key(SDL_SCANCODE_ESCAPE, false);
        CHECK(poll() == 0);
    }

    listen(NW_INPUT_LISTEN_PAD);
    key(SDL_SCANCODE_Z, true);
    CHECK(heard() == -1 && poll() == 0);
    key(SDL_SCANCODE_Z, false);
    listen(NW_INPUT_LISTEN_KEYS);
    button(south, true);
    CHECK(heard() == 0 && poll() == 0);
    button(south, false);
    CHECK(poll() == 0);

    button(south, true);
    CHECK(poll() == NW_PAD_CROSS);
    listen(NW_INPUT_LISTEN_PAD);
    CHECK(poll() == 0);
    listen(NW_INPUT_LISTEN_OFF);
    CHECK(heard() == -1 && poll() == 0);
    button(south, false);
    CHECK(poll() == 0);
    button(south, true);
    CHECK(poll() == NW_PAD_CROSS);
    button(south, false);
    poll();
    hands_off();
}

static void test_listen_unbound(void)
{
    if (!hands_on()) {
        return;
    }
    for (int keys = 0; keys < 2; keys++) {
        const int source = keys ? SDL_SCANCODE_P : 1 + SDL_GAMEPAD_BUTTON_MISC1;
        listen(keys ? NW_INPUT_LISTEN_KEYS : NW_INPUT_LISTEN_PAD);
        press(keys, (uint16_t)source, true);
        CHECK(poll() == 0 && heard() == source);
        bind(keys, NW_CONTROL_CROSS, source);
        CHECK(poll() == 0 && poll() == 0);
        press(keys, (uint16_t)source, false);
        CHECK(poll() == 0);
        press(keys, (uint16_t)source, true);
        CHECK(poll() == NW_PAD_CROSS);
        press(keys, (uint16_t)source, false);
        CHECK(poll() == 0);
    }
    hands_off();
}

static void test_listen_trigger(void)
{
    if (!hands_on()) {
        return;
    }
    const int source = NW_CONTROL_TRIGGER + SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
    static const int points[] = { 1, 25, 50, 80, 100 };
    for (size_t i = 0; i < SDL_arraysize(points); i++) {
        const int point = SDL_min(points[i] + 1, 100), heard_at = SDL_max(point, 51);
        nw_controls_defaults(&hands.c);
        hands.c.trigger_press = points[i];
        apply();
        trigger(0);
        CHECK(poll() == 0);
        listen(NW_INPUT_LISTEN_PAD);
        for (int at = 0; at < heard_at; at += 3) {
            trigger(at);
            CHECK(heard() == -1);
        }
        trigger(heard_at);
        CHECK(heard() == source && poll() == 0);
        bind(false, NW_CONTROL_CROSS, source);
        for (int at = heard_at; at <= 100; at++) {
            trigger(at);
            CHECK(poll() == 0);
        }
        for (int at = 100; at >= point; at--) {
            trigger(at);
            CHECK(poll() == 0);
        }
        trigger(0);
        CHECK(poll() == 0);
        trigger(point);
        CHECK(poll() == NW_PAD_CROSS);

        listen(NW_INPUT_LISTEN_PAD);
        trigger(100);
        CHECK(heard() == -1 && poll() == 0);
        trigger(0);
        CHECK(heard() == -1);
        trigger(100);
        CHECK(heard() == source);
        trigger(0);
        CHECK(poll() == 0);
        listen(NW_INPUT_LISTEN_KEYS);
        trigger(100);
        CHECK(heard() == 0 && poll() == 0);
        trigger(0);
        CHECK(poll() == 0);
        listen(NW_INPUT_LISTEN_KEYS);
        trigger(points[i] - 1);
        CHECK(heard() == -1);
        trigger(0);
        listen(NW_INPUT_LISTEN_OFF);
        CHECK(poll() == 0);
    }
    hands_off();
}

static void test_listen_pad_goes(void)
{
    if (!hands_on()) {
        return;
    }
    const int west = SDL_GAMEPAD_BUTTON_WEST;
    listen(NW_INPUT_LISTEN_PAD);
    button(west, true);
    CHECK(heard() == 1 + west && poll() == 0);
    unplug();
    CHECK(!nw_input_has_pad() && poll() == 0);
    key(SDL_SCANCODE_SPACE, true);
    CHECK(poll() == NW_PAD_CROSS);
    key(SDL_SCANCODE_SPACE, false);
    poll();

    if (!plug()) {
        return;
    }
    listen(NW_INPUT_LISTEN_PAD);
    unplug();
    CHECK(heard() == 0 && heard() == -1);
    key(SDL_SCANCODE_SPACE, true);
    CHECK(poll() == 0);
    key(SDL_SCANCODE_SPACE, false);
    CHECK(poll() == 0);
    listen(NW_INPUT_LISTEN_KEYS);
    key(SDL_SCANCODE_Q, true);
    CHECK(heard() == SDL_SCANCODE_Q);
    key(SDL_SCANCODE_Q, false);

    if (!plug()) {
        return;
    }
    listen(NW_INPUT_LISTEN_PAD);
    button(west, true);
    CHECK(heard() == 1 + west);
    button(west, false);
    SDL_SetJoystickVirtualAxis(hands.joystick, SDL_GAMEPAD_AXIS_LEFTX, SDL_JOYSTICK_AXIS_MAX);
    SDL_UpdateGamepads();
    CHECK(poll() == 0 && nw_input_last().lx == 0xFF);
    button(SDL_GAMEPAD_BUTTON_SOUTH, true);
    CHECK(poll() == NW_PAD_CROSS);
    button(SDL_GAMEPAD_BUTTON_SOUTH, false);
    poll();

    const int misc = SDL_GAMEPAD_BUTTON_MISC1;
    const Hands first = hands;
    if (!plug()) {
        return;
    }
    button(misc, true);
    const Hands second = hands;
    hands = first;
    listen(NW_INPUT_LISTEN_PAD);
    button(misc, true);
    CHECK(heard() == 1 + misc && poll() == 0);
    unplug();
    hands = second;
    CHECK(nw_input_has_pad() && poll() == 0);
    key(SDL_SCANCODE_SPACE, true);
    CHECK(poll() == NW_PAD_CROSS);
    key(SDL_SCANCODE_SPACE, false);
    poll();
    hands_off();
}

static void test_listen_prompts(void)
{
    if (!hands_on()) {
        return;
    }
    CHECK(nw_input_pad_style() == NW_PROMPTS_XBOX);
    key(SDL_SCANCODE_SPACE, true);
    poll();
    CHECK(nw_input_prompt_style() == NW_PROMPTS_KEYBOARD && nw_input_pad_style() == NW_PROMPTS_XBOX);
    key(SDL_SCANCODE_SPACE, false);
    poll();
    listen(NW_INPUT_LISTEN_PAD);
    button(SDL_GAMEPAD_BUTTON_WEST, true);
    poll();
    CHECK(nw_input_prompt_style() == NW_PROMPTS_KEYBOARD);
    button(SDL_GAMEPAD_BUTTON_WEST, false);
    poll();
    button(SDL_GAMEPAD_BUTTON_WEST, true);
    poll();
    CHECK(nw_input_prompt_style() == NW_PROMPTS_XBOX);
    listen(NW_INPUT_LISTEN_KEYS);
    key(SDL_SCANCODE_SPACE, true);
    poll();
    button(SDL_GAMEPAD_BUTTON_WEST, false);
    CHECK(poll() == 0 && nw_input_prompt_style() == NW_PROMPTS_XBOX);
    key(SDL_SCANCODE_SPACE, false);
    poll();

    static const NwPromptStyle set[] = { NW_PROMPTS_XBOX, NW_PROMPTS_PLAYSTATION, NW_PROMPTS_NINTENDO,
                                         NW_PROMPTS_DECK };
    for (size_t i = 0; i < SDL_arraysize(set); i++) {
        hands.c.prompts = set[i];
        apply();
        CHECK(nw_input_pad_style() == set[i]);
    }
    hands.c.prompts = NW_PROMPTS_KEYBOARD;
    apply();
    CHECK(nw_input_pad_style() == NW_PROMPTS_XBOX);
    hands_off();
}

static void test_two_owners(void)
{
    if (!hands_on()) {
        return;
    }
    const NwInputOwner owner[] = { NW_INPUT_OWNER_DEBUG, NW_INPUT_OWNER_MENU };
    for (int i = 0; i < 2; i++) {
        const NwInputOwner first = owner[i], last = owner[!i];
        nw_input_listen(first, NW_INPUT_LISTEN_PAD);
        nw_input_listen(last, NW_INPUT_LISTEN_KEYS);
        CHECK(nw_input_heard(first) == 0 && nw_input_heard(last) == -1);
        nw_input_listen(first, NW_INPUT_LISTEN_OFF);
        key(SDL_SCANCODE_Q, true);
        CHECK(nw_input_heard(first) == -1 && nw_input_heard(last) == SDL_SCANCODE_Q);
        key(SDL_SCANCODE_Q, false);
        poll();
        nw_input_listen(first, NW_INPUT_LISTEN_KEYS);
        key(SDL_SCANCODE_Q, true);
        key(SDL_SCANCODE_Q, false);
        nw_input_listen(last, NW_INPUT_LISTEN_PAD);
        CHECK(nw_input_heard(first) == SDL_SCANCODE_Q);
        nw_input_listen(last, NW_INPUT_LISTEN_OFF);
        CHECK(nw_input_heard(last) == -1);
        poll();
    }
    hands_off();
}

static const uint16_t *source(const NwControls *c, bool keys, int target)
{
    return keys ? c->keys[target] : c->pad[target];
}

static bool menus_need(int target)
{
    const char *k = nw_control_targets[target].key;
    return !SDL_strcmp(k, "up") || !SDL_strcmp(k, "down") || !SDL_strcmp(k, "cross") || !SDL_strcmp(k, "triangle") ||
           !SDL_strcmp(k, "start") || target == NW_CONTROL_L1 || target == NW_CONTROL_R1;
}

static bool has(const NwControls *c, bool keys, int target)
{
    const bool tabs = target == NW_CONTROL_L1 || target == NW_CONTROL_R1;
    return source(c, keys, target)[0] ||
           (tabs && source(c, keys, NW_CONTROL_L1 + NW_CONTROL_R1 - target)[0]);
}

static int rule_step(NwControls *c, bool keys, int target, uint16_t to)
{
    const NwControls was = *c;
    NwControls plain = was;
    const int count = keys ? NW_CONTROL_TARGETS : NW_CONTROL_BUTTONS;
    nw_controls_bind(keys ? plain.keys : plain.pad, count, target, to);
    bool takes = false;
    for (int i = 0; i < count; i++) {
        takes |= menus_need(i) && has(&was, keys, i) && !has(&plain, keys, i);
    }
    const bool did = nw_controls_change(c, keys, target, to);
    return did == !takes && SDL_memcmp(c, did ? &plain : &was, sizeof(*c)) == 0;
}

static void test_rule(void)
{
    static const uint16_t some[] = { 0, 1, 2, 3, 4, 5, 7, 12, 13, NW_CONTROL_TRIGGER + 4, NW_CONTROL_TRIGGER + 5 };
    Uint64 seed = 11;
    int wrong = 0, lost = 0, twice = 0, refused = 0;
    NwControls c, defaults;
    nw_controls_defaults(&defaults);
    c = defaults;
    c.rumble = 30;
    c.left_deadzone = 12;
    const NwControls own = c;
    for (int step = 0; step < 400000; step++) {
        const bool keys = SDL_rand_r(&seed, 2);
        if (SDL_rand_r(&seed, 200) == 0) {
            const NwControls was = c;
            nw_controls_reset(&c, keys);
            wrong += SDL_memcmp(keys ? (void *)c.keys : (void *)c.pad,
                                keys ? (void *)defaults.keys : (void *)defaults.pad,
                                keys ? sizeof(c.keys) : sizeof(c.pad)) != 0;
            wrong += SDL_memcmp(keys ? (void *)c.pad : (void *)c.keys, keys ? (void *)was.pad : (void *)was.keys,
                                keys ? sizeof(c.pad) : sizeof(c.keys)) != 0;
        } else {
            const NwControls was = c;
            const int target = SDL_rand_r(&seed, keys ? NW_CONTROL_TARGETS : NW_CONTROL_BUTTONS);
            const uint16_t to = keys ? (uint16_t)(SDL_rand_r(&seed, 3) ? 4 + SDL_rand_r(&seed, 30) : 0)
                                     : some[SDL_rand_r(&seed, SDL_arraysize(some))];
            wrong += !rule_step(&c, keys, target, to);
            refused += SDL_memcmp(&c, &was, sizeof(c)) == 0;
        }
        for (int k = 0; k < 2; k++) {
            bool seen[SDL_SCANCODE_COUNT] = { false };
            for (int i = 0; i < (k ? NW_CONTROL_TARGETS : NW_CONTROL_BUTTONS); i++) {
                lost += menus_need(i) && !has(&c, k, i);
                for (int j = 0; j < NW_CONTROL_BINDS && source(&c, k, i)[j]; j++) {
                    twice += seen[source(&c, k, i)[j]];
                    seen[source(&c, k, i)[j]] = true;
                }
            }
        }
    }
    CHECK(!wrong && !lost && !twice && refused > 1000);
    CHECK(c.rumble == own.rumble && c.left_deadzone == own.left_deadzone && c.right_deadzone == own.right_deadzone &&
          c.trigger_press == own.trigger_press && c.prompts == own.prompts);

    for (int lacks = 0; lacks < NW_CONTROL_TARGETS; lacks++) {
        if (!menus_need(lacks)) {
            continue;
        }
        for (int keys = 0; keys < 2; keys++) {
            c = defaults;
            SDL_memset(keys ? c.keys[lacks] : c.pad[lacks], 0, sizeof(c.keys[lacks]));
            for (int i = 0; i < NW_CONTROL_BUTTONS; i++) {
                NwControls to = c;
                const bool tab = i == NW_CONTROL_L1 || i == NW_CONTROL_R1;
                const bool last = tab && (lacks == NW_CONTROL_L1 || lacks == NW_CONTROL_R1);
                CHECK(nw_controls_change(&to, keys, i, 0) == (i == lacks || (tab ? !last : !menus_need(i))));
                to = c;
                CHECK(nw_controls_change(&to, keys, i, keys ? SDL_SCANCODE_KP_5 : 1 + SDL_GAMEPAD_BUTTON_MISC1));
            }
        }
    }
}

const NwMenuFacts *nw_video_facts(NwWindowMode mode, bool sizes)
{
    static NwMenuFacts none;
    (void)mode;
    (void)sizes;
    return &none;
}

static struct {
    NwSettings s;
    NwMenuView view;
    NwMenu menu;
    uint16_t was;
    uint64_t ms;
    int binds, clears, refused, resets, closed;
} player;

static void player_opens(const NwMenuIn *in)
{
    nw_menu_open(&player.menu, in, NW_SCREEN_BUTTONS, 0);
    nw_link_set_open(true);
}

static void player_game(uint16_t bits)
{
    const uint16_t pressed = bits & (uint16_t)~player.was;
    NwMenuOut out;
    player.was = bits;
    nw_link_view(&player.view);
    const NwMenuIn in = { .view = &player.view };
    if (pressed & NW_PAD_START) {
        if (nw_menu_is_open(&player.menu)) {
            nw_menu_close(&player.menu);
            nw_link_set_open(false);
        } else {
            player_opens(&in);
        }
        return;
    }
    nw_menu_step(&player.menu, &in, bits, pressed, &out);
    NwBind b;
    if (out.act == NW_ACT_SET && nw_bind_of(out.value, &b) && nw_link_ask(out.row, out.value)) {
        player.clears += b.what == NW_BIND_CLEAR;
        player.resets += b.what == NW_BIND_DEFAULTS;
    }
    if (player.menu.done) {
        nw_menu_close(&player.menu);
        nw_link_set_open(false);
        player.closed++;
    }
}

static void player_frame(void)
{
    const NwControls was = player.s.controls;
    const bool refused = player.view.f.refused;
    nw_input_poll(true, false);
    nw_menulink_frame(player.ms += 16);
    if (SDL_memcmp(&was, &player.s.controls, sizeof(was)) != 0) {
        nw_input_set_controls(&player.s.controls);
        player.binds++;
    }
    player_game(nw_input_last().buttons);
    player.refused += !refused && player.view.f.refused;
}

static void press_for(bool keys, int target)
{
    const uint16_t with = source(&player.s.controls, keys, target)[0];
    CHECK(with != 0);
    press(keys, with, true);
    player_frame();
    press(keys, with, false);
    player_frame();
}

static const NwListState *player_at(void)
{
    return (const NwListState *)player.menu.slot[0].state;
}

static void player_can(bool keys, int row_move)
{
    if (!nw_menu_is_open(&player.menu)) {
        press_for(keys, NW_CONTROL_START);
    }
    CHECK(nw_menu_is_open(&player.menu));
    if (nw_menu_top(&player.menu) != NW_SCREEN_BUTTONS) {
        press_for(keys, NW_CONTROL_TRIANGLE);
    }
    CHECK(nw_menu_top(&player.menu) == NW_SCREEN_BUTTONS);
    for (int t = 0; t < 2; t++) {
        const int tab = player_at()->tab, from = player_at()->row, all = tab ? NW_CONTROL_TARGETS : NW_CONTROL_BUTTONS;
        bool seen[NW_CONTROL_TARGETS * 2 + 1] = { false };
        for (int i = 0; i <= all; i++) {
            CHECK(!seen[player_at()->row]);
            seen[player_at()->row] = true;
            press_for(keys, row_move);
        }
        CHECK(player_at()->row == from && player_at()->tab == tab);
        press_for(keys, source(&player.s.controls, keys, NW_CONTROL_L1)[0] ? NW_CONTROL_L1 : NW_CONTROL_R1);
        CHECK(player_at()->tab == !tab);
    }
    press_for(keys, NW_CONTROL_TRIANGLE);
    CHECK(!nw_menu_is_open(&player.menu));
    press_for(keys, NW_CONTROL_START);
    CHECK(nw_menu_is_open(&player.menu));
    press_for(keys, NW_CONTROL_START);
    CHECK(!nw_menu_is_open(&player.menu));
}

static uint16_t player_source(Uint64 *seed, bool keys)
{
    const int count = keys ? NW_CONTROL_TARGETS : NW_CONTROL_BUTTONS;
    const int target = SDL_rand_r(seed, count);
    const bool leaves = target == NW_CONTROL_TRIANGLE || target == NW_CONTROL_START;
    const uint16_t *binds = source(&player.s.controls, keys, target);
    const uint16_t bound = binds[SDL_rand_r(seed, 3) ? 0 : SDL_rand_r(seed, NW_CONTROL_BINDS)];
    if (bound && SDL_rand_r(seed, leaves ? 8 : 4)) {
        return leaves && SDL_rand_r(seed, 8) ? 0 : bound;
    }
    if (keys) {
        return (uint16_t)SDL_rand_r(seed, SDL_SCANCODE_RGUI + 1);
    }
    const int b = SDL_rand_r(seed, SDL_GAMEPAD_BUTTON_COUNT + 2) - 2;
    return (uint16_t)(b < 0 ? NW_CONTROL_TRIGGER + SDL_GAMEPAD_AXIS_RIGHT_TRIGGER + 1 + b : 1 + b);
}

static void test_only_the_page(void)
{
    if (!hands_on()) {
        return;
    }
    enum { ONLY_PAD, ONLY_KEYS, WITH_BOTH, HANDS };
    for (int k = 0; k < HANDS * 70; k++) {
        Uint64 seed = (Uint64)k * 7919 + 5;
        const int with = k % HANDS;
        nw_settings_defaults(&player.s);
        nw_input_set_controls(&player.s.controls);
        nw_menulink_start(&player.s, false);
        if (with == ONLY_KEYS) {
            unplug();
        }
        uint16_t down[2][3] = { { 0 } };
        for (int step = 0; step < 1500; step++) {
            const bool keys = with == ONLY_KEYS || (with == WITH_BOTH && SDL_rand_r(&seed, 2));
            uint16_t *held = &down[keys][SDL_rand_r(&seed, 3) * SDL_rand_r(&seed, 2)];
            if (*held) {
                press(keys, *held, false);
                *held = 0;
            } else {
                *held = player_source(&seed, keys);
                if (*held && (down[keys][0] == *held) + (down[keys][1] == *held) + (down[keys][2] == *held) == 1) {
                    press(keys, *held, true);
                } else {
                    *held = 0;
                }
            }
            for (int i = SDL_rand_r(&seed, 3); i >= 0; i--) {
                player_frame();
            }
        }
        for (int i = 0; i < 6; i++) {
            if (down[i / 3][i % 3]) {
                press(i / 3, down[i / 3][i % 3], false);
            }
        }
        for (int i = 0; i < 5000 / 16 + 3; i++) {
            player_frame();
        }
        CHECK(!player.view.f.listening);
        for (int keys = 0; keys < 2; keys++) {
            if (with == WITH_BOTH || keys == (with == ONLY_KEYS)) {
                player_can(keys, k / HANDS % 2 ? NW_CONTROL_UP : NW_CONTROL_DOWN);
            }
        }
        if (nw_menu_is_open(&player.menu)) {
            nw_menu_close(&player.menu);
            nw_link_set_open(false);
        }
        player_frame();
        if (with == ONLY_KEYS && !plug()) {
            break;
        }
    }
    printf("only the page: %d changes, %d cleared, %d refused, %d reset, left %d times\n", player.binds,
           player.clears, player.refused, player.resets, player.closed);
    CHECK(player.binds > 500 && player.clears > 500 && player.refused > 100 && player.resets > 10);
    hands_off();
}

#ifdef __EMSCRIPTEN__
void nw_web_set_touch(int buttons, int stick);

static void test_touch(void)
{
    NwPadInput in = idle;
    in.buttons = NW_PAD_UP;
    nw_web_set_touch(NW_PAD_CROSS, 0x10000 | 0x20 << 8 | 0xE0);
    nw_web_touch(&in);
    CHECK(in.buttons == (NW_PAD_UP | NW_PAD_CROSS) && in.lx == 0xE0 && in.ly == 0x20 && in.rx == 0x80);
    in = idle;
    nw_web_set_touch(0, 0);
    nw_web_touch(&in);
    CHECK(in.buttons == 0 && in.lx == 0x80 && in.ly == 0x80);
}
#endif

static void test_script(void)
{
    struct nupadframe_s f;
    CHECK(!nw_pad_script_read(&f));
    CHECK(!nw_pad_script_parse("x cross\n"));
    CHECK(!nw_pad_script_parse("1 jump\n"));
    CHECK(!nw_pad_script_parse("1 cross 1 2 3\n"));
    CHECK(!nw_pad_script_parse("# nothing\n"));

    CHECK(nw_pad_script_parse("2 cross|L2 255 0 # comment\n\n1 -\n"));
    for (int i = 0; i < 2; i++) {
        CHECK(nw_pad_script_read(&f));
        CHECK(f.buttons_hi == 0xFF && f.buttons_lo == (uint8_t)~(NW_PAD_CROSS | NW_PAD_L2));
        CHECK(f.l_alg_x == 0xFF && f.l_alg_y == 0x00 && f.r_alg_x == 0x80 && f.r_algpad_d == 0xFF);
        CHECK(f.l2_alg == 0xFF && f.r2_alg == 0);
    }
    CHECK(nw_pad_script_read(&f) && f.buttons_hi == 0xFF && f.buttons_lo == 0xFF && f.l_alg_x == 0x80);
    CHECK(nw_pad_script_read(&f) && f.buttons_lo == (uint8_t)~(NW_PAD_CROSS | NW_PAD_L2));

    /* past the 1024 steps a script once ended at */
    enum { LONG = 3000 };
    char *text = SDL_malloc(LONG * 16);
    size_t at = 0;
    for (int i = 0; text && i < LONG; i++) {
        at += (size_t)SDL_snprintf(text + at, 16, "1 %s\n", i == LONG - 1 ? "cross" : "-");
    }
    CHECK(text && nw_pad_script_parse(text));
    for (int i = 0; i < LONG - 1; i++) {
        CHECK(nw_pad_script_read(&f) && f.buttons_lo == 0xFF);
    }
    CHECK(nw_pad_script_read(&f) && f.buttons_lo == (uint8_t)~NW_PAD_CROSS);
    SDL_free(text);

    /* struct nupadrec_s: frame, mode, nframes, maxframes, then the frames; SavePadRecord writes two past nframes. */
    uint8_t rec[0x10 + 4 * sizeof(struct nupadframe_s)] = { 0 };
    rec[8] = 2;
    struct nupadframe_s *frames = (struct nupadframe_s *)(rec + 0x10);
    frames[0] = (struct nupadframe_s){ .read_id = 0x79, .buttons_hi = 0xEF, .buttons_lo = 0xBF, .l_alg_x = 0x10 };
    frames[1] = (struct nupadframe_s){ .read_id = 0x79, .buttons_hi = 0, .buttons_lo = 0 };
    CHECK(!nw_pad_script_recording(rec, 0x0C));
    CHECK(nw_pad_script_recording(rec, sizeof(rec)));
    CHECK(nw_pad_script_read(&f) && f.buttons_hi == 0xEF && f.buttons_lo == 0xBF && f.l_alg_x == 0x10);
    CHECK(nw_pad_script_read(&f) && f.buttons_hi == 0xFF && f.buttons_lo == 0xFF && f.l_alg_x == 0x80);
    CHECK(nw_pad_script_read(&f) && f.buttons_hi == 0xFF && f.buttons_lo == 0xFF);
    rec[8] = 9;
    CHECK(!nw_pad_script_recording(rec, sizeof(rec)));
    nw_pad_script_stop();
    CHECK(!nw_pad_script_read(&f));
}

static void test_prompts(void)
{
    if (!SDL_Init(SDL_INIT_GAMEPAD)) {
        fprintf(stderr, "test_pad: SDL_Init: %s\n", SDL_GetError());
        failures++;
        return;
    }
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.vendor_id = 0x054C;
    desc.product_id = 0x0CE6;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.name = "nuworld test dualsense";
    SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
    SDL_Event e = { .gdevice = { .type = SDL_EVENT_GAMEPAD_ADDED, .which = id } };
    nw_input_event(&e);
    CHECK(nw_input_pad_name() != NULL);
    NwControls c;
    nw_controls_defaults(&c);
    nw_input_set_controls(&c);
    nw_input_poll(false, false);
    CHECK(nw_input_prompt_style() == NW_PROMPTS_PLAYSTATION);
    c.prompts = NW_PROMPTS_DECK;
    nw_input_set_controls(&c);
    nw_input_poll(false, false);
    CHECK(nw_input_prompt_style() == NW_PROMPTS_DECK);
    nw_input_shutdown();
    nw_input_poll(false, false);
    CHECK(nw_input_prompt_style() == NW_PROMPTS_DECK);
    c.prompts = NW_PROMPTS_AUTO;
    nw_input_set_controls(&c);
    nw_input_poll(false, false);
    CHECK(nw_input_prompt_style() == NW_PROMPTS_KEYBOARD);
    SDL_DetachVirtualJoystick(id);
    SDL_Quit();
}

extern struct game_s Game;

static void test_name_entry(void)
{
    if (!SDL_Init(SDL_INIT_GAMEPAD)) {
        fprintf(stderr, "test_pad: SDL_Init: %s\n", SDL_GetError());
        failures++;
        return;
    }
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.name = "nuworld test pad";
    SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
    SDL_Event e = { .gdevice = { .type = SDL_EVENT_GAMEPAD_ADDED, .which = id } };
    nw_input_event(&e);
    SDL_Joystick *joystick = SDL_GetJoystickFromID(id);
    CHECK(nw_input_pad_name() != NULL && joystick != NULL);
    NwControls c;
    nw_controls_defaults(&c);
    nw_input_set_controls(&c);
    nw_input_poll(true, false);

    static struct cursor_s cursor;
    static struct nupad_s pad;
    uint32_t taken = 0;
    Game.language = 0;
    cursor.menu = 2;
    cursor.item_frame = 1;
    nw_nameentry_proc(&cursor, &pad, &taken);
    CHECK(nw_nameentry_wanted());
    nw_input_poll(true, false);
    CHECK(!nw_nameentry_keyboard());

    nw_nameentry_set_keyboard(true);
    nw_input_poll(true, false);
    CHECK(nw_nameentry_keyboard());
    SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_SOUTH, true);
    SDL_UpdateJoysticks();
    nw_input_poll(true, false);
    CHECK(!nw_nameentry_keyboard());
    SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_SOUTH, false);
    SDL_UpdateJoysticks();
    nw_nameentry_set_keyboard(true);
    nw_input_poll(true, false);
    CHECK(nw_nameentry_keyboard());
    SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFTX, SDL_JOYSTICK_AXIS_MAX);
    SDL_UpdateJoysticks();
    nw_input_poll(true, false);
    CHECK(!nw_nameentry_keyboard());
    SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFTX, 0);
    SDL_UpdateJoysticks();

    cursor.menu = 0;
    nw_nameentry_proc(&cursor, &pad, &taken);
    nw_input_poll(true, false);
    CHECK(!nw_nameentry_wanted());
    nw_input_shutdown();
    SDL_DetachVirtualJoystick(id);
    SDL_Quit();
}

static void finger(Uint32 type, SDL_FingerID id, NwTouchPart part, float down)
{
    NwTouchView v;
    nw_touch_view(&v);
    SDL_Event e = { .tfinger = { .type = type, .fingerID = id, .x = v.part[part].x / 1000.0f,
                                 .y = (v.part[part].y + v.part[part].h * down) / 500.0f } };
    nw_input_event(&e);
}

static uint16_t touch_reads(void)
{
    nw_input_poll(true, false);
    NuPs2ReadPad(first);
    return nw_input_last().buttons;
}

static void touch_on(void)
{
    NwTouchOptions o;
    nw_touch_defaults(&o);
    nw_touch_enable(true);
    nw_touch_set_options(&o);
    nw_touch_set_screen(1000, 500, 1.0f);
    nw_touch_scene(false, true, 0);
}

static void test_touch_pad(void)
{
    if (!hands_on()) {
        return;
    }
    touch_on();
    nw_touch_show(true);
    rumble_low = rumble_high = 0;
    SDL_Delay(130);
    nw_input_poll(true, false);
    CHECK(rumble_low == 0 && rumble_high == 0);
    nw_touch_show(false);
    SDL_Delay(130);
    button(SDL_GAMEPAD_BUTTON_EAST, true);
    CHECK(touch_reads() == NW_PAD_CIRCLE && !nw_touch_shown() && nw_input_prompt_style() == NW_PROMPTS_XBOX);
    CHECK(rumble_low == 200 * 0x101 && rumble_high == 0xFFFF);
    button(SDL_GAMEPAD_BUTTON_EAST, false);
    CHECK(touch_reads() == 0);
    finger(SDL_EVENT_FINGER_DOWN, 1, NW_TOUCH_START, 0.0f);
    CHECK(touch_reads() == 0 && nw_touch_shown() && nw_input_prompt_style() == NW_PROMPTS_PLAYSTATION);
    finger(SDL_EVENT_FINGER_UP, 1, NW_TOUCH_START, 0.0f);
    finger(SDL_EVENT_FINGER_DOWN, 1, NW_TOUCH_ACTIONS, 0.67f);
    finger(SDL_EVENT_FINGER_DOWN, 2, NW_TOUCH_R2, 0.0f);
    CHECK(touch_reads() == (NW_PAD_CROSS | NW_PAD_R2) && nw_input_last().r2 == 0xFF && first->rdata.r2_alg == 0xFF);
    finger(SDL_EVENT_FINGER_MOTION, 1, NW_TOUCH_ACTIONS, -0.67f);
    CHECK(touch_reads() == (NW_PAD_TRIANGLE | NW_PAD_R2));
    finger(SDL_EVENT_FINGER_CANCELED, 1, NW_TOUCH_ACTIONS, 0.0f);
    CHECK(touch_reads() == NW_PAD_R2 && nw_touch_shown());
    nw_input_release();
    CHECK(nw_input_last().buttons == 0 && touch_reads() == 0);
    finger(SDL_EVENT_FINGER_UP, 2, NW_TOUCH_R2, 0.0f);

    finger(SDL_EVENT_FINGER_DOWN, 1, NW_TOUCH_L1, 0.0f);
    finger(SDL_EVENT_FINGER_UP, 1, NW_TOUCH_L1, 0.0f);
    nw_input_poll(true, false);
    nw_input_poll(true, false);
    CHECK(nw_input_last().buttons == NW_PAD_L1);
    NuPs2ReadPad(first);
    CHECK(touch_reads() == 0);

    listen(NW_INPUT_LISTEN_PAD);
    finger(SDL_EVENT_FINGER_DOWN, 1, NW_TOUCH_L1, 0.0f);
    CHECK(!nw_input_listens() && nw_input_heard(NW_INPUT_OWNER_MENU) == 0 && touch_reads() == 0);
    finger(SDL_EVENT_FINGER_UP, 1, NW_TOUCH_L1, 0.0f);
    CHECK(touch_reads() == 0);
    finger(SDL_EVENT_FINGER_DOWN, 1, NW_TOUCH_L1, 0.0f);
    CHECK(touch_reads() == NW_PAD_L1);
    listen(NW_INPUT_LISTEN_PAD);
    CHECK(touch_reads() == 0);
    listen(NW_INPUT_LISTEN_OFF);
    CHECK(touch_reads() == 0 && touch_reads() == 0);
    finger(SDL_EVENT_FINGER_UP, 1, NW_TOUCH_L1, 0.0f);

    finger(SDL_EVENT_FINGER_DOWN, 1, NW_TOUCH_L1, 0.0f);
    button(SDL_GAMEPAD_BUTTON_SOUTH, true);
    CHECK(touch_reads() == NW_PAD_CROSS && !nw_touch_shown());
    button(SDL_GAMEPAD_BUTTON_SOUTH, false);
    CHECK(touch_reads() == 0);
    finger(SDL_EVENT_FINGER_UP, 1, NW_TOUCH_L1, 0.0f);

    finger(SDL_EVENT_FINGER_DOWN, 1, NW_TOUCH_L1, 0.0f);
    CHECK(nw_touch_shown());
    key(SDL_SCANCODE_SPACE, true);
    CHECK(touch_reads() == NW_PAD_CROSS && !nw_touch_shown() && nw_input_prompt_style() == NW_PROMPTS_KEYBOARD);
    key(SDL_SCANCODE_SPACE, false);
    CHECK(touch_reads() == 0);

    unplug();
    CHECK(nw_touch_shown() && touch_reads() == 0 && nw_input_prompt_style() == NW_PROMPTS_PLAYSTATION);
    CHECK(plug() && !nw_touch_shown());
    nw_input_shutdown();
    nw_touch_show(true);
    CHECK(!nw_input_has_pad());
    nw_input_start();
    CHECK(nw_input_has_pad() && !nw_touch_shown());
    unplug();
    CHECK(nw_touch_shown());
    nw_input_start();
    CHECK(!nw_input_has_pad() && nw_touch_shown());
    nw_touch_enable(false);
    CHECK(touch_reads() == 0 && nw_input_prompt_style() == NW_PROMPTS_KEYBOARD);
    finger(SDL_EVENT_FINGER_DOWN, 1, NW_TOUCH_L1, 0.0f);
    CHECK(touch_reads() == 0);
    hands_off();
}

static void test_knock(void)
{
    if (!hands_on()) {
        return;
    }
    const int left = SDL_GAMEPAD_BUTTON_LEFT_STICK, right = SDL_GAMEPAD_BUTTON_RIGHT_STICK;
    CHECK(!nw_input_knocked());
    button(left, true);
    button(left, false);
    button(right, true);
    button(SDL_GAMEPAD_BUTTON_SOUTH, true);
    button(SDL_GAMEPAD_BUTTON_SOUTH, false);
    CHECK(!nw_input_knocked());
    button(left, true);
    CHECK(nw_input_knocked() && !nw_input_knocked());
    button(left, false);
    button(right, false);
    button(right, true);
    CHECK(!nw_input_knocked());
    button(left, true);
    CHECK(nw_input_knocked());
    button(left, false);
    button(right, false);
    button(left, true);
    nw_input_release();
    button(right, true);
    CHECK(!nw_input_knocked());
    button(right, false);
    listen(NW_INPUT_LISTEN_PAD);
    button(left, true);
    listen(NW_INPUT_LISTEN_OFF);
    button(right, true);
    CHECK(!nw_input_knocked());
    button(left, false);
    button(right, false);
    CHECK(poll() == 0);

    touch_on();
    for (SDL_FingerID i = 1; i <= 4; i++) {
        CHECK(!nw_input_knocked());
        finger(SDL_EVENT_FINGER_DOWN, i, NW_TOUCH_R2, 0.0f);
    }
    CHECK(nw_input_knocked() && !nw_input_knocked());
    nw_input_poll(true, true);
    for (SDL_FingerID i = 1; i <= 4; i++) {
        finger(SDL_EVENT_FINGER_UP, i, NW_TOUCH_R2, 0.0f);
    }
    finger(SDL_EVENT_FINGER_DOWN, 1, NW_TOUCH_R2, 0.0f);
    nw_input_poll(true, true);
    NwTouchView v;
    nw_touch_view(&v);
    CHECK(!v.shown && nw_touch_shown() && nw_input_last().buttons == 0);
    nw_input_poll(true, false);
    nw_touch_view(&v);
    CHECK(v.shown && nw_input_last().buttons == 0);
    finger(SDL_EVENT_FINGER_UP, 1, NW_TOUCH_R2, 0.0f);
    listen(NW_INPUT_LISTEN_PAD);
    nw_input_poll(true, true);
    finger(SDL_EVENT_FINGER_DOWN, 1, NW_TOUCH_R2, 0.0f);
    CHECK(nw_input_listens());
    finger(SDL_EVENT_FINGER_UP, 1, NW_TOUCH_R2, 0.0f);
    nw_input_poll(true, false);
    finger(SDL_EVENT_FINGER_DOWN, 1, NW_TOUCH_R2, 0.0f);
    CHECK(!nw_input_listens());
    CHECK(poll() == 0);
    nw_touch_enable(false);
    hands_off();
}

static void test_touch_name(void)
{
    if (!hands_on()) {
        return;
    }
    static struct cursor_s cursor;
    static struct nupad_s pad;
    uint32_t taken = 0;
    touch_on();
    button(SDL_GAMEPAD_BUTTON_EAST, true);
    CHECK(touch_reads() == NW_PAD_CIRCLE && !nw_touch_shown());
    button(SDL_GAMEPAD_BUTTON_EAST, false);
    CHECK(touch_reads() == 0);
    Game.language = 0;
    cursor.menu = 2;
    cursor.item_frame = 1;
    nw_nameentry_proc(&cursor, &pad, &taken);
    CHECK(nw_nameentry_wanted() && touch_reads() == 0 && !nw_nameentry_keyboard());
    finger(SDL_EVENT_FINGER_DOWN, 1, NW_TOUCH_R2, 0.0f);
    CHECK(touch_reads() == 0 && nw_nameentry_keyboard());
    finger(SDL_EVENT_FINGER_UP, 1, NW_TOUCH_R2, 0.0f);
    NwTouchView v;
    nw_touch_view(&v);
    CHECK(!v.shown);
    finger(SDL_EVENT_FINGER_DOWN, 1, NW_TOUCH_R2, 0.0f);
    CHECK(touch_reads() == 0 && nw_nameentry_keyboard());
    finger(SDL_EVENT_FINGER_UP, 1, NW_TOUCH_R2, 0.0f);

    cursor.menu = 0;
    nw_nameentry_proc(&cursor, &pad, &taken);
    CHECK(touch_reads() == 0 && !nw_nameentry_wanted());
    nw_touch_view(&v);
    CHECK(v.shown);
    finger(SDL_EVENT_FINGER_DOWN, 1, NW_TOUCH_R2, 0.0f);
    CHECK(touch_reads() == NW_PAD_R2);
    nw_touch_enable(false);
    hands_off();
}

static void test_touch_name_covered(void)
{
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    SDL_Window *window = SDL_Init(SDL_INIT_VIDEO) ? SDL_CreateWindow("test_pad", 64, 64, 0) : NULL;
    CHECK(window != NULL);
    if (!window || !hands_on()) {
        return;
    }
    static struct cursor_s cursor;
    static struct nupad_s pad;
    uint32_t taken = 0;
    touch_on();
    Game.language = 0;
    cursor.menu = 2;
    cursor.item_frame = 1;
    nw_nameentry_proc(&cursor, &pad, &taken);
    nw_input_poll(true, false);
    CHECK(SDL_TextInputActive(window));
    nw_input_poll(true, true);
    CHECK(nw_nameentry_wanted() && !SDL_TextInputActive(window));
    SDL_StartTextInput(window);
    nw_input_poll(true, true);
    CHECK(SDL_TextInputActive(window));
    nw_input_poll(true, false);
    CHECK(SDL_TextInputActive(window));
    cursor.menu = 0;
    nw_nameentry_proc(&cursor, &pad, &taken);
    nw_input_poll(true, false);
    CHECK(!SDL_TextInputActive(window));
    nw_touch_enable(false);
    hands_off();
}

int main(void)
{
    test_shim();
    test_gamepad();
    test_keyboard();
    test_rule();
    test_tap();
    test_released_pad();
    test_listen();
    test_listen_unbound();
    test_listen_trigger();
    test_listen_pad_goes();
    test_listen_prompts();
    test_two_owners();
    test_prompts();
    test_name_entry();
    test_touch_pad();
    test_knock();
    test_touch_name();
    test_touch_name_covered();
    test_only_the_page();
    test_script();
#ifdef __EMSCRIPTEN__
    test_touch();
#endif
    if (failures) {
        fprintf(stderr, "test_pad: %d check(s) failed\n", failures);
        return 1;
    }
    printf("test_pad: all checks passed\n");
    return 0;
}
