#ifndef NUWORLD_PORT_FONT3D_H
#define NUWORLD_PORT_FONT3D_H

#include "platform/prompts.h"

#define NW_FONT3D_GREY 5
#define NW_FONT3D_INK 7
#define NW_FONT3D_BLUE 8
#define NW_FONT3D_DIM 9

/* Any thread: the glyphs Text3D draws from its next call; retail's until the first. */
void nw_font3d_prompts(const NwPrompts *p);
/* NuMtlRelease: the icons' materials and textures went with the level's. */
void nw_font3d_release(void);
/* Game thread: restore the returned punctuation state after drawing subtitles. */
bool nw_font3d_subtitle_punctuation(bool enabled);
/* Game thread: the width Text3D lays txt out in, in panel x, with the glyphs its next call draws. */
float nw_font3d_measure(const char *txt, float scalex);
/* the next Text3D's, 0: searched */
void nw_font3d_identity(uint32_t id);

struct nugobj_s;
typedef struct NwFont3DPart {
    struct nugobj_s *gobj;
    float deep;
} NwFont3DPart;

/* Game thread: what Text3D draws for a letter. */
int nw_font3d_parts(char c, NwFont3DPart part[2]);
const uint32_t *nw_font3d_rgb(int colour);

#endif
