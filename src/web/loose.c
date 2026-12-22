/* Retail calls these through a prototype other than their definition's. x86 and the EE do not mind; WebAssembly traps.
 * NW_LOOSE(result, function, parameters as called, result and parameters as defined, arguments): tools/softdouble.py
 * reads this list and sends the calls made with the first signature here. */
#include <emscripten.h>
#include <stdint.h>

#define NW_LOOSE(ret, fn, params, def_ret, def_params, args) \
    def_ret fn def_params; \
    ret nw_loose_##fn params \
    { \
        NW_LOOSE_##ret fn args; \
    }
#define NW_LOOSE_void
#define NW_LOOSE_int return
#define NW_LOOSE_double return
/* The definition returns nothing: the caller ignores the result. */
#define NW_LOOSE_NONE(fn, params, def_params, args) \
    void fn def_params; \
    int nw_loose_##fn params \
    { \
        fn args; \
        return 0; \
    }

#pragma clang diagnostic ignored "-Wunused-parameter"

/* Variadic: no adapter, softdouble.py corrects the result type of the call. */
#define NW_LOOSE_VARIADIC(fn, def_ret)
NW_LOOSE_VARIADIC(NuFntPrintEx, int)

NW_LOOSE(void, AddGliderHitPoints, (int a), void, (void), ())
NW_LOOSE(void, NuHGobjRndrMtxDwa, (int a, int b, int c, int d, int e, int f), int, (int, int, int, int, int, int),
         (a, b, c, d, e, f))
NW_LOOSE(void, ResetHGobjAnim, (int a), int, (int), (a))
NW_LOOSE(void, KillGameObject, (int a, int b), int, (int, int), (a, b))
NW_LOOSE(void, InitClouds, (void), void, (int, int), (0, 0)) /* cloudInit takes them and reads neither */
NW_LOOSE(void, DebrisDraw, (int a), void, (void), ())
NW_LOOSE(int, GetRumblePlayerHealthPercentage, (int a), int, (void), ())
NW_LOOSE(void, CrossProduct, (int a, int b, int c), int, (int, int, int), (a, b, c))
NW_LOOSE(int, ShadDataLoad, (int a, int b, int c), int, (int, int), (a, b))
NW_LOOSE(void, NuWindCreate, (int a, int b, int c, float d, float e, int f), int, (int, int, int, float, float, int),
         (a, b, c, d, e, f))
NW_LOOSE(void, InitGameMode, (void), void, (int), (0)) /* its parameter is unread */
NW_LOOSE_NONE(NuFileWriteFloat, (int a, float b), (int, float), (a, b))
NW_LOOSE_NONE(NuFileWriteInt, (int a, int b), (int, int), (a, b))
NW_LOOSE_NONE(NuFileWriteChar, (int a, int b), (int, int), (a, b))
NW_LOOSE(void, DrawPanel3DCharacter,
         (int a, float b, float c, float d, float e, float f, float g, int h, int i, int j, int k, float l, int m), int,
         (int, float, float, float, float, float, float, int, int, int, int, float, int),
         (a, b, c, d, e, f, g, h, i, j, k, l, m))
NW_LOOSE(void, DrawGameSlots, (int a), void, (void), ())
NW_LOOSE(void, NuPs2ScreenSwap, (int a), int, (int), (a))
NW_LOOSE(void, NuRndrGobj, (int a, int b), int, (int, int), (a, b))
NW_LOOSE(void, AddBugLight, (int a), void, (void), ())
NW_LOOSE(void, ProcessWesternArenaLevel, (int a), void, (void), ())
NW_LOOSE(void, edobjFileLoadObjects, (int a), int, (int), (a))
NW_LOOSE(void, EdFileClose, (void), int, (void), ())
NW_LOOSE(void, FireBossReset, (int a), void, (void), ())
NW_LOOSE(void, NuRndrFaceOn, (int a, int b, int c), int, (int, int, int), (a, b, c))
NW_LOOSE(void, Draw3DCharacter, (int a, int b, int c, int d, int e, float f, int g, float h, int i), int,
         (int, int, int, int, int, float, int, float, int), (a, b, c, d, e, f, g, h, i))
NW_LOOSE(void, AddDeb3, (int a, int b, int c, int d), int, (int, int, int, int), (a, b, c, d))
NW_LOOSE(void, ProcessFireBossLevel, (int a), void, (void), ())
NW_LOOSE(void, sceGsSyncV, (int a), int, (int), (a))
NW_LOOSE(double, nw_fabs, (double a), double, (double), (a)) /* called as variadic */

/* Calls through pointers: the parameters the function has, which only the table knows. */
EM_JS(int, nw_fn_params, (void *fn), { return getWasmTableEntry(fn).length; })
EM_JS_DEPS(nw_loose, "$getWasmTableEntry")

int nw_loose_call(void *fn, void *a, void *b)
{
    switch (nw_fn_params(fn)) {
    case 0: return ((int (*)(void))fn)();
    case 1: return ((int (*)(void *))fn)(a);
    default: return ((int (*)(void *, void *))fn)(a, b);
    }
}
