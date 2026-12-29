#include "vfs/extract.h"

#include <string.h>

#include <SDL3/SDL.h>

#include "platform/paths.h"
#include "vfs/store.h"
#include "vfs/vfs.h"

#define NW_EXTRACT_CHUNK (1u << 20)

typedef struct NwCopy {
    NwProgressFn fn;
    void *user;
    uint64_t done;
    uint64_t total;
    uint8_t *buf;
    NwPacker *packer; /* NULL: the files stay as they are */
    NwDamage damage;
} NwCopy;

static bool nw_extract_fail(const char *what, const char *path)
{
    char why[512];
    SDL_strlcpy(why, SDL_GetError(), sizeof(why));
    return SDL_SetError("%s %s: %s", what, path, why);
}

static char *nw_extract_path(const char *root, const char *name)
{
    char *path = NULL;
    size_t n = SDL_strlen(root);
    bool sep = n > 0 && (root[n - 1] == '/' || root[n - 1] == '\\');
    return SDL_asprintf(&path, "%s%s%s", root, sep ? "" : "/", name) < 0 ? NULL : path;
}

static bool nw_extract_direct;

void nw_extract_in_place(bool on)
{
    nw_extract_direct = on;
}

static bool nw_extract_pack;

void nw_extract_packed(bool on)
{
    nw_extract_pack = on;
}

static bool nw_extract_keep;

void nw_extract_damaged(bool on)
{
    nw_extract_keep = on;
}

static bool nw_extract_progress(NwCopy *c, size_t n)
{
    c->done += n;
    return !c->fn || c->fn(c->user, c->done, c->total) || SDL_SetError("cancelled");
}

static bool nw_extract_file(NwDisc *disc, const NwIsoFile *f, const NwManifestEntry *e, const char *dir, NwCopy *c)
{
    uint8_t digest[NW_SHA256_SIZE];
    NwSha256 sha;
    char *dest = NULL;
    bool ok = true, write = nw_extract_keep || !c->damage.count; /* else the rest is only checked */
    if (write && SDL_asprintf(&dest, "%s%s%s", dir, e->path, c->packer ? NW_STORE_PACKED : "") < 0) {
        return false;
    }

    if (write) {
        char *slash = SDL_strrchr(dest, '/');
        *slash = '\0';
        ok = SDL_CreateDirectory(dest) || nw_extract_fail("cannot create", dest);
        *slash = '/';
    }
    SDL_IOStream *out = ok && write ? SDL_IOFromFile(dest, "wb") : NULL;
    if (ok && write && !out) {
        ok = nw_extract_fail("cannot create", dest);
    }
    NwPack *pack = out && c->packer ? nw_pack_begin(c->packer, out, f->size) : NULL;
    if (out && c->packer && !pack) {
        ok = nw_extract_fail("cannot write", dest);
    }

    nw_sha256_init(&sha);
    for (uint64_t offset = 0; ok && offset < f->size;) {
        size_t n = f->size - offset < NW_EXTRACT_CHUNK ? (size_t)(f->size - offset) : NW_EXTRACT_CHUNK;
        ok = nw_iso_read(disc, f, offset, c->buf, n);
        if (ok && out && !(pack ? nw_pack_write(pack, c->buf, n) : SDL_WriteIO(out, c->buf, n) == n)) {
            ok = nw_extract_fail("cannot write", dest);
        }
        if (ok) {
            nw_sha256_update(&sha, c->buf, n);
            offset += n;
            ok = nw_extract_progress(c, n);
        }
    }
    char *why = ok ? NULL : SDL_strdup(SDL_GetError()); /* closing sets its own */
    if (pack && !nw_pack_end(pack) && ok) {
        ok = nw_extract_fail("cannot write", dest);
    }
    if (out && !SDL_CloseIO(out) && ok) {
        ok = nw_extract_fail("cannot write", dest);
    }
    if (ok) {
        nw_sha256_final(&sha, digest);
        ok = nw_damage_check(&c->damage, e, digest);
    }
    if (why) {
        SDL_SetError("%s", why);
        SDL_free(why);
    }
    SDL_free(dest);
    return ok;
}

static bool nw_extract_stamp(const char *dir, const NwManifest *m, size_t files)
{
    const NwManifestEntry *elf = nw_manifest_find(m, m->boot);
    char *path = nw_extract_path(dir, NW_DISC_STAMP), *text = NULL;
    bool ok = path && SDL_asprintf(&text, "nuworld-disc 1\nboot %s\nver %s\nelf-sha256 %s\nfiles %zu\n", m->boot,
                                   m->ver, elf ? elf->sha256 : "-", files) >= 0;
    ok = ok && (SDL_SaveFile(path, text, SDL_strlen(text)) || nw_extract_fail("cannot write", path));
    SDL_free(text);
    SDL_free(path);
    return ok;
}

/* partial -> final; an existing final is moved to old first and restored if the rename fails. */
static bool nw_extract_swap(const char *partial, const char *final, const char *old)
{
    bool had = SDL_GetPathInfo(final, NULL);
    if (had && (!nw_paths_remove_tree(old) || !SDL_RenamePath(final, old))) {
        return nw_extract_fail("cannot move aside", final);
    }
    if (!SDL_RenamePath(partial, final)) {
        nw_extract_fail("cannot rename", partial);
        if (had) {
            char why[512];
            SDL_strlcpy(why, SDL_GetError(), sizeof(why));
            SDL_RenamePath(old, final);
            SDL_SetError("%s", why);
        }
        return false;
    }
    if (had) {
        nw_paths_remove_tree(old);
    }
    return true;
}

const NwManifest *nw_extract_disc(NwDisc *disc, const NwIso *iso, const NwManifest *const *known, const char *root,
                                  NwProgressFn fn, void *user)
{
    NwCopy c = { fn, user, 0, 0, NULL, NULL, { 0 } };
    size_t files = 0;

    const NwManifest *m = nw_verify_identity(disc, iso, known);
    if (!m || !nw_verify_listing(iso, m)) {
        return NULL;
    }
    for (size_t i = 0; i < m->count; i++) {
        if (!(m->entries[i].flags & NW_MANIFEST_SKIP)) {
            c.total += m->entries[i].size;
            files++;
        }
    }

    char *partial = nw_extract_path(root, nw_extract_direct ? NW_DISC_DIR : NW_DISC_DIR ".partial");
    char *final = nw_extract_path(root, NW_DISC_DIR);
    char *old = nw_extract_path(root, NW_DISC_DIR ".old");
    char *dir = partial ? nw_paths_dir(partial, NULL, false) : NULL;
    c.buf = SDL_malloc(NW_EXTRACT_CHUNK);
    c.packer = nw_extract_pack ? nw_packer_create() : NULL;
    bool ok = partial && final && old && dir && c.buf && (c.packer || !nw_extract_pack) && nw_paths_remove_tree(partial);
    ok = ok && (SDL_CreateDirectory(partial) || nw_extract_fail("cannot create", partial));
    for (size_t i = 0; ok && i < m->count; i++) {
        const NwManifestEntry *e = &m->entries[i];
        if (!(e->flags & NW_MANIFEST_SKIP)) {
            ok = nw_extract_file(disc, nw_iso_find(iso, e->path), e, dir, &c);
        }
    }
    if (!nw_damage_end(&c.damage, ok) && ok) {
        ok = nw_extract_keep;
        if (ok) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "kept %s", SDL_GetError());
        }
    }
    ok = ok && nw_extract_stamp(dir, m, files) && (nw_extract_direct || nw_extract_swap(partial, final, old));
    if (!ok && partial) {
        char *why = SDL_strdup(SDL_GetError()); /* long with many damaged files */
        nw_paths_remove_tree(partial);
        SDL_SetError("%s", why ? why : "out of memory");
        SDL_free(why);
    }

    nw_packer_destroy(c.packer);
    SDL_free(c.buf);
    SDL_free(dir);
    SDL_free(old);
    SDL_free(final);
    SDL_free(partial);
    return ok ? m : NULL;
}

bool nw_extract_has_disc(const char *root)
{
    if (nw_store_image()) {
        return true;
    }
    char *stamp = nw_extract_path(root, NW_DISC_DIR "/" NW_DISC_STAMP);
    bool found = stamp && SDL_GetPathInfo(stamp, NULL);
    SDL_free(stamp);
    return found;
}

static void nw_extract_field(const char *text, const char *key, char *out, size_t size)
{
    size_t n = SDL_strlen(key);
    out[0] = '\0';
    for (const char *line = text; *line; line += strcspn(line, "\n"), line += *line == '\n') {
        if (SDL_strncmp(line, key, n) == 0 && line[n] == ' ') {
            size_t len = strcspn(line + n + 1, "\r\n");
            SDL_strlcpy(out, line + n + 1, len + 1 < size ? len + 1 : size);
            return;
        }
    }
}

const NwManifest *nw_extract_manifest(const char *root, const NwManifest *const *known)
{
    if (nw_store_image()) {
        return nw_store_image();
    }
    char *dir = nw_extract_path(root, NW_DISC_DIR "/");
    char *stamp = dir ? nw_extract_path(dir, NW_DISC_STAMP) : NULL;
    char *text = NULL, boot[64], ver[32];
    const NwManifest *m = NULL;

    if (!stamp || !SDL_GetPathInfo(stamp, NULL)) {
        if (dir) {
            SDL_SetError("no imported disc in %s", dir);
        }
    } else {
        text = SDL_LoadFile(stamp, NULL);
        nw_extract_field(text ? text : "", "boot", boot, sizeof(boot));
        nw_extract_field(text ? text : "", "ver", ver, sizeof(ver));
        m = boot[0] ? NULL : known[0];
        for (const NwManifest *const *k = known; *k && !m; k++) {
            m = SDL_strcmp(boot, (*k)->boot) == 0 && SDL_strcmp(ver, (*k)->ver) == 0 ? *k : NULL;
        }
        if (!m) {
            SDL_SetError("the imported disc is %s v%s, which this NuWorld does not know: import it again", boot, ver);
        }
    }
    SDL_free(text);
    SDL_free(stamp);
    SDL_free(dir);
    return m;
}

static SDL_IOStream *nw_extract_open(const char *dir, const char *name)
{
    char *path = nw_extract_path(dir, name), *packed = NULL;
    SDL_IOStream *in = path && SDL_GetPathInfo(path, NULL) ? nw_store_open(path) : NULL;
    if (!in && path && SDL_asprintf(&packed, "%s" NW_STORE_PACKED, path) >= 0) {
        if (SDL_GetPathInfo(packed, NULL)) {
            in = nw_store_open(packed);
        } else {
            SDL_SetError("%s is missing", name);
        }
    }
    SDL_free(packed);
    SDL_free(path);
    return in;
}

bool nw_extract_verify(const char *root, const NwManifest *m, NwProgressFn fn, void *user)
{
    if (nw_store_image()) {
        return nw_store_verify_image(fn, user);
    }
    NwCopy c = { fn, user, 0, 0, NULL, NULL, { 0 } };
    char *dir = nw_extract_path(root, NW_DISC_DIR "/");
    char *stamp = dir ? nw_extract_path(dir, NW_DISC_STAMP) : NULL;
    bool ok = stamp != NULL;

    if (ok && !SDL_GetPathInfo(stamp, NULL)) {
        ok = SDL_SetError("no imported disc in %s", dir);
    }
    for (size_t i = 0; i < m->count; i++) {
        if (!(m->entries[i].flags & NW_MANIFEST_SKIP)) {
            c.total += m->entries[i].size;
        }
    }
    c.buf = ok ? SDL_malloc(NW_EXTRACT_CHUNK) : NULL;
    ok = ok && c.buf;

    for (size_t i = 0; ok && i < m->count; i++) {
        const NwManifestEntry *e = &m->entries[i];
        uint8_t digest[NW_SHA256_SIZE];
        NwSha256 sha;
        if (e->flags & NW_MANIFEST_SKIP) {
            continue;
        }
        SDL_IOStream *in = nw_extract_open(dir, e->path);
        if (!in) {
            ok = false;
            break;
        }
        Sint64 size = SDL_GetIOSize(in);
        if (size < 0 || (uint64_t)size != e->size) {
            ok = SDL_SetError("%s is %lld bytes, expected %llu", e->path, (long long)size, (unsigned long long)e->size);
        }
        nw_sha256_init(&sha);
        for (uint64_t offset = 0; ok && offset < e->size;) {
            size_t n = e->size - offset < NW_EXTRACT_CHUNK ? (size_t)(e->size - offset) : NW_EXTRACT_CHUNK;
            if (SDL_ReadIO(in, c.buf, n) != n) {
                ok = SDL_SetError("read error in %s", e->path);
                break;
            }
            nw_sha256_update(&sha, c.buf, n);
            offset += n;
            if (!nw_extract_progress(&c, n)) {
                ok = false;
                break;
            }
        }
        SDL_CloseIO(in);
        if (ok) {
            nw_sha256_final(&sha, digest);
            ok = nw_damage_check(&c.damage, e, digest);
        }
    }
    ok = nw_damage_end(&c.damage, ok);
    SDL_free(c.buf);
    SDL_free(stamp);
    SDL_free(dir);
    return ok;
}

const NwManifest *nw_extract_current(NwDisc *disc, const NwIso *iso, const NwManifest *const *known, const char *root,
                                     NwProgressFn fn, void *user)
{
    NwVfs vfs = { 0 };
    char *partial = nw_extract_path(root, NW_DISC_DIR ".partial");
    char *final = nw_extract_path(root, NW_DISC_DIR);
    char *old = nw_extract_path(root, NW_DISC_DIR ".old");
    const NwManifest *m = partial && final && old ? nw_verify_identity(disc, iso, known) : NULL;
    bool ok = m && nw_extract_manifest(root, known) == m && nw_vfs_mount(&vfs, NW_VFS_DISC, final) &&
              nw_extract_verify(root, m, fn, user);
    nw_vfs_shutdown(&vfs);
    if (ok) {
        nw_paths_remove_tree(partial);
        nw_paths_remove_tree(old);
    }
    SDL_free(old);
    SDL_free(final);
    SDL_free(partial);
    return ok ? m : NULL;
}
