#include "gfx/share21.h"

#include <SDL3/SDL.h>

static struct {
    struct {
        void (*run)(const void *ctx, uint32_t i);
        const void *ctx;
        uint32_t i;
    } job[NW_SHARE_JOBS];
    int n;
    SDL_AtomicInt next;
    SDL_Semaphore *go, *done;
    SDL_Thread *thread; /* never ends: it waits without a frame, and holds nothing */
    bool alone;
} nw_sh;

static void nw_share_work(void)
{
    for (int i; (i = SDL_AddAtomicInt(&nw_sh.next, 1)) < nw_sh.n;) {
        nw_sh.job[i].run(nw_sh.job[i].ctx, nw_sh.job[i].i);
    }
}

static int SDLCALL nw_share_thread(void *data)
{
    (void)data;
    for (;;) {
        SDL_WaitSemaphore(nw_sh.go);
        nw_share_work();
        SDL_SignalSemaphore(nw_sh.done);
    }
    return 0;
}

void nw_share_add(void (*run)(const void *ctx, uint32_t i), const void *ctx, uint32_t i)
{
    if (nw_sh.n == NW_SHARE_JOBS) {
        run(ctx, i);
        return;
    }
    nw_sh.job[nw_sh.n].run = run;
    nw_sh.job[nw_sh.n].ctx = ctx;
    nw_sh.job[nw_sh.n++].i = i;
}

void nw_share_run(void)
{
    if (!nw_sh.thread && !nw_sh.alone) {
        nw_sh.go = SDL_CreateSemaphore(0);
        nw_sh.done = SDL_CreateSemaphore(0);
        nw_sh.thread = nw_sh.go && nw_sh.done && SDL_GetNumLogicalCPUCores() > 2
                           ? SDL_CreateThread(nw_share_thread, "nw_share", NULL)
                           : NULL;
        nw_sh.alone = !nw_sh.thread;
        SDL_DetachThread(nw_sh.thread);
    }
    SDL_SetAtomicInt(&nw_sh.next, 0);
    bool both = nw_sh.thread && nw_sh.n > 1;
    if (both) {
        SDL_SignalSemaphore(nw_sh.go);
    }
    nw_share_work();
    if (both) {
        SDL_WaitSemaphore(nw_sh.done);
    }
    nw_sh.n = 0;
}
