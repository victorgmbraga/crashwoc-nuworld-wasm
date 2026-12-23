/* --state-hash: one line of game state hashes per vblank, the same on every machine that plays the same game. */
#ifndef NUWORLD_PORT_STATEHASH_H
#define NUWORLD_PORT_STATEHASH_H

#include <stdbool.h>

/* lines: the most the file gets, 0 for no end. */
bool nw_state_hash_start(const char *path, int lines);
/* Game thread, at each vblank; with --level from the level's arrival. */
void nw_state_hash_vblank(void);
/* Any thread: no file, or it has its lines. */
bool nw_state_hash_done(void);
void nw_state_hash_stop(void);

#endif
