#include "platform/input.h"

#include "platform/android.h"
#include "platform/prompts.h"
#include "platform/touch.h"
#include "port/font3d.h"
#include "port/nameentry.h"
#ifdef __EMSCRIPTEN__
#include "web/web.h"
#endif

static const uint16_t nw_input_bits[NW_CONTROL_BUTTONS] = {
    NW_PAD_CROSS, NW_PAD_CIRCLE, NW_PAD_SQUARE, NW_PAD_TRIANGLE, NW_PAD_L1,     NW_PAD_R1,   NW_PAD_L2,   NW_PAD_R2,
    NW_PAD_L3,    NW_PAD_R3,     NW_PAD_SELECT, NW_PAD_START,    NW_PAD_UP,     NW_PAD_DOWN, NW_PAD_LEFT, NW_PAD_RIGHT,
};

/* A trigger's travel that a listen hears. */
#define NW_INPUT_TRIGGER_HEARD 16384
/* How long one rumble call lasts; the poll renews it while the motors run. */
#define NW_INPUT_RUMBLE_MS 250
/* A stick's travel off centre that makes the gamepad the device used last. */
#define NW_INPUT_STICK_USED 0x40
#define NW_INPUT_TAP_MS 500
#define NW_INPUT_IDLE { 0, 0x80, 0x80, 0x80, 0x80, 0, 0 }

static SDL_Gamepad *nw_input_pad;
static NwControls nw_input_controls;
static NwInputListen nw_input_listening;
static NwInputOwner nw_input_owner;
static int nw_input_heard_source[NW_INPUT_OWNERS] = { -1, -1 };
static bool nw_input_trigger_held[SDL_GAMEPAD_AXIS_COUNT]; /* since before the listen */
static struct {
    bool on;
    NwInputListen from;
    uint16_t source;
} nw_input_silent;
static NwPadInput nw_input_sent = NW_INPUT_IDLE;
static bool nw_input_keys_used;
static SDL_Window *nw_input_typing;  /* the window SDL's text input runs on for the name entry, NULL when off */
static bool nw_input_naming;         /* a name entry was open at the last poll */
static bool nw_input_keyboard_on = true; /* the last poll's keyboard: false while the debug UI has it */
static int nw_input_deck = -1;
static NwPromptStyle nw_input_style;
static struct {
    uint16_t low, high;
    uint64_t at;
} nw_input_rumbling;
static struct {
    uint16_t buttons;
    bool sent;
    unsigned reads;
    uint64_t at;
} nw_input_tapped;
static bool nw_input_released;
static bool nw_input_screen_keys;
static bool nw_input_knock;
static int nw_input_sticks_held;
static bool nw_input_covered;

/* -32768..32767 as 0x00..0xFF, 0 as 0x80. */
static uint8_t nw_input_axis(int v)
{
    return (uint8_t)((v + 32768) >> 8);
}

static void nw_input_stick(SDL_Gamepad *gamepad, SDL_GamepadAxis x, int deadzone, uint8_t *px, uint8_t *py)
{
    int ix = SDL_GetGamepadAxis(gamepad, x), iy = SDL_GetGamepadAxis(gamepad, (SDL_GamepadAxis)(x + 1));
    if (deadzone > 0) {
        float fx = (float)ix / 32767.0f, fy = (float)iy / 32767.0f, r = SDL_sqrtf(fx * fx + fy * fy);
        float dz = (float)deadzone / 100.0f, k = r > dz ? (r - dz) / (1.0f - dz) / r : 0.0f;
        ix = (int)SDL_lroundf(SDL_clamp(fx * k, -1.0f, 1.0f) * 32767.0f);
        iy = (int)SDL_lroundf(SDL_clamp(fy * k, -1.0f, 1.0f) * 32767.0f);
    }
    *px = nw_input_axis(ix);
    *py = nw_input_axis(iy);
}

/* 0..32767 as 0x00..0xFF. */
static uint8_t nw_input_trigger(SDL_Gamepad *gamepad, SDL_GamepadAxis axis)
{
    int v = SDL_GetGamepadAxis(gamepad, axis);
    return (uint8_t)(v > 0 ? v >> 7 : 0);
}

static uint8_t nw_input_source(SDL_Gamepad *gamepad, uint16_t source)
{
    if (source >= NW_CONTROL_TRIGGER) {
        return nw_input_trigger(gamepad, (SDL_GamepadAxis)(source - NW_CONTROL_TRIGGER));
    }
    return source && SDL_GetGamepadButton(gamepad, (SDL_GamepadButton)(source - 1)) ? 0xFF : 0x00;
}

static bool nw_input_pressed(const NwControls *c, uint8_t v)
{
    return v && v >= (c->trigger_press * 0xFF + 50) / 100;
}

void nw_input_gamepad(SDL_Gamepad *gamepad, const NwControls *c, NwPadInput *in)
{
    in->buttons = 0;
    for (int i = 0; i < NW_CONTROL_BUTTONS; i++) {
        uint8_t most = 0;
        for (int j = 0; j < NW_CONTROL_BINDS; j++) {
            uint8_t v = nw_input_source(gamepad, c->pad[i][j]);
            most = v > most ? v : most;
        }
        if (nw_input_pressed(c, most)) {
            in->buttons |= nw_input_bits[i];
        }
        if (nw_input_bits[i] == NW_PAD_L2) {
            in->l2 = most;
        } else if (nw_input_bits[i] == NW_PAD_R2) {
            in->r2 = most;
        }
    }
    nw_input_stick(gamepad, SDL_GAMEPAD_AXIS_LEFTX, c->left_deadzone, &in->lx, &in->ly);
    nw_input_stick(gamepad, SDL_GAMEPAD_AXIS_RIGHTX, c->right_deadzone, &in->rx, &in->ry);
}

/* -1, 0 or 1 as 0x00, keep or 0xFF. */
static void nw_input_key_axis(int dir, uint8_t *axis)
{
    if (dir) {
        *axis = dir > 0 ? 0xFF : 0x00;
    }
}

void nw_input_keyboard(const bool *keys, const NwControls *c, NwPadInput *in)
{
    bool held[NW_CONTROL_TARGETS];
    for (int i = 0; i < NW_CONTROL_TARGETS; i++) {
        held[i] = false;
        for (int j = 0; j < NW_CONTROL_BINDS; j++) {
            uint16_t key = c->keys[i][j];
            held[i] = held[i] || (key && key < SDL_SCANCODE_COUNT && keys[key]);
        }
        if (held[i] && i < NW_CONTROL_BUTTONS) {
            in->buttons |= nw_input_bits[i];
        }
    }
    if (in->buttons & NW_PAD_L2) {
        in->l2 = 0xFF;
    }
    if (in->buttons & NW_PAD_R2) {
        in->r2 = 0xFF;
    }
    const bool *stick = held + NW_CONTROL_STICKS; /* up, down, left, right */
    nw_input_key_axis(stick[3] - stick[2], &in->lx);
    nw_input_key_axis(stick[1] - stick[0], &in->ly);
    nw_input_key_axis(stick[7] - stick[6], &in->rx);
    nw_input_key_axis(stick[5] - stick[4], &in->ry);
}

static void nw_input_open_next(void)
{
    int count = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&count);
    for (int i = 0; ids && i < count && !nw_input_pad; i++) {
        nw_input_pad = SDL_OpenGamepad(ids[i]);
    }
    SDL_free(ids);
}

void nw_input_start(void)
{
    nw_input_open_next();
    nw_touch_show(!nw_input_pad);
}

void nw_input_set_controls(const NwControls *c)
{
    nw_input_controls = *c;
}

static bool nw_input_held(NwInputListen from, uint16_t source)
{
    if (from == NW_INPUT_LISTEN_KEYS) {
        return SDL_GetKeyboardState(NULL)[source];
    }
    return from == NW_INPUT_LISTEN_PAD && nw_input_pad &&
           nw_input_pressed(&nw_input_controls, nw_input_source(nw_input_pad, source));
}

static void nw_input_end(int heard, NwInputListen from, uint16_t source)
{
    nw_input_listening = NW_INPUT_LISTEN_OFF;
    nw_input_heard_source[nw_input_owner] = heard;
    nw_input_silent.on = true;
    nw_input_silent.from = from;
    nw_input_silent.source = source;
}

void nw_input_listen(NwInputOwner who, NwInputListen what)
{
    if (nw_input_listening && (what || nw_input_owner == who)) {
        nw_input_end(0, NW_INPUT_LISTEN_OFF, 0);
    }
    nw_input_heard_source[who] = -1;
    if (what) {
        nw_touch_drop();
        nw_input_owner = who;
        nw_input_listening = what;
        for (int i = SDL_GAMEPAD_AXIS_LEFT_TRIGGER; i <= SDL_GAMEPAD_AXIS_RIGHT_TRIGGER; i++) {
            nw_input_trigger_held[i] = nw_input_held(NW_INPUT_LISTEN_PAD, (uint16_t)(NW_CONTROL_TRIGGER + i));
        }
    }
}

bool nw_input_listens(void)
{
    return nw_input_listening != NW_INPUT_LISTEN_OFF;
}

int nw_input_heard(NwInputOwner who)
{
    int heard = nw_input_heard_source[who];
    nw_input_heard_source[who] = -1;
    return heard;
}

NwPadInput nw_input_last(void)
{
    return nw_input_sent;
}

bool nw_input_has_pad(void)
{
    return nw_input_pad != NULL;
}

const char *nw_input_pad_name(void)
{
    return nw_input_pad ? SDL_GetGamepadName(nw_input_pad) : NULL;
}

const char *nw_input_pad_label(uint16_t source)
{
    static const char *const faces[] = { NULL, "A", "B", "X", "Y", "Cross", "Circle", "Square", "Triangle" };
    if (nw_input_pad && source >= 1 && source <= 4) {
        SDL_GamepadButtonLabel label = SDL_GetGamepadButtonLabel(nw_input_pad, (SDL_GamepadButton)(source - 1));
        if (label > SDL_GAMEPAD_BUTTON_LABEL_UNKNOWN && (size_t)label < SDL_arraysize(faces)) {
            return faces[label];
        }
    }
    return nw_controls_pad_label(source);
}

static bool nw_input_leaves(SDL_Scancode key)
{
    return key == SDL_SCANCODE_ESCAPE || key == NW_INPUT_BACK;
}

/* Print Screen only ever taps: bound it would never press. */
static void nw_input_hear(const SDL_Event *event)
{
    const SDL_JoystickID pad = nw_input_pad ? SDL_GetGamepadID(nw_input_pad) : 0;
    NwInputListen from = NW_INPUT_LISTEN_OFF;
    uint16_t source = 0;
    if (event->type == SDL_EVENT_KEY_DOWN && !event->key.repeat) {
        const SDL_Scancode key = event->key.scancode;
        const bool ours = key >= SDL_SCANCODE_F1 && key <= SDL_SCANCODE_F12;
        if (nw_input_leaves(key) || (nw_input_listening == NW_INPUT_LISTEN_KEYS && !ours &&
                                     key > SDL_SCANCODE_UNKNOWN && key < SDL_SCANCODE_COUNT)) {
            from = NW_INPUT_LISTEN_KEYS;
            source = (uint16_t)key;
        }
    } else if (event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event->gbutton.which == pad) {
        from = NW_INPUT_LISTEN_PAD;
        source = (uint16_t)(1 + event->gbutton.button);
    } else if (event->type == SDL_EVENT_GAMEPAD_AXIS_MOTION && event->gaxis.which == pad &&
               (event->gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER ||
                event->gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)) {
        const uint16_t trigger = (uint16_t)(NW_CONTROL_TRIGGER + event->gaxis.axis);
        const bool held = nw_input_held(NW_INPUT_LISTEN_PAD, trigger);
        if (held && !nw_input_trigger_held[event->gaxis.axis] && event->gaxis.value >= NW_INPUT_TRIGGER_HEARD) {
            from = NW_INPUT_LISTEN_PAD;
            source = trigger;
        }
        nw_input_trigger_held[event->gaxis.axis] &= held;
    }
    const bool cancel = from != nw_input_listening || (from == NW_INPUT_LISTEN_KEYS && nw_input_leaves(source));
    if (from && (cancel || nw_input_held(from, source))) {
        nw_input_end(cancel ? 0 : source, from, source);
    }
}

/* Any key makes the keyboard the device used last. */
static void nw_input_type(const SDL_Event *event)
{
    if (event->type == SDL_EVENT_TEXT_INPUT) {
        for (const char *t = event->text.text; *t; t++) {
            nw_nameentry_type((unsigned char)*t);
        }
    } else if (event->type == SDL_EVENT_KEY_DOWN && event->key.scancode != NW_INPUT_BACK) {
        SDL_Scancode key = event->key.scancode;
        if (key == SDL_SCANCODE_BACKSPACE) {
            nw_nameentry_type(NW_NAMEENTRY_BACK);
        } else if ((key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_KP_ENTER) && !event->key.repeat) {
            nw_nameentry_type(NW_NAMEENTRY_DONE);
        } else if (key == SDL_SCANCODE_ESCAPE && !event->key.repeat) {
            nw_nameentry_type(NW_NAMEENTRY_QUIT);
        }
    } else {
        return;
    }
    nw_nameentry_set_keyboard(true);
    nw_input_keys_used = !nw_touch_shown();
}

static void nw_input_set_screen_keys(bool on)
{
#ifdef SDL_PLATFORM_ANDROID
    if (nw_input_typing && nw_input_screen_keys != on) {
        SDL_StopTextInput(nw_input_typing);
        nw_input_typing = NULL;
    }
    SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, on ? "1" : "0");
#endif
    nw_input_screen_keys = on;
}

static void nw_input_start_text(SDL_Window *window)
{
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetNumberProperty(props, SDL_PROP_TEXTINPUT_CAPITALIZATION_NUMBER, SDL_CAPITALIZE_LETTERS);
    SDL_SetBooleanProperty(props, SDL_PROP_TEXTINPUT_AUTOCORRECT_BOOLEAN, false);
    SDL_StartTextInputWithProperties(window, props);
    SDL_DestroyProperties(props);
}

static void nw_input_android(const SDL_Event *event)
{
#ifdef SDL_PLATFORM_ANDROID
    if (event->type == SDL_EVENT_SCREEN_KEYBOARD_HIDDEN && nw_input_screen_keys && nw_input_naming) {
        nw_input_set_screen_keys(false);
        nw_nameentry_set_keyboard(false);
    } else if (event->type == SDL_EVENT_WINDOW_FOCUS_LOST) {
        nw_input_release();
    }
#else
    (void)event;
#endif
}

static void nw_input_touch(const SDL_Event *event)
{
    const SDL_TouchFingerEvent *f = &event->tfinger;
    if (event->type == SDL_EVENT_FINGER_DOWN) {
        nw_input_keys_used = false;
        if (nw_input_listening && !nw_input_covered) {
            nw_input_end(0, NW_INPUT_LISTEN_OFF, 0);
        } else if (!nw_touch_down(f->fingerID, f->x, f->y) && nw_input_naming) {
            nw_input_set_screen_keys(true);
            nw_nameentry_set_keyboard(true);
        }
        nw_input_knock |= nw_touch_knocked();
    } else if (event->type == SDL_EVENT_FINGER_MOTION) {
        nw_touch_move(f->fingerID, f->x, f->y);
    } else if (event->type == SDL_EVENT_FINGER_UP || event->type == SDL_EVENT_FINGER_CANCELED) {
        nw_touch_up(f->fingerID);
    }
}

static void nw_input_sticks(const SDL_Event *event)
{
    const SDL_GamepadButtonEvent *b = &event->gbutton;
    const int bit = b->button == SDL_GAMEPAD_BUTTON_LEFT_STICK    ? 1
                    : b->button == SDL_GAMEPAD_BUTTON_RIGHT_STICK ? 2
                                                                  : 0;
    if (event->type == SDL_EVENT_GAMEPAD_BUTTON_UP || nw_input_listening) {
        nw_input_sticks_held &= ~bit;
    } else if (event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        nw_input_sticks_held |= bit;
        if (bit && nw_input_sticks_held == 3) {
            nw_input_sticks_held = 0;
            nw_input_knock = true;
        }
    }
}

bool nw_input_knocked(void)
{
    const bool was = nw_input_knock;
    nw_input_knock = false;
    return was;
}

/* Restarted if the debug UI stopped it; opening hides the letter table if the keyboard was used last. */
static void nw_input_text(bool wanted)
{
    SDL_Window *window = wanted ? SDL_GetKeyboardFocus() : NULL;
    if (wanted && !nw_input_naming) { /* opening: the device used last decides, then each use */
        nw_nameentry_set_keyboard(nw_input_keys_used || nw_touch_shown() || !nw_input_pad);
        nw_input_set_screen_keys(nw_touch_shown() || !nw_input_pad);
    }
    nw_input_naming = wanted;
#ifdef SDL_PLATFORM_ANDROID
    if (window && nw_input_typing == window && nw_input_screen_keys && !SDL_TextInputActive(window)) {
        nw_input_set_screen_keys(false);
        nw_nameentry_set_keyboard(false);
    }
#endif
    if (nw_input_typing && nw_input_typing != window) {
        SDL_StopTextInput(nw_input_typing);
    }
    if (window && !SDL_TextInputActive(window)) {
        nw_input_start_text(window);
    }
    nw_input_typing = window;
}

void nw_input_event(const SDL_Event *event)
{
    nw_input_sticks(event);
    if (nw_input_listening) {
        nw_input_hear(event);
    }
    if (nw_input_typing && nw_input_keyboard_on && !nw_input_listening) {
        nw_input_type(event);
    }
    nw_input_android(event);
    if (nw_touch_enabled()) {
        nw_input_touch(event);
    }
    if (event->type == SDL_EVENT_GAMEPAD_ADDED && !nw_input_pad) {
        nw_input_pad = SDL_OpenGamepad(event->gdevice.which);
        nw_touch_show(!nw_input_pad);
    } else if (event->type == SDL_EVENT_GAMEPAD_REMOVED && nw_input_pad &&
               SDL_GetGamepadID(nw_input_pad) == event->gdevice.which) {
        SDL_CloseGamepad(nw_input_pad);
        nw_input_pad = NULL;
        nw_input_rumbling.low = nw_input_rumbling.high = 0;
        if (nw_input_listening == NW_INPUT_LISTEN_PAD) {
            nw_input_end(0, NW_INPUT_LISTEN_OFF, 0);
        } else if (nw_input_silent.from == NW_INPUT_LISTEN_PAD) {
            nw_input_silent.from = NW_INPUT_LISTEN_OFF;
        }
        nw_input_open_next();
        nw_touch_show(!nw_input_pad);
    }
}

static void nw_input_vibrate(uint16_t low, uint16_t high)
{
#ifdef SDL_PLATFORM_ANDROID
    nw_android_vibrate((SDL_max(low, high / 2) + 0x100) / 0x101, NW_INPUT_RUMBLE_MS);
#else
    (void)low;
    (void)high;
#endif
}

/* The pad's motors on the gamepad: the big one is the low frequency rumble, the small one the high. */
static void nw_input_rumble(void)
{
    uint8_t small, big;
    nw_pad_motors(&small, &big);
    uint16_t low = (uint16_t)(big * 0x101 * nw_input_controls.rumble / 100);
    uint16_t high = (uint16_t)(small ? 0xFFFF * nw_input_controls.rumble / 100 : 0);
    uint64_t now = SDL_GetTicks();
    if (low != nw_input_rumbling.low || high != nw_input_rumbling.high ||
        ((low || high) && now - nw_input_rumbling.at >= NW_INPUT_RUMBLE_MS / 2)) {
        if (nw_touch_shown()) {
            nw_input_vibrate(low, high);
        } else {
            SDL_RumbleGamepad(nw_input_pad, low, high, NW_INPUT_RUMBLE_MS);
        }
        nw_input_rumbling.low = low;
        nw_input_rumbling.high = high;
        nw_input_rumbling.at = now;
    }
}

static bool nw_input_stick_used(uint8_t axis)
{
    return axis < 0x80 - NW_INPUT_STICK_USED || axis > 0x80 + NW_INPUT_STICK_USED;
}

NwPromptStyle nw_input_prompt_style(void)
{
    return nw_input_style;
}

static NwPromptStyle nw_input_style_of(NwPromptStyle style, bool keyboard, bool touch)
{
    if (nw_input_deck < 0) {
        nw_input_deck = nw_prompts_on_deck();
    }
    NwPromptDevice d = { keyboard, SDL_GAMEPAD_TYPE_UNKNOWN, 0, 0, nw_input_deck, touch };
    if (nw_input_pad) {
        d.type = SDL_GetGamepadType(nw_input_pad);
        d.vendor = SDL_GetGamepadVendor(nw_input_pad);
        d.product = SDL_GetGamepadProduct(nw_input_pad);
    }
    return nw_prompts_style(style, &d);
}

NwPromptStyle nw_input_pad_style(void)
{
    const NwPromptStyle style = nw_input_controls.prompts;
    return nw_input_style_of(style == NW_PROMPTS_KEYBOARD ? NW_PROMPTS_AUTO : style, false,
                             nw_touch_shown() && !nw_input_pad);
}

static void nw_input_prompts(void)
{
    NwPrompts p;
    const bool touch = nw_touch_shown();
    NwControls c = nw_input_controls;
    if (touch) {
        nw_controls_defaults(&c);
    }
    nw_input_style = nw_input_style_of(nw_input_controls.prompts, nw_input_keys_used || !nw_input_pad, touch);
    nw_prompts_build(nw_input_style, &c, &p);
    nw_font3d_prompts(&p);
}

static bool nw_input_silence(void)
{
    if (nw_input_silent.on) {
        NwPadInput in = NW_INPUT_IDLE;
        if (nw_input_pad) {
            nw_input_gamepad(nw_input_pad, &nw_input_controls, &in);
        }
        nw_input_keyboard(SDL_GetKeyboardState(NULL), &nw_input_controls, &in);
        nw_input_silent.on = in.buttons || nw_input_held(nw_input_silent.from, nw_input_silent.source);
    }
    return nw_input_silent.on;
}

void nw_input_tap(uint16_t buttons)
{
    SDL_zero(nw_input_tapped);
    nw_input_tapped.buttons = buttons;
    nw_input_tapped.at = SDL_GetTicks();
}

void nw_input_release(void)
{
    nw_input_sent = (NwPadInput)NW_INPUT_IDLE;
    nw_pad_set(&nw_input_sent);
    nw_input_tapped.buttons = 0;
    nw_input_released = true;
    nw_input_sticks_held = 0;
    nw_touch_drop();
    nw_touch_leave();
}

static void nw_input_restart(void)
{
    nw_input_released = false;
    SDL_ResetKeyboard();
    if (nw_input_pad) {
        const SDL_JoystickID pad = SDL_GetGamepadID(nw_input_pad);
        SDL_CloseGamepad(nw_input_pad);
        nw_input_rumbling.low = nw_input_rumbling.high = 0;
        nw_input_pad = SDL_OpenGamepad(pad);
        nw_input_open_next();
    }
}

static void nw_input_play_tap(NwPadInput *in)
{
    if (nw_input_tapped.sent && nw_pad_reads() != nw_input_tapped.reads) {
        nw_input_tapped.buttons = 0;
    }
    if (SDL_GetTicks() - nw_input_tapped.at >= NW_INPUT_TAP_MS) {
        nw_input_tapped.buttons = 0;
    }
    in->buttons |= nw_input_tapped.buttons;
}

void nw_input_poll(bool keyboard, bool covered)
{
    NwPadInput in = NW_INPUT_IDLE;
    if (nw_input_released) {
        nw_input_restart();
    }
    bool naming = nw_nameentry_wanted();
    nw_nameentry_set_pad(nw_input_pad != NULL);
    nw_input_covered = covered && nw_touch_enabled();
    nw_input_text(naming && keyboard && !nw_input_covered);
    if (covered && !nw_input_screen_keys) {
        nw_input_set_screen_keys(true);
    }
    nw_touch_cover(covered || (nw_input_naming && nw_input_screen_keys));
    nw_input_keyboard_on = keyboard;
    const bool idle = nw_input_listening || nw_input_silence();
    if (nw_input_pad && !idle) {
        nw_input_gamepad(nw_input_pad, &nw_input_controls, &in);
        if (in.buttons || in.l2 || in.r2 || nw_input_stick_used(in.lx) || nw_input_stick_used(in.ly) ||
            nw_input_stick_used(in.rx) || nw_input_stick_used(in.ry)) {
            nw_input_keys_used = false;
            nw_touch_show(false);
            nw_nameentry_set_keyboard(false);
            nw_input_set_screen_keys(covered);
        }
    }
    if (keyboard && !naming && !idle) { /* typing a name, the keyboard is no pad */
        NwPadInput pad = in;
        nw_input_keyboard(SDL_GetKeyboardState(NULL), &nw_input_controls, &in);
        if (SDL_memcmp(&pad, &in, sizeof(in)) != 0) {
            nw_input_keys_used = true;
            nw_touch_show(false);
        }
    }
#ifdef __EMSCRIPTEN__
    nw_web_touch(&in);
#endif
    if (!idle) {
        nw_touch_read(&in, nw_pad_reads());
    }
    nw_input_prompts();
    nw_input_play_tap(&in);
    nw_input_sent = in;
    nw_pad_set(&in);
    if (!idle) {
        nw_touch_sent(nw_pad_reads());
    }
    if (nw_input_tapped.buttons && !nw_input_tapped.sent) {
        nw_input_tapped.sent = true;
        nw_input_tapped.reads = nw_pad_reads();
    }
    if (nw_input_pad || nw_touch_shown()) {
        nw_input_rumble();
    }
}

void nw_input_shutdown(void)
{
    nw_input_text(false);
    if (nw_input_pad) {
        SDL_CloseGamepad(nw_input_pad);
        nw_input_pad = NULL;
    }
}
