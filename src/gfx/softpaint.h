#ifndef NUWORLD_GFX_SOFTPAINT_H
#define NUWORLD_GFX_SOFTPAINT_H

#include <stdbool.h>
#include <stdint.h>

/* rgba: premultiplied */
typedef struct NwSoftImage {
    uint8_t *rgba;
    int w, h;
} NwSoftImage;

bool nw_soft_make(NwSoftImage *i, int w, int h);
void nw_soft_free(NwSoftImage *i);
/* rgba: top left, top right, bottom left, bottom right, straight alpha */
void nw_soft_rect(NwSoftImage *to, float x, float y, float w, float h, const uint32_t rgba[4]);
void nw_soft_draw(NwSoftImage *to, const NwSoftImage *from, float x, float y, float w, float h);

#endif
