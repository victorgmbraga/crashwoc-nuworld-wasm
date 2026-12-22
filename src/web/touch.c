#include "web/web.h"

#include <emscripten.h>

#include <SDL3/SDL.h>

#include "shim/shim.h"

/* Written by the page's thread, read by the game's. */
static struct {
    SDL_AtomicInt buttons;
    SDL_AtomicInt stick;
} nw_touch;

void nw_web_touch(NwPadInput *in)
{
    int buttons = SDL_GetAtomicInt(&nw_touch.buttons), stick = SDL_GetAtomicInt(&nw_touch.stick);
    in->buttons |= (uint16_t)buttons;
    if (stick) {
        in->lx = (uint8_t)(stick & 0xFF);
        in->ly = (uint8_t)(stick >> 8 & 0xFF);
    }
}

/* buttons: the pad's bits. stick: x | y << 8 | 0x10000, 0 when let go. */
EMSCRIPTEN_KEEPALIVE void nw_web_set_touch(int buttons, int stick)
{
    SDL_SetAtomicInt(&nw_touch.buttons, buttons);
    SDL_SetAtomicInt(&nw_touch.stick, stick);
}
