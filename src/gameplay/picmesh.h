#ifndef NUWORLD_GAMEPLAY_PICMESH_H
#define NUWORLD_GAMEPLAY_PICMESH_H

#include <stdbool.h>
#include <stdint.h>

#include "gfx/portrait.h"

struct NUHGOBJ_s;
struct nugobj_s;
struct numtl_s;
struct numtx_s;

typedef struct NwPicMesh {
    NwPortraitMesh m;
    const struct numtl_s **mtl;
    uint32_t vcap, tcap, scap, mcap;
    bool failed;
} NwPicMesh;

void nw_pic_free(NwPicMesh *m);
/* The surface's index, -1 if it has none; o may be NULL. */
int nw_pic_surface(NwPicMesh *m, const struct NUHGOBJ_s *o, const struct numtl_s *mtl, bool water);
void nw_pic_rigid(NwPicMesh *m, const struct NUHGOBJ_s *o, struct nugobj_s *gobj, const struct numtx_s *t, bool water);
/* part: the joint it hangs on, NULL for the whole model */
void nw_pic_collect(NwPicMesh *m, struct NUHGOBJ_s *o, const char *part, bool water);

#endif
