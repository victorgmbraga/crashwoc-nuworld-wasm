#include "vfs/store.h"

#include <SDL3/SDL.h>
#include <miniz.h>

#include "vfs/disc.h"
#include "vfs/iso9660.h"

#define NW_PACK_HEADER 16
#define NW_PACK_LEVEL 6
#define NW_PACK_BATCH 8 /* blocks deflated at once */
#define NW_PACK_HELPERS 3
#define NW_BLOCKS_KEPT 4 /* music reads two streams of SFX.DAT in turn, voices a third */

/* A read-only stream over something that comes in blocks. */
typedef struct NwBlocks {
    bool (*fill)(void *source, uint32_t block, uint8_t *dst, size_t size);
    void (*close)(void *source);
    void *source;
    uint64_t at, size;
    struct {
        uint8_t *data;
        uint32_t block;
        uint32_t used; /* 0: empty */
    } kept[NW_BLOCKS_KEPT];
    uint32_t clock;
} NwBlocks;

static Sint64 SDLCALL nw_blocks_size(void *user)
{
    return (Sint64)((NwBlocks *)user)->size;
}

static Sint64 SDLCALL nw_blocks_seek(void *user, Sint64 offset, SDL_IOWhence whence)
{
    NwBlocks *b = user;
    Sint64 at = offset + (whence == SDL_IO_SEEK_CUR ? (Sint64)b->at : whence == SDL_IO_SEEK_END ? (Sint64)b->size : 0);
    if (at < 0) {
        SDL_SetError("seek before the start of the file");
        return -1;
    }
    b->at = (uint64_t)at;
    return at;
}

static const uint8_t *nw_blocks_get(NwBlocks *b, uint32_t block, size_t size, bool make)
{
    int oldest = 0;
    b->clock++;
    for (int i = 0; i < NW_BLOCKS_KEPT; i++) {
        if (b->kept[i].used && b->kept[i].block == block) {
            b->kept[i].used = b->clock;
            return b->kept[i].data;
        }
        if (b->kept[i].used < b->kept[oldest].used) {
            oldest = i;
        }
    }
    if (!make) {
        return NULL;
    }
    if (!b->kept[oldest].data && !(b->kept[oldest].data = SDL_malloc(NW_STORE_BLOCK))) {
        return NULL;
    }
    b->kept[oldest].used = 0;
    if (!b->fill(b->source, block, b->kept[oldest].data, size)) {
        return NULL;
    }
    b->kept[oldest].block = block;
    b->kept[oldest].used = b->clock;
    return b->kept[oldest].data;
}

static size_t SDLCALL nw_blocks_read(void *user, void *dst, size_t size, SDL_IOStatus *status)
{
    NwBlocks *b = user;
    size_t done = 0;
    while (done < size && b->at < b->size) {
        uint32_t block = (uint32_t)(b->at / NW_STORE_BLOCK);
        size_t skip = (size_t)(b->at % NW_STORE_BLOCK);
        size_t whole = (size_t)SDL_min(b->size - (uint64_t)block * NW_STORE_BLOCK, (uint64_t)NW_STORE_BLOCK);
        size_t n = SDL_min(whole - skip, size - done);
        uint8_t *out = (uint8_t *)dst + done;
        const uint8_t *data = nw_blocks_get(b, block, whole, n < whole);
        if (data) {
            SDL_memcpy(out, data + skip, n);
        } else if (n < whole || !b->fill(b->source, block, out, whole)) {
            *status = SDL_IO_STATUS_ERROR;
            return done;
        }
        done += n;
        b->at += n;
    }
    if (done < size) {
        *status = SDL_IO_STATUS_EOF;
    }
    return done;
}

static bool SDLCALL nw_blocks_close(void *user)
{
    NwBlocks *b = user;
    for (int i = 0; i < NW_BLOCKS_KEPT; i++) {
        SDL_free(b->kept[i].data);
    }
    b->close(b->source);
    SDL_free(b);
    return true;
}

/* Takes source, closed on failure too. */
static SDL_IOStream *nw_blocks_open(uint64_t size, void *source,
                                    bool (*fill)(void *source, uint32_t block, uint8_t *dst, size_t size),
                                    void (*close)(void *source))
{
    SDL_IOStreamInterface io;
    NwBlocks *b = SDL_calloc(1, sizeof(*b));
    if (!b) {
        close(source);
        return NULL;
    }
    b->fill = fill;
    b->close = close;
    b->source = source;
    b->size = size;
    SDL_INIT_INTERFACE(&io);
    io.size = nw_blocks_size;
    io.seek = nw_blocks_seek;
    io.read = nw_blocks_read;
    io.close = nw_blocks_close;
    SDL_IOStream *stream = SDL_OpenIO(&io, b);
    if (!stream) {
        nw_blocks_close(b);
    }
    return stream;
}

/* --- packed files */

struct NwPacker {
    SDL_Thread *helpers[NW_PACK_HELPERS];
    int count;
    SDL_Semaphore *start, *done;
    bool quit;
    size_t cap;
    struct {
        const uint8_t *in;
        size_t size;
        uint8_t *out;
        mz_ulong stored; /* 0: failed */
    } jobs[NW_PACK_BATCH];
    int njobs;
    SDL_AtomicInt next;
};

struct NwPack {
    NwPacker *packer;
    SDL_IOStream *out;
    uint64_t size, done;
    uint32_t *stored;
};

static void nw_packer_work(NwPacker *w)
{
    for (int i; (i = SDL_AddAtomicInt(&w->next, 1)) < w->njobs;) {
        w->jobs[i].stored = (mz_ulong)w->cap;
        if (mz_compress2(w->jobs[i].out, &w->jobs[i].stored, w->jobs[i].in, (mz_ulong)w->jobs[i].size, NW_PACK_LEVEL) !=
            MZ_OK) {
            w->jobs[i].stored = 0;
        }
    }
}

static int SDLCALL nw_packer_helper(void *user)
{
    NwPacker *w = user;
    for (;;) {
        SDL_WaitSemaphore(w->start);
        if (w->quit) {
            return 0;
        }
        nw_packer_work(w);
        SDL_SignalSemaphore(w->done);
    }
}

NwPacker *nw_packer_create(void)
{
    NwPacker *w = SDL_calloc(1, sizeof(*w));
    if (!w) {
        return NULL;
    }
    w->cap = mz_compressBound(NW_STORE_BLOCK);
    bool ok = (w->start = SDL_CreateSemaphore(0)) != NULL && (w->done = SDL_CreateSemaphore(0)) != NULL;
    for (int i = 0; ok && i < NW_PACK_BATCH; i++) {
        ok = (w->jobs[i].out = SDL_malloc(w->cap)) != NULL;
    }
    if (!ok) {
        nw_packer_destroy(w);
        return NULL;
    }
    int helpers = SDL_clamp(SDL_GetNumLogicalCPUCores() - 1, 0, NW_PACK_HELPERS);
    while (w->count < helpers && (w->helpers[w->count] = SDL_CreateThread(nw_packer_helper, "nw-pack", w)) != NULL) {
        w->count++; /* with none the caller does it all */
    }
    return w;
}

void nw_packer_destroy(NwPacker *w)
{
    if (!w) {
        return;
    }
    w->quit = true;
    for (int i = 0; i < w->count; i++) {
        SDL_SignalSemaphore(w->start);
    }
    for (int i = 0; i < w->count; i++) {
        SDL_WaitThread(w->helpers[i], NULL);
    }
    for (int i = 0; i < NW_PACK_BATCH; i++) {
        SDL_free(w->jobs[i].out);
    }
    SDL_DestroySemaphore(w->start);
    SDL_DestroySemaphore(w->done);
    SDL_free(w);
}

static void nw_packer_run(NwPacker *w, int njobs)
{
    int helpers = SDL_min(w->count, njobs - 1);
    w->njobs = njobs;
    SDL_SetAtomicInt(&w->next, 0);
    for (int i = 0; i < helpers; i++) {
        SDL_SignalSemaphore(w->start);
    }
    nw_packer_work(w);
    for (int i = 0; i < helpers; i++) {
        SDL_WaitSemaphore(w->done);
    }
}

static uint32_t nw_pack_count(uint64_t size)
{
    return (uint32_t)((size + NW_STORE_BLOCK - 1) / NW_STORE_BLOCK);
}

NwPack *nw_pack_begin(NwPacker *packer, SDL_IOStream *out, uint64_t size)
{
    NwPack *p = SDL_calloc(1, sizeof(*p));
    if (!p) {
        return NULL;
    }
    p->packer = packer;
    p->out = out;
    p->size = size;
    p->stored = SDL_calloc(nw_pack_count(size) + 1, sizeof(*p->stored));
    if (!p->stored || SDL_WriteIO(out, "NWZ1", 4) != 4 || !SDL_WriteU32LE(out, NW_STORE_BLOCK) ||
        !SDL_WriteU64LE(out, size)) {
        SDL_free(p->stored);
        SDL_free(p);
        return NULL;
    }
    return p;
}

bool nw_pack_write(NwPack *p, const void *data, size_t size)
{
    if ((size && p->done % NW_STORE_BLOCK != 0) || size > p->size - p->done) {
        return SDL_SetError("a packed file takes whole blocks, and no more than its size");
    }
    NwPacker *w = p->packer;
    for (size_t at = 0; at < size;) {
        int njobs = 0;
        for (; njobs < NW_PACK_BATCH && at < size; njobs++) {
            w->jobs[njobs].in = (const uint8_t *)data + at;
            w->jobs[njobs].size = SDL_min(size - at, (size_t)NW_STORE_BLOCK);
            at += w->jobs[njobs].size;
        }
        nw_packer_run(w, njobs);
        for (int i = 0; i < njobs; i++) {
            size_t n = w->jobs[i].size;
            if (!w->jobs[i].stored) {
                return SDL_SetError("cannot pack");
            }
            bool smaller = w->jobs[i].stored < n;
            size_t stored = smaller ? (size_t)w->jobs[i].stored : n;
            if (SDL_WriteIO(p->out, smaller ? w->jobs[i].out : w->jobs[i].in, stored) != stored) {
                return false;
            }
            p->stored[p->done / NW_STORE_BLOCK] = (uint32_t)stored;
            p->done += n;
        }
    }
    return true;
}

bool nw_pack_end(NwPack *p)
{
    bool ok = p->done == p->size || SDL_SetError("a packed file ends early");
    for (uint32_t i = 0, n = nw_pack_count(p->size); ok && i < n; i++) {
        ok = SDL_WriteU32LE(p->out, p->stored[i]);
    }
    SDL_free(p->stored);
    SDL_free(p);
    return ok;
}

typedef struct NwPacked {
    SDL_IOStream *io;
    uint64_t *offsets; /* count + 1 */
    uint8_t *buf;
} NwPacked;

static bool nw_packed_fill(void *source, uint32_t block, uint8_t *dst, size_t size)
{
    NwPacked *p = source;
    size_t stored = (size_t)(p->offsets[block + 1] - p->offsets[block]);
    uint8_t *in = stored < size ? p->buf : dst;
    if (SDL_SeekIO(p->io, (Sint64)p->offsets[block], SDL_IO_SEEK_SET) < 0 || SDL_ReadIO(p->io, in, stored) != stored) {
        return SDL_SetError("read error in a packed file");
    }
    mz_ulong len = (mz_ulong)size;
    return in == dst || (mz_uncompress(dst, &len, in, (mz_ulong)stored) == MZ_OK && len == size) ||
           SDL_SetError("a packed file is damaged: import the disc again");
}

static void nw_packed_close(void *source)
{
    NwPacked *p = source;
    if (p->io) {
        SDL_CloseIO(p->io);
    }
    SDL_free(p->offsets);
    SDL_free(p->buf);
    SDL_free(p);
}

static bool nw_packed_index(NwPacked *p, uint64_t *size)
{
    char magic[4];
    uint32_t block = 0;
    Sint64 file = SDL_GetIOSize(p->io);
    if (file < NW_PACK_HEADER || SDL_ReadIO(p->io, magic, 4) != 4 || SDL_memcmp(magic, "NWZ1", 4) != 0 ||
        !SDL_ReadU32LE(p->io, &block) || block != NW_STORE_BLOCK || !SDL_ReadU64LE(p->io, size) ||
        *size > (uint64_t)UINT32_MAX) {
        return false;
    }
    uint32_t count = nw_pack_count(*size);
    if ((uint64_t)count * 4 > (uint64_t)file - NW_PACK_HEADER) {
        return false;
    }
    p->offsets = SDL_malloc(((size_t)count + 1) * sizeof(*p->offsets));
    p->buf = SDL_malloc(NW_STORE_BLOCK);
    if (!p->offsets || !p->buf || SDL_SeekIO(p->io, file - (Sint64)count * 4, SDL_IO_SEEK_SET) < 0) {
        return false;
    }
    p->offsets[0] = NW_PACK_HEADER;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t stored;
        uint64_t whole = SDL_min(*size - (uint64_t)i * NW_STORE_BLOCK, (uint64_t)NW_STORE_BLOCK);
        if (!SDL_ReadU32LE(p->io, &stored) || stored > whole) {
            return false;
        }
        p->offsets[i + 1] = p->offsets[i] + stored;
    }
    return p->offsets[count] == (uint64_t)file - (uint64_t)count * 4;
}

static SDL_IOStream *nw_packed_open(const char *path)
{
    uint64_t size = 0;
    NwPacked *p = SDL_calloc(1, sizeof(*p));
    if (!p) {
        return NULL;
    }
    p->io = SDL_IOFromFile(path, "rb");
    if (!p->io || !nw_packed_index(p, &size)) {
        if (p->io) {
            SDL_SetError("%s is damaged: import the disc again", path);
        }
        nw_packed_close(p);
        return NULL;
    }
    return nw_blocks_open(size, p, nw_packed_fill, nw_packed_close);
}

/* --- the image */

static struct {
    const NwManifest *manifest;
    NwDisc disc;
    NwIso iso;
    SDL_Mutex *lock; /* its one stream serves every file, on any thread */
} nw_image;

bool nw_store_use_image(const char *path, const NwManifest *const *known)
{
    nw_store_drop_image();
    if (!nw_disc_open(&nw_image.disc, path)) {
        return false;
    }
    if (!nw_iso_index(&nw_image.iso, &nw_image.disc)) {
        nw_disc_close(&nw_image.disc);
        return false;
    }
    const NwManifest *m = nw_verify_identity(&nw_image.disc, &nw_image.iso, known);
    nw_image.lock = m && nw_verify_listing(&nw_image.iso, m) ? SDL_CreateMutex() : NULL;
    if (!nw_image.lock) {
        nw_iso_free(&nw_image.iso);
        nw_disc_close(&nw_image.disc);
        return false;
    }
    nw_image.manifest = m;
    return true;
}

void nw_store_drop_image(void)
{
    if (nw_image.manifest) {
        SDL_DestroyMutex(nw_image.lock);
        nw_iso_free(&nw_image.iso);
        nw_disc_close(&nw_image.disc);
        SDL_zero(nw_image);
    }
}

const NwManifest *nw_store_image(void)
{
    return nw_image.manifest;
}

bool nw_store_verify_image(NwProgressFn progress, void *user)
{
    if (!nw_image.manifest) {
        return SDL_SetError("no disc image in use");
    }
    SDL_LockMutex(nw_image.lock);
    bool ok = nw_verify_files(&nw_image.disc, &nw_image.iso, nw_image.manifest, 0, progress, user);
    SDL_UnlockMutex(nw_image.lock);
    return ok;
}

static bool nw_image_fill(void *source, uint32_t block, uint8_t *dst, size_t size)
{
    SDL_LockMutex(nw_image.lock);
    bool ok = nw_iso_read(&nw_image.disc, source, (uint64_t)block * NW_STORE_BLOCK, dst, size);
    SDL_UnlockMutex(nw_image.lock);
    return ok;
}

static void nw_image_close(void *source)
{
    (void)source; /* the index has it */
}

static SDL_IOStream *nw_image_stream(const char *name)
{
    const NwIsoFile *f = nw_image.manifest ? nw_iso_find(&nw_image.iso, name) : NULL;
    if (!f) {
        SDL_SetError("%s: not in the disc image", name);
        return NULL;
    }
    return nw_blocks_open(f->size, (void *)f, nw_image_fill, nw_image_close);
}

SDL_IOStream *nw_store_open(const char *path)
{
    size_t len = SDL_strlen(path), ext = sizeof(NW_STORE_PACKED) - 1;
    if (SDL_strncmp(path, NW_STORE_IMAGE, sizeof(NW_STORE_IMAGE) - 1) == 0) {
        return nw_image_stream(path + sizeof(NW_STORE_IMAGE) - 1);
    }
    if (len > ext && SDL_strcmp(path + len - ext, NW_STORE_PACKED) == 0) {
        return nw_packed_open(path);
    }
    return SDL_IOFromFile(path, "rb");
}

void *nw_store_load(const char *path, size_t *size)
{
    SDL_IOStream *io = nw_store_open(path);
    void *data = io ? SDL_LoadFile_IO(io, size, false) : NULL;
    if (data && SDL_GetIOStatus(io) == SDL_IO_STATUS_ERROR) { /* it returns what it had by then */
        SDL_free(data);
        data = NULL;
    }
    if (io) {
        SDL_CloseIO(io);
    }
    return data;
}
