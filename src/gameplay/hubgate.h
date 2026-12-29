#ifndef NUWORLD_GAMEPLAY_HUBGATE_H
#define NUWORLD_GAMEPLAY_HUBGATE_H

#include <stdbool.h>

#include "gameplay/hubroom.h"

struct creature_s;

void nw_hubgate_level(void);
void nw_hubgate_start(const NwHubGate *gates, int n, int open, float range);
void nw_hubgate_stop(void);
void nw_hubgate_select(struct creature_s *c);
bool nw_hubgate_near(void);
void nw_hubgate_draw(void);
void nw_hubgate_rooms_select(struct creature_s *c, struct nuvec_s was);
void nw_hubgate_rooms_hide(void);
void nw_hubgate_rooms_draw(void);

#endif
