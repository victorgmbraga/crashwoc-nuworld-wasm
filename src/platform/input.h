/* Main thread only. */
#ifndef NUWORLD_PLATFORM_INPUT_H
#define NUWORLD_PLATFORM_INPUT_H

#include <SDL3/SDL.h>

#include "platform/controls.h"
#include "shim/shim.h"

/* Opens the first gamepad that connects; when it goes, the next one still connected. */
void nw_input_event(const SDL_Event *event);
void nw_input_start(void);
void nw_input_poll(bool keyboard, bool covered);
/* Once, after both sticks were pressed or four fingers landed together. */
bool nw_input_knocked(void);
void nw_input_tap(uint16_t buttons);
void nw_input_release(void);
void nw_input_shutdown(void);

#ifdef SDL_PLATFORM_ANDROID
#define NW_INPUT_BACK SDL_SCANCODE_AC_BACK
#else
#define NW_INPUT_BACK SDL_SCANCODE_COUNT
#endif

typedef enum NwInputListen {
    NW_INPUT_LISTEN_OFF,
    NW_INPUT_LISTEN_PAD,
    NW_INPUT_LISTEN_KEYS,
} NwInputListen;

typedef enum NwInputOwner {
    NW_INPUT_OWNER_DEBUG,
    NW_INPUT_OWNER_MENU,
    NW_INPUT_OWNERS
} NwInputOwner;

void nw_input_set_controls(const NwControls *c);
/* The next press is heard instead of played, the game's pad idles until it is let go; the last who asks gets it. */
void nw_input_listen(NwInputOwner who, NwInputListen what);
bool nw_input_listens(void);
/* -1 while listening or not, else (once) what was heard: a source, 0 cancelled. */
int nw_input_heard(NwInputOwner who);
NwPadInput nw_input_last(void);
bool nw_input_has_pad(void);
const char *nw_input_pad_name(void);
const char *nw_input_pad_label(uint16_t source);
NwPromptStyle nw_input_pad_style(void);
NwPromptStyle nw_input_prompt_style(void);

void nw_input_gamepad(SDL_Gamepad *gamepad, const NwControls *c, NwPadInput *in);
/* A stick's keys replace the axis they push. */
void nw_input_keyboard(const bool *keys, const NwControls *c, NwPadInput *in);

#endif
