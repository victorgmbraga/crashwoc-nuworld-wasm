#ifndef NUWORLD_GAMEPLAY_HUBROOM_H
#define NUWORLD_GAMEPLAY_HUBROOM_H

#include <stdbool.h>

#include "nu_types.h"
#include "numath/numathtypes.h"

struct numtx_s;

#define NW_HUBROOM_PLATS 5
#define NW_HUBROOM_PLACES 8
#define NW_HUBROOM_RIDES 8
#define NW_HUBROOM_WAY 128
#define NW_HUBROOM_FX 64
#define NW_HUBROOM_GATES 3
#define NW_HUBROOM_ROWS 8
#define NW_HUBROOM_LINE 40

enum {
    NW_HUBROOM_PRI_SOLID = 0x7FF4,
    NW_HUBROOM_PRI_DEPTH,
    NW_HUBROOM_PRI_BLEND,
    NW_HUBROOM_PRI_ADD,
    NW_HUBROOM_PRI_GATE,
};

typedef struct NwHubPose {
    struct nuvec_s pos, look;
} NwHubPose;

typedef struct NwHubPlat {
    char gem[8];
    int solid, wire;
    float radius, height;
} NwHubPlat;

typedef struct NwHubPlace {
    char name[8];
    struct nuvec_s arrive, leave;
    NwHubPose cam[2];
    float side;
} NwHubPlace;

typedef struct NwHubPoint {
    struct nuvec_s top;
    NwHubPose cam;
} NwHubPoint;

typedef struct NwHubRide {
    char name[8];
    int plat, upper, lower;
    int rail;
    int npts;
    NwHubPoint pts[NW_HUBROOM_WAY];
    float duration;
} NwHubRide;

typedef struct NwHubFx {
    char ptl[16];
    struct nuvec_s mid, half;
} NwHubFx;

/* x out through the mouth, y up, z aside */
typedef struct NwHubGate {
    char name[8];
    struct nuvec_s foot;
    float out[2];
    float rgb[3];
    int nrows, nline;
    struct nuvec_s row[NW_HUBROOM_ROWS], line[NW_HUBROOM_LINE];
    bool cross;
    const float (*tip)[3];
} NwHubGate;

typedef struct NwHubRoom {
    struct nuvec_s min, max;
    float radius;
    void *terrain;
    int nplats, nplaces, nrides, nfx, ngates;
    NwHubPlat plat[NW_HUBROOM_PLATS];
    NwHubPlace place[NW_HUBROOM_PLACES];
    NwHubRide ride[NW_HUBROOM_RIDES];
    NwHubFx fx[NW_HUBROOM_FX];
    NwHubGate gate[NW_HUBROOM_GATES];
} NwHubRoom;

const NwHubRoom *nw_hubroom_load(void);
void nw_hubroom_scene(void);
void nw_hubroom_draw(int model, struct numtx_s *mtx);

#endif
