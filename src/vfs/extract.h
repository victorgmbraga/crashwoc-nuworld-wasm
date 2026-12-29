#ifndef NUWORLD_VFS_EXTRACT_H
#define NUWORLD_VFS_EXTRACT_H

#include <stdbool.h>

#include "vfs/disc.h"
#include "vfs/iso9660.h"
#include "vfs/manifest.h"
#include "vfs/verify.h"

#define NW_DISC_DIR "disc"
#define NW_DISC_STAMP ".nuworld-disc"

/* For file systems that rename no folder (a browser's): the next extractions fill disc/ itself, its stamp last. */
void nw_extract_in_place(bool on);

/* The next extractions pack the files (vfs/store.h): about a fifth smaller, read as before. */
void nw_extract_packed(bool on);

/* The next extractions keep files whose contents are wrong, with a warning in the log. A wrong ELF, name or size is
 * refused all the same. */
void nw_extract_damaged(bool on);

/* An existing disc/ is only replaced on success, unless in place; a failure leaves no disc.partial/. */
const NwManifest *nw_extract_disc(NwDisc *disc, const NwIso *iso, const NwManifest *const *known, const char *root,
                                  NwProgressFn progress, void *user);

const NwManifest *nw_extract_current(NwDisc *disc, const NwIso *iso, const NwManifest *const *known, const char *root,
                                     NwProgressFn progress, void *user);

/* These three answer for the image in use (nw_store_use_image), if there is one.
 * Only checks the stamp; nothing is hashed. */
bool nw_extract_has_disc(const char *root);

/* The disc the stamp names; an old stamp without a name is known[0], PAL. */
const NwManifest *nw_extract_manifest(const char *root, const NwManifest *const *known);

bool nw_extract_verify(const char *root, const NwManifest *m, NwProgressFn progress, void *user);

#endif
