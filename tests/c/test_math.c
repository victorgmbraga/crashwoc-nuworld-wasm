/* port/nw_math.h gives the same bits on every OS: hashes over fixed inputs against the values one build measured. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "port/nw_math.h"

#define NW_TEST_COUNT 100000

enum { NW_SIN, NW_COS, NW_TAN, NW_ATAN2, NW_POW, NW_FMOD, NW_FUNCS };
static const char *const nw_test_names[NW_FUNCS] = { "sinf", "cosf", "tanf", "atan2f", "powf", "fmodf" };
static const uint32_t nw_test_expected[NW_FUNCS] = { 0xd424a2c2, 0x1bab2ef1, 0xbad32993,
                                                     0xf74b1c5e, 0x6b0bc7e4, 0xcae20370 };

static uint32_t nw_test_seed = 12345;

/* [0, 1) from 24 bits; the inputs below scale it by powers of two only, so they are exact on any FPU */
static float nw_test_unit(void)
{
    nw_test_seed = nw_test_seed * 1664525u + 1013904223u;
    return (float)(nw_test_seed >> 8) * 0x1p-24f;
}

static uint32_t nw_test_hash(uint32_t h, float f)
{
    uint32_t u;
    memcpy(&u, &f, sizeof(u));
    for (int i = 0; i < 4; i++) {
        h = (h ^ ((u >> (8 * i)) & 0xFF)) * 0x01000193u;
    }
    return h;
}

static int nw_test_same(float a, float b)
{
    return memcmp(&a, &b, sizeof(a)) == 0;
}

int main(void)
{
    uint32_t hash[NW_FUNCS];
    int host[NW_FUNCS] = { 0 };
    for (int f = 0; f < NW_FUNCS; f++) {
        hash[f] = 0x811C9DC5u;
    }
    for (int i = 0; i < NW_TEST_COUNT; i++) {
        float a = nw_test_unit() * 128.0f - 64.0f, t = nw_test_unit() * 4.0f - 2.0f;
        float y = nw_test_unit() * 256.0f - 128.0f, x = nw_test_unit() * 256.0f - 128.0f;
        float base = i & 1 ? nw_test_unit() : nw_test_unit() * 4.0f, power = nw_test_unit() * 64.0f - (i & 1 ? 0 : 32);
        float num = nw_test_unit() * 1048576.0f, den = nw_test_unit() * 1024.0f + 0.5f;
        float got[NW_FUNCS] = { nw_sinf(a), nw_cosf(a), nw_tanf(t), nw_atan2f(y, x), nw_powf(base, power),
                                nw_fmodf(num, den) };
        float lib[NW_FUNCS] = { sinf(a), cosf(a), tanf(t), atan2f(y, x), powf(base, power), fmodf(num, den) };
        for (int f = 0; f < NW_FUNCS; f++) {
            hash[f] = nw_test_hash(hash[f], got[f]);
            host[f] += !nw_test_same(got[f], lib[f]);
        }
    }
    int failures = 0;
    for (int f = 0; f < NW_FUNCS; f++) {
        int ok = hash[f] == nw_test_expected[f];
        failures += !ok;
        printf("%-6s %08x %s (the host's libm differs in %d of %d)\n", nw_test_names[f], (unsigned)hash[f],
               ok ? "ok" : "DIFFERS", host[f], NW_TEST_COUNT);
    }
    return failures ? 1 : 0;
}
