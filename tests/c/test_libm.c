/* The decomp's newlib in the game's mode, over floats and doubles, hashed against the values x86_64 measured. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "hle/fpmode.h"
#include "port/nw_newlib.h"

#define NW_LIBM_BLOCK 4096
#define NW_LIBM_BLOCKS 100 /* of each kind of input */

static const struct {
    const char *name;
    double (*one)(double);
    double (*two)(double, double);
    bool any_nan; /* its bits follow what the compiler folds */
    uint32_t expected;
} nw_libm_tests[] = {
    { "acos", nw_acos, NULL, false, 0xf9051a0b },
    { "atan", nw_atan, NULL, false, 0xd8c25afb },
    { "cos", nw_cos, NULL, false, 0x7f0351f6 },
    { "floor", nw_floor, NULL, false, 0x748cb04e },
    { "rint", nw_rint, NULL, false, 0xdff044ee },
    { "sin", nw_sin, NULL, false, 0x8527b0c2 },
    { "sqrt", nw_sqrt, NULL, true, 0x445a7bbd },
    { "tan", nw_tan, NULL, false, 0x653e91ad },
    { "atan2", NULL, nw_atan2, true, 0xf51cf125 },
    { "fmod", NULL, nw_fmod, true, 0xea83fbb1 },
    { "pow", NULL, nw_pow, true, 0x93c37321 },
    { "scalbn", NULL, NULL, false, 0xf904794f },
};

static const uint64_t nw_libm_edges[16] = {
    0x0000000000000000, 0x0000000000000001, 0x000FFFFFFFFFFFFF, 0x0010000000000000, 0x3FF0000000000000,
    0x3FE0000000000000, 0x3FE921FB54442D18, 0x3FF921FB54442D18, 0x400921FB54442D18, 0x7FEFFFFFFFFFFFFF,
    0x7FF0000000000000, 0x7FF8000000000000, 0x4000000000000000, 0x4008000000000000, 0x3FD0000000000000,
    0x0008000000000000,
};

static uint64_t nw_libm_seed;

static uint64_t nw_libm_random(void)
{
    nw_libm_seed ^= nw_libm_seed << 13;
    nw_libm_seed ^= nw_libm_seed >> 7;
    nw_libm_seed ^= nw_libm_seed << 17;
    return nw_libm_seed * 0x2545F4914F6CDD1Dull;
}

static double nw_libm_input(int kind)
{
    uint64_t r = nw_libm_random(), s = nw_libm_random();
    uint32_t u = (uint32_t)r;
    float f;
    double d;
    if (kind == 0) {
        u = (u & 0x807FFFFF) | (uint32_t)(107 + (r >> 40) % 40) << 23;
    } else if (kind == 2) {
        r = (r & 0x800FFFFFFFFFFFFF) | (1003 + s % 60) << 52;
    } else if (kind == 4) {
        r = nw_libm_edges[s & 15] | (r & 1) << 63;
    }
    memcpy(&f, &u, sizeof(f));
    memcpy(&d, &r, sizeof(d));
    return kind < 2 ? (double)f : d;
}

int main(void)
{
    static double x[NW_LIBM_BLOCK], y[NW_LIBM_BLOCK], r[NW_LIBM_BLOCK];
    const unsigned mode = nw_fp_get();
    int failures = 0;
    for (size_t t = 0; t < sizeof(nw_libm_tests) / sizeof(nw_libm_tests[0]); t++) {
        uint32_t hash = 0x811C9DC5u;
        nw_libm_seed = 88172645463325252ull + t;
        for (int b = 0; b < NW_LIBM_BLOCKS * 5; b++) {
            for (int i = 0; i < NW_LIBM_BLOCK; i++) {
                x[i] = nw_libm_input(b % 5);
                y[i] = nw_libm_input(b % 5);
            }
            nw_fp_set(nw_fp_game(mode));
            for (int i = 0; i < NW_LIBM_BLOCK; i++) {
                r[i] = nw_libm_tests[t].one   ? nw_libm_tests[t].one(x[i])
                       : nw_libm_tests[t].two ? nw_libm_tests[t].two(x[i], y[i])
                                              : nw_scalbn(x[i], i * 7919 % 2300 - 1150);
            }
            nw_fp_set(mode);
            for (int i = 0; i < NW_LIBM_BLOCK; i++) {
                uint64_t u;
                memcpy(&u, &r[i], sizeof(u));
                if (nw_libm_tests[t].any_nan && (u & INT64_MAX) > 0x7FF0000000000000u) {
                    u = INT64_MAX;
                }
                hash = (hash ^ (uint32_t)u) * 0x01000193u;
                hash = (hash ^ (uint32_t)(u >> 32)) * 0x01000193u;
            }
        }
        int ok = hash == nw_libm_tests[t].expected;
        failures += !ok;
        printf("%-6s %08x %s\n", nw_libm_tests[t].name, (unsigned)hash, ok ? "ok" : "DIFFERS");
    }
    return failures ? 1 : 0;
}
