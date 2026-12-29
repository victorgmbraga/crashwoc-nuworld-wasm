#ifndef NUWORLD_GFX_LOWERVIEW_H
#define NUWORLD_GFX_LOWERVIEW_H

#include <stdbool.h>
#include <stdint.h>

#include "gfx/portrait.h"
#include "gfx/softpaint.h"
#include "menus/paint.h"

#define NW_LOWER_SIDE 4096

typedef void (*NwLowerShow)(void *user, const NwSoftImage *picture);

void nw_lowerview_start(NwLowerShow show, void *user);
/* Any thread. 0 0: nothing to draw on. */
void nw_lowerview_size(int w, int h);
void nw_lowerview_stop(void);

/* Game thread from here on. */
bool nw_lowerview_wanted(uint32_t *view, float *width);
bool nw_lowerview_used(void);

/* These take the surface and the mesh over; face: a bit for each surface that takes a tone. */
void nw_lowerview_tone(NwTone tone, NwPortraitSurface *s);
void nw_lowerview_letter(uint8_t letter, NwPortraitMesh *m, uint32_t face);
void nw_lowerview_lettered(void);
bool nw_lowerview_has_letters(void);
void nw_lowerview_model(int model, NwPortraitMesh *m, const NwPortraitLook *look, uint32_t dark);
bool nw_lowerview_has_model(int model);

void nw_lowerview_draw(const NwPaint *p);

#endif
