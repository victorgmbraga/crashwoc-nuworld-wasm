/* A wasm trap reaches the page as an exception with its stack: only the fatal errors are reported here. */
#include "platform/crash.h"

#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "platform/log.h"

static size_t (*nw_crash_state)(char *out, size_t size);

void nw_crash_install(void) {}

void nw_crash_sink(intptr_t file, bool to_stderr)
{
    (void)file;
    (void)to_stderr;
}

void nw_crash_dumps(const char *dir)
{
    (void)dir;
}

void nw_crash_arm(void) {}

void nw_crash_on_state(size_t (*fn)(char *out, size_t size))
{
    nw_crash_state = fn;
}

void nw_crash_phase(const char *what, unsigned i, unsigned n)
{
    (void)what;
    (void)i;
    (void)n;
}

void nw_crash_fatal(const char *message)
{
    char state[512] = "";
    if (nw_crash_state) {
        nw_crash_state(state, sizeof(state));
    }
    nw_log_error(NW_LOG_APP, "FATAL: %s on thread %s\n%s", message, nw_log_thread_name(), state);
}

_Noreturn void nw_crash_test(const char *kind)
{
    if (strcmp(kind, "fatal") == 0) {
        nw_crash_fatal("crash test");
    }
    abort();
}

const char *nw_crash_symbol(const void *addr, uintptr_t *offset)
{
    (void)addr;
    *offset = 0;
    return NULL;
}
