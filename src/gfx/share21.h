/* GL 2.1: the vertices that the processor makes for a frame, made by the renderer's thread and one more together. */
#ifndef NUWORLD_GFX_SHARE21_H
#define NUWORLD_GFX_SHARE21_H

#include <stdint.h>

#define NW_SHARE_JOBS 1024

/* Adds do(ctx, i) to those of the next nw_share_run; they may run at the same time, in any order. */
void nw_share_add(void (*run)(const void *ctx, uint32_t i), const void *ctx, uint32_t i);
/* Returns when all have been done. */
void nw_share_run(void);

#endif
