/* GL 2.1: neighbouring draws of one material as one, their vertices taken to world space here. A draw costs the CPU
 * some 30 us in Mesa's Lima and its kernel driver, and a level has hundreds of small meshes. */
#ifndef NUWORLD_GFX_BATCH21_H
#define NUWORLD_GFX_BATCH21_H

#include "gfx/packet.h"

typedef struct NwBatch {
    uint64_t key;
    uint32_t first, end; /* commands, those between that draw nothing included */
    uint32_t nverts, nidx;
    uint32_t vat, iat;   /* into this packet's buffers */
    unsigned int vao;    /* its own buffers, once a second packet had it unchanged; 0: this packet's */
} NwBatch;

/* Sorts the packet into batches and uploads them; before its first draw. */
void nw_batches_build(const NwPacket *p);
/* The batch command i is in, NULL when it draws on its own. */
const NwBatch *nw_batch_of(uint32_t i);
/* Binds its vertices; the 16-bit indices start at the offset returned. */
const void *nw_batch_bind(const NwBatch *b);
void nw_batches_stats(uint32_t *batches, uint32_t *draws, uint32_t *verts);
/* In a new context: the names are gone. */
void nw_batches_reset(void);

#endif
