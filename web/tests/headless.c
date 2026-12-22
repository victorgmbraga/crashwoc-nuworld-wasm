/* The Node build runs on the machine's own files, not on WASMFS. */
#include <emscripten/wasmfs.h>
#include <stddef.h>

backend_t wasmfs_create_opfs_backend(void)
{
    return NULL;
}

int wasmfs_create_directory(const char *path, mode_t mode, backend_t backend)
{
    (void)path;
    (void)mode;
    (void)backend;
    return -1;
}
