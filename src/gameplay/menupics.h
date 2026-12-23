#ifndef NUWORLD_GAMEPLAY_MENUPICS_H
#define NUWORLD_GAMEPLAY_MENUPICS_H

#include "menus/paint.h"

#define NW_MENUPICS 12

typedef struct NwMenuPic {
    int tid, width, height;
} NwMenuPic;

void nw_menupics_want(const NwPaint *p);
void nw_menupics_retry(void);
uint64_t nw_menupics_ready(void);
bool nw_menupics_get(int picture, NwMenuPic *pic);
void nw_menupics_release(void);

#endif
