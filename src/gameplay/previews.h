#ifndef NUWORLD_GAMEPLAY_PREVIEWS_H
#define NUWORLD_GAMEPLAY_PREVIEWS_H

#include <stdbool.h>

#include "gfx/packet.h"

typedef enum NwPreviewKind { NW_PREVIEW_LEVEL, NW_PREVIEW_ARENA, NW_PREVIEW_FIGHTER, NW_PREVIEW_KINDS } NwPreviewKind;

void nw_previews_init(const char *data_root);
bool nw_previews_is_boss(int level);
/* NULL: no name or no folder */
char *nw_previews_path(int level, NwPreviewKind kind);
/* aspect NULL: the whole picture */
NwGpuTex *nw_previews_decode(const char *path, const int aspect[2], int width, int levels);
void nw_previews_level(void);
void nw_previews_draw(bool on);
void nw_previews_release(void);

#endif
