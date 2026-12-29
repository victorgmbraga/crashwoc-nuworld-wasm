#ifndef NUWORLD_GAMEPLAY_HUBPATH_H
#define NUWORLD_GAMEPLAY_HUBPATH_H

#include <stdbool.h>

struct cammtx_s;
struct obj_s;
struct NwHubGemData;

bool nw_hubpath_level(const struct NwHubGemData *d);
void nw_hubpath_close(void);
bool nw_hubpath_here(void);
bool nw_hubpath_below(void);
bool nw_hubpath_near(void);
void nw_hubpath_draw(void);
void nw_hubpath_collide(struct obj_s *obj);
bool nw_hubpath_camera(struct cammtx_s *cam);

#endif
