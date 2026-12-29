#ifndef NUWORLD_GAMEPLAY_MENUPAINT_H
#define NUWORLD_GAMEPLAY_MENUPAINT_H

#include "menus/paint.h"

float nw_menupaint_width(void);
float nw_menupaint_letters(const char *text, bool raw);
void nw_menupaint(const NwPaint *p, uint32_t tick, float behind, float front);
void nw_menupaint_release(void);
uint32_t nw_menupaint_unlit(int model);
/* pixels across a GS pixel, any thread */
void nw_menupaint_scale(int scale);

#endif
