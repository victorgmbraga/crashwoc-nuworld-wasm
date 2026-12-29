#ifndef NUWORLD_GAMEPLAY_HUBDISC_H
#define NUWORLD_GAMEPLAY_HUBDISC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct NwHubVert {
    float pos[3];
    int16_t tex[2];
    uint8_t col[4];
} NwHubVert;

typedef struct NwHubPixels {
    uint32_t w, h;
    uint8_t *rgba;
} NwHubPixels;

typedef struct NwHubPart {
    bool character;
    char file[40], name[16];
    uint32_t nobjects;
    const uint8_t *objects;
} NwHubPart;

bool nw_hubdisc_open(const NwHubPart *parts, uint32_t count);
const NwHubVert *nw_hubdisc_verts(uint32_t part, uint32_t *count);
const NwHubPixels *nw_hubdisc_pixels(uint32_t part, uint32_t material);
void nw_hubdisc_close(void);

#endif
