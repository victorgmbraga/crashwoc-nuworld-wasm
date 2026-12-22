#include "web/web.h"

#include <SDL3/SDL.h>

/* src/web/library_nuworld.js: on the page's thread, which these wait for. */
extern int nw_js_file(const char *name);
extern double nw_js_file_size(int file);
extern int nw_js_file_read(int file, double offset, void *dst, int size);

typedef struct NwWebFile {
    int file;
    Sint64 at, size;
} NwWebFile;

static Sint64 SDLCALL nw_web_file_size(void *user)
{
    return ((NwWebFile *)user)->size;
}

static Sint64 SDLCALL nw_web_file_seek(void *user, Sint64 offset, SDL_IOWhence whence)
{
    NwWebFile *f = user;
    Sint64 at = offset + (whence == SDL_IO_SEEK_CUR ? f->at : whence == SDL_IO_SEEK_END ? f->size : 0);
    if (at < 0) {
        SDL_SetError("seek before the start of the file");
        return -1;
    }
    return f->at = at;
}

static size_t SDLCALL nw_web_file_read(void *user, void *dst, size_t size, SDL_IOStatus *status)
{
    NwWebFile *f = user;
    if (f->at >= f->size) {
        *status = SDL_IO_STATUS_EOF;
        return 0;
    }
    int n = (int)SDL_min((Sint64)SDL_min(size, (size_t)16 << 20), f->size - f->at);
    if (nw_js_file_read(f->file, (double)f->at, dst, n) != n) {
        *status = SDL_IO_STATUS_ERROR;
        SDL_SetError("the browser could not read the file: it may have moved or changed since you picked it");
        return 0;
    }
    f->at += n;
    return (size_t)n;
}

static bool SDLCALL nw_web_file_close(void *user)
{
    SDL_free(user);
    return true;
}

SDL_IOStream *nw_web_open(const char *path)
{
    if (SDL_strncmp(path, NW_WEB_PICKED, sizeof(NW_WEB_PICKED) - 1) != 0) {
        return NULL;
    }
    int file = nw_js_file(path + sizeof(NW_WEB_PICKED) - 1);
    if (file < 0) {
        SDL_SetError("%s was not picked", path + sizeof(NW_WEB_PICKED) - 1);
        return NULL;
    }
    NwWebFile *f = SDL_calloc(1, sizeof(*f));
    if (!f) {
        return NULL;
    }
    f->file = file;
    f->size = (Sint64)nw_js_file_size(file);
    SDL_IOStreamInterface io;
    SDL_INIT_INTERFACE(&io);
    io.size = nw_web_file_size;
    io.seek = nw_web_file_seek;
    io.read = nw_web_file_read;
    io.close = nw_web_file_close;
    SDL_IOStream *stream = SDL_OpenIO(&io, f);
    if (!stream) {
        SDL_free(f);
    }
    return stream;
}
