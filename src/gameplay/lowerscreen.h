#ifndef NUWORLD_GAMEPLAY_LOWERSCREEN_H
#define NUWORLD_GAMEPLAY_LOWERSCREEN_H

#include "frontend/presence.h"
#include "menus/lower.h"

/* Game thread, once a level's models are there. */
void nw_lowerscreen_level(void);
/* Game thread, once its crates are counted. */
void nw_lowerscreen_start(void);
/* Game thread, before the next level loads. */
void nw_lowerscreen_leave(void);
/* Game thread, at each swap after nw_presence_swap. */
void nw_lowerscreen_swap(void);
NwLowerKind nw_lowerscreen_kind(const NwPresenceSnap *s);
void nw_lowerscreen_read(NwLower *l);

#endif
