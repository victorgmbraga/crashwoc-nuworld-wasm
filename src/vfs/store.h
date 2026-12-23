/* Where the disc's files are: loose in disc/, packed there (<name>.nwz), or in a disc image that is never copied. */
#ifndef NUWORLD_VFS_STORE_H
#define NUWORLD_VFS_STORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "vfs/manifest.h"
#include "vfs/verify.h"

struct SDL_IOStream;

#define NW_STORE_BLOCK (128u << 10)
#define NW_STORE_PACKED ".nwz"
#define NW_STORE_IMAGE "image:/" /* the root of the image's files, as a mount has them */

/* Any host path; packed files and the image's read as the disc has them, and are read-only. */
struct SDL_IOStream *nw_store_open(const char *path);
/* Free with SDL_free. */
void *nw_store_load(const char *path, size_t *size);

/* The disc is path (.iso, .bin, .cue) from now on, whatever disc/ holds. Its boot ELF is hashed, of the rest only the names
 * and sizes are checked. */
bool nw_store_use_image(const char *path, const NwManifest *const *known);
/* Every stream of it must be closed. */
void nw_store_drop_image(void);
/* NULL without an image. */
const NwManifest *nw_store_image(void);
bool nw_store_verify_image(NwProgressFn progress, void *user);

/* Writes a packed file: every block of NW_STORE_BLOCK bytes deflated by itself, so that a read unpacks no more than it needs.
 *   "NWZ1", u32 block size, u64 size; the blocks; u32 stored size per block. A block that does not shrink is stored as is. */
typedef struct NwPacker NwPacker; /* the threads that deflate, for one file after the other */
NwPacker *nw_packer_create(void);
void nw_packer_destroy(NwPacker *packer);

typedef struct NwPack NwPack;
NwPack *nw_pack_begin(NwPacker *packer, struct SDL_IOStream *out, uint64_t size);
/* Whole blocks, but for the last write. */
bool nw_pack_write(NwPack *p, const void *data, size_t size);
/* Frees p; out stays open. */
bool nw_pack_end(NwPack *p);

#endif
