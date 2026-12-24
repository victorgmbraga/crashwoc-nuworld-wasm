/* GL 2.1: neighbouring draws of one material as one, their vertices taken to world space here. A draw costs the CPU
 * some 30 us in Mesa's Lima and its kernel driver, and a level has hundreds of small meshes. */
#ifndef NUWORLD_GFX_BATCH21_H
#define NUWORLD_GFX_BATCH21_H

#include "gfx/packet.h"

typedef struct NwBatch {
    uint64_t key;
    uint32_t first, end; /* commands, those between that draw nothing included */
    uint32_t nverts, nidx;
    uint32_t vat, iat;   /* into its buffers */
    unsigned int vao;    /* a segment's, once a second packet had it unchanged; else this packet's */
    uint32_t fv, fi;     /* where it is made */
    float box[2][3];     /* the least and the most of its vertices */
    uint8_t alpha_min;   /* of their colours */
    bool keep;           /* it is made to go into a segment */
    struct NwKept *slot;
} NwBatch;

/* Sorts the packet into batches and uploads them; before its first draw. */
void nw_batches_build(const NwPacket *p);
/* The batch command i is in, NULL when it draws on its own. */
const NwBatch *nw_batch_of(uint32_t i);
void nw_batch_draw(const NwBatch *b);
/* A mesh that is drawn on its own, from one buffer with the others of its kind; false: it has no room there. */
bool nw_batch_mesh_draw(NwGpuMesh *mesh);
/* Only puts it there, which tells its box and least alpha. */
bool nw_batch_mesh_put(NwGpuMesh *mesh);
/* A skin's triangles, its vertices from base on in the buffer that vao has. */
bool nw_batch_skin_draw(NwGpuSkin *skin, uint32_t base);
/* The vertex array for it, bound: its buffer is pose_vbo. */
void nw_batch_skin_bind(unsigned int pose_vbo);
/* To compare: 1 draws no batch, 2 none of lit meshes. NW_SEM_LOTES sets it. */
extern int nw_batches_off;
void nw_batches_stats(uint32_t *batches, uint32_t *draws, uint32_t *verts);
/* In a new context: the names are gone. */
void nw_batches_reset(void);

#endif
