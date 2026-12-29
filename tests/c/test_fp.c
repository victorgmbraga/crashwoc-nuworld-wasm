/* The game's float math over fixed inputs, hashed against the values x86_64 measured. */
#include <float.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

#include "fpops.h"
#include "hle/fpmode.h"

#define NW_FP_RANDOM 1000000
#define NW_FP_BATCH 4096

double nw_sd_add(double a, double b);
double nw_sd_sub(double a, double b);
double nw_sd_mul(double a, double b);
double nw_sd_div(double a, double b);
double nw_sd_fma(double a, double b, double c);
float nw_sd_to_f32(double a);
float nw_sd_s64_to_f32(int64_t a);
float nw_sd_u64_to_f32(uint64_t a);
float nw_fpu_add(float a, float b);
float nw_fpu_sub(float a, float b);
float nw_fpu_div(float a, float b);
float nw_fpu_sqrt(float x);
float nw_ee_lerp(float a, float dt, float range, float b);
float nw_ee_fdiv(float a, float b);
int nw_ee_s32(float x);
float nw_ee_hermite(float at, float t0, float t1, float dtime, float v0, float v1, float s0, float s1);
double nw_host_atof(const char *s);
float nw_host_powf(float x, float y);

NW_FPOP(nw_fp_sd_add, nw_fpops_f64, nw_sd_add(x, y))
NW_FPOP(nw_fp_sd_sub, nw_fpops_f64, nw_sd_sub(x, y))
NW_FPOP(nw_fp_sd_mul, nw_fpops_f64, nw_sd_mul(x, y))
NW_FPOP(nw_fp_sd_div, nw_fpops_f64, nw_sd_div(x, y))
NW_FPOP(nw_fp_sd_to_f32, nw_fpops_f32, nw_sd_to_f32(x))
NW_FPOP(nw_fp_sd_s64_to_f32, nw_fpops_f32, nw_sd_s64_to_f32(i))
NW_FPOP(nw_fp_sd_u64_to_f32, nw_fpops_f32, nw_sd_u64_to_f32((uint64_t)i))
NW_FPOP(nw_fp_fpu_add, nw_fpops_f32, nw_fpu_add(a, b))
NW_FPOP(nw_fp_fpu_sub, nw_fpops_f32, nw_fpu_sub(a, b))
NW_FPOP(nw_fp_fpu_div, nw_fpops_f32, nw_fpu_div(a, b))
NW_FPOP(nw_fp_fpu_sqrt, nw_fpops_f32, nw_fpu_sqrt(a))
NW_FPOP(nw_fp_ee_lerp, nw_fpops_f32, nw_ee_lerp(a, b, c, (float)(int32_t)i))
NW_FPOP(nw_fp_ee_fdiv, nw_fpops_f32, nw_ee_fdiv(a, b))
NW_FPOP(nw_fp_ee_s32, (uint64_t), nw_ee_s32(a))
NW_FPOP(nw_fp_ee_hermite, nw_fpops_f32,
        nw_ee_hermite(a, b, c, in[k ^ 1].a, in[k ^ 1].b, in[k ^ 1].c, in[k ^ 2].a, in[k ^ 2].b))

static const NwFpOp nw_fp_helpers[] = {
    { "nw_sd_add", nw_fp_sd_add, NW_FP_F64, 0x38862b8e },
    { "nw_sd_sub", nw_fp_sd_sub, NW_FP_F64, 0x68ac0079 },
    { "nw_sd_mul", nw_fp_sd_mul, NW_FP_F64, 0x299cd8e1 },
    { "nw_sd_div", nw_fp_sd_div, NW_FP_F64, 0x19a9bf1c },
    { "nw_sd_to_f32", nw_fp_sd_to_f32, NW_FP_F32, 0x559e6d9c },
    { "nw_sd_s64_to_f32", nw_fp_sd_s64_to_f32, NW_FP_F32, 0x946b04d4 },
    { "nw_sd_u64_to_f32", nw_fp_sd_u64_to_f32, NW_FP_F32, 0xb1d7a19d },
    { "nw_fpu_add", nw_fp_fpu_add, NW_FP_F32, 0xf28f2cad },
    { "nw_fpu_sub", nw_fp_fpu_sub, NW_FP_F32, 0xda15b650 },
    { "nw_fpu_div", nw_fp_fpu_div, NW_FP_F32, 0x237be7a3 },
    { "nw_fpu_sqrt", nw_fp_fpu_sqrt, NW_FP_F32, 0x6678f67f },
    { "nw_ee_lerp", nw_fp_ee_lerp, NW_FP_F32, 0x4a6b3170 },
    { "nw_ee_fdiv", nw_fp_ee_fdiv, NW_FP_F32, 0xae63dc46 },
    { "nw_ee_s32", nw_fp_ee_s32, NW_FP_INT, 0xaca55a6a },
    { "nw_ee_hermite", nw_fp_ee_hermite, NW_FP_F32, 0xd07222fc },
};

static const NwFpOp nw_fp_dense[] = {
    { "nw_sd_to_f32 around FLT_MIN", nw_fp_sd_to_f32, NW_FP_F32, 0x6aefe7d6 },
    { "nw_fpu_div around FLT_MIN", nw_fp_fpu_div, NW_FP_F32, 0xf80182ce },
};

static const uint32_t nw_fp_edges[] = {
    0x00000000, 0x80000000, 0x00000001, 0x80000001, 0x007FFFFF, 0x807FFFFF, 0x00800000, 0x80800000, 0x00800001,
    0x3EFFFFFF, 0x3F000000, 0xBF000000, 0x3F7FFFFF, 0xBF7FFFFF, 0x3F800000, 0xBF800000, 0x3FC00000, 0x40200000,
    0xC0200000, 0x42FE0000, 0x43000000, 0xC3000000, 0xC3008000, 0x437F8000, 0x43800000, 0x46FFFE00, 0x47000000,
    0xC7000000, 0xC7000080, 0x477FFF00, 0x47800000, 0x4AFFFFFF, 0x4B000000, 0xCB000001, 0x4B7FFFFF, 0x4EFFFFFF,
    0x4F000000, 0xCF000000, 0xCF000001, 0x4F7FFFFF, 0x4F800000, 0x5EFFFFFF, 0x5F000000, 0xDF000000, 0xDF000001,
    0x5F7FFFFF, 0x5F800000, 0x7F7FFFFF, 0xFF7FFFFF, 0x7F800000, 0xFF800000, 0x7FC00000, 0xFFC00000,
};
static const uint64_t nw_fp_edges64[] = {
    0x0000000000000000, 0x8000000000000000, 0x0000000000000001, 0x000FFFFFFFFFFFFF, 0x0010000000000000,
    0x3FDFFFFFFFFFFFFF, 0x3FE0000000000000, 0xBFE0000000000000, 0x3FEFFFFFFFFFFFFF, 0x3FF0000000000000,
    0xBFF0000000000000, 0x3FF0000010000000, 0x3FF0000010000001, 0x3FF0000030000000, 0x4004000000000000,
    0xC004000000000000, 0x405FE00000000000, 0x4060000000000000, 0xC060100000000000, 0xC060200000000000,
    0x406FF00000000000, 0x4070000000000000, 0x40DFFFE000000000, 0x40E0000000000000, 0xC0E0002000000000,
    0x40EFFFF000000000, 0x40F0000000000000, 0x41DFFFFFFFC00000, 0x41DFFFFFFFE00000, 0x41E0000000000000,
    0xC1E0000000000000, 0xC1E0000000100000, 0xC1E0000000200000, 0x41EFFFFFFFE00000, 0x41F0000000000000,
    0x4320000000000001, 0x4330000000000000, 0x43DFFFFFFFFFFFFF, 0x43E0000000000000, 0xC3E0000000000000,
    0xC3E0000000000001, 0x43EFFFFFFFFFFFFF, 0x43F0000000000000, 0x3690000000000000, 0x3690000000000001,
    0x36A0000000000000, 0x380FFFFFE0000000, 0x380FFFFFF0000000, 0x380FFFFFFFFFFFFF, 0x3810000000000000,
    0x47EFFFFFE0000000, 0x47EFFFFFEFFFFFFF, 0x47EFFFFFF0000000, 0x7FEFFFFFFFFFFFFF, 0xFFEFFFFFFFFFFFFF,
    0x7FF0000000000000, 0xFFF0000000000000, 0x7FF8000000000000, 0xFFF8000000000000,
};
#define NW_FP_EDGES (int)(sizeof(nw_fp_edges) / sizeof(nw_fp_edges[0]))
#define NW_FP_EDGES64 (int)(sizeof(nw_fp_edges64) / sizeof(nw_fp_edges64[0]))
#define NW_FP_PAIRS (NW_FP_EDGES64 * NW_FP_EDGES64)

static uint64_t nw_fp_seed;

static uint64_t nw_fp_next(void)
{
    nw_fp_seed ^= nw_fp_seed << 13;
    nw_fp_seed ^= nw_fp_seed >> 7;
    nw_fp_seed ^= nw_fp_seed << 17;
    return nw_fp_seed * 0x2545F4914F6CDD1Du;
}

/* No signaling NaN: which operand of two wins is the compiler's. */
static float nw_fp_float(uint32_t u)
{
    float f;
    u |= (u & 0x7FFFFFFFu) > 0x7F800000u ? 0x400000u : 0;
    memcpy(&f, &u, sizeof(f));
    return f;
}

static double nw_fp_double(uint64_t u)
{
    double d;
    u |= (u & INT64_MAX) > 0x7FF0000000000000u ? 0x8000000000000u : 0;
    memcpy(&d, &u, sizeof(d));
    return d;
}

/* Random sign and mantissa, the exponent (of 2) in from..from + range - 1. */
static float nw_fp_scaled(int from, int range)
{
    uint64_t r = nw_fp_next();
    uint32_t e = (uint32_t)(from + 127 + (int)((r >> 32) % (uint32_t)range));
    return nw_fp_float(((uint32_t)r & 0x807FFFFFu) | e << 23);
}

static double nw_fp_scaled64(int from, int range)
{
    uint64_t r = nw_fp_next();
    uint64_t e = (uint64_t)(from + 1023 + (int)(nw_fp_next() % (uint64_t)range));
    return nw_fp_double((r & 0x800FFFFFFFFFFFFFu) | e << 52);
}

static void nw_fp_fill(NwFpIn *in, int from, int n)
{
    for (int k = from; k < from + n; k++, in++) {
        in->i = (int64_t)nw_fp_next() >> (nw_fp_next() >> 58);
        if (k < NW_FP_PAIRS) {
            int p = k / NW_FP_EDGES64, q = k % NW_FP_EDGES64;
            in->a = nw_fp_float(nw_fp_edges[p % NW_FP_EDGES]);
            in->b = nw_fp_float(nw_fp_edges[q % NW_FP_EDGES]);
            in->c = nw_fp_float(nw_fp_edges[(p + q) % NW_FP_EDGES]);
            in->x = nw_fp_double(nw_fp_edges64[p]);
            in->y = nw_fp_double(nw_fp_edges64[q]);
            continue;
        }
        uint64_t r = nw_fp_next();
        int e = (int)(r % 160) - 80;
        switch (k % 8) {
        case 0:
            in->a = nw_fp_float((uint32_t)r);
            in->b = nw_fp_float((uint32_t)(r >> 32));
            in->c = nw_fp_float((uint32_t)nw_fp_next());
            in->x = nw_fp_double(nw_fp_next());
            in->y = nw_fp_double(nw_fp_next());
            break;
        case 1:
            in->a = nw_fp_scaled(-126, 26);
            in->b = nw_fp_scaled(-26, 52);
            in->c = nw_fp_scaled(-126, 4);
            in->x = nw_fp_scaled64(-1022, 54);
            in->y = nw_fp_scaled64(-54, 108);
            break;
        case 2:
            in->a = nw_fp_scaled(e, 1);
            in->b = nw_fp_float((uint32_t)nw_fpops_f32(in->a) + (uint32_t)(r >> 60));
            in->c = nw_fp_scaled(2 * e < -126 || 2 * e > 126 ? 0 : 2 * e, 1);
            in->x = nw_fp_scaled64(e, 1);
            in->y = nw_fp_double(nw_fpops_f64(in->x) + (r >> 60));
            break;
        case 3:
            in->a = nw_fp_scaled(-2, 70);
            in->b = nw_fp_scaled(-2, 70);
            in->c = nw_fp_scaled(-2, 70);
            in->x = nw_fp_scaled64(-2, 70);
            in->y = nw_fp_scaled64(-150, 280);
            break;
        case 4:
            in->a = (float)((int)(r & 0x3FFFF) - 0x20000) * 0.5f;
            in->b = (float)((int)(r >> 32 & 0xFF) - 0x80) * 0.5f;
            in->c = (float)((int)(r >> 40 & 0xFFFF) - 0x8000) * 0.5f;
            in->x = in->a;
            in->y = in->b;
            break;
        default:
            in->a = nw_fp_scaled(e, 14);
            in->b = nw_fp_scaled(e, 14);
            in->c = nw_fp_scaled(e, 14);
            in->x = nw_fp_scaled64(e, 60);
            in->y = nw_fp_scaled64(e, 60);
            break;
        }
    }
}

/* x and a / b within a few thousand steps of FLT_MIN */
static void nw_fp_fill_dense(NwFpIn *in, int from, int n)
{
    memset(in, 0, (size_t)n * sizeof(*in));
    for (int k = from; k < from + n; k++, in++) {
        in->x = nw_fp_double(0x3810000000000000u + (uint64_t)(int64_t)(k - NW_FP_RANDOM / 2) * 0x400000u + k % 3 - 1);
        in->a = nw_fp_float(0x20000000u + (uint32_t)(k % 1000));
        in->b = nw_fp_float(0x5F000000u + (uint32_t)(k / 1000));
    }
}

static uint64_t nw_fp_hash(uint64_t h, uint64_t v)
{
    h = (h ^ v) * 0x9E3779B97F4A7C15u;
    return h ^ h >> 32;
}

static bool nw_fp_report(const char *name, uint64_t h, uint32_t expected)
{
    uint32_t got = (uint32_t)h;
    printf("%08x %s: %s\n", (unsigned)got, name, got == expected ? "ok" : "DIFFERS");
    return got == expected;
}

/* The bits without what a processor may choose. */
static uint64_t nw_fp_canon(uint64_t u, NwFpKind kind, bool nan)
{
    if (kind == NW_FP_INT) {
        return u;
    }
    bool wide = kind == NW_FP_F64 || kind == NW_FP_F64_PICK;
    uint64_t sign = wide ? 0x8000000000000000u : 0x80000000u, inf = wide ? 0x7FF0000000000000u : 0x7F800000u;
    if ((u & ~sign) > inf && (nan || kind == NW_FP_F32_FREE)) {
        return inf + 1;
    }
    bool pick = kind == NW_FP_F32_PICK || kind == NW_FP_F64_PICK;
    return pick && (u & inf) == 0 ? u & sign : u;
}

static int nw_fp_run(const NwFpOp *ops, int count, bool dense)
{
    static NwFpIn in[NW_FP_BATCH];
    static uint64_t out[NW_FP_BATCH];
    int failures = 0;
    unsigned mode = nw_fp_get();
    for (int o = 0; o < count; o++) {
        uint64_t h = 0;
        nw_fp_seed = 88172645463325252u;
        for (int k = 0; k < NW_FP_RANDOM + (dense ? 0 : NW_FP_PAIRS); k += NW_FP_BATCH) {
            (dense ? nw_fp_fill_dense : nw_fp_fill)(in, k, NW_FP_BATCH);
            nw_fp_set(nw_fp_game(mode));
            ops[o].run(in, out, NW_FP_BATCH);
            nw_fp_set(mode);
            for (int j = 0; j < NW_FP_BATCH; j++) {
                const NwFpIn *p = &in[j];
                bool nan = isnan(p->a) || isnan(p->b) || isnan(p->c) || isnan(p->x) || isnan(p->y);
                h = nw_fp_hash(h, nw_fp_canon(out[j], ops[o].kind, nan));
            }
        }
        failures += !nw_fp_report(ops[o].name, h, ops[o].expected);
    }
    return failures;
}

static int nw_fp_atof(void)
{
    uint64_t h = 0;
    unsigned mode = nw_fp_get();
    nw_fp_seed = 88172645463325252u;
    for (int k = 0; k < NW_FP_RANDOM; k++) {
        char text[64], *t = text;
        uint64_t r = nw_fp_next();
        int whole = (int)(r & 7), part = (int)(r >> 3 & 15);
        if (r >> 7 & 1) {
            *t++ = '-';
        }
        whole += k % 16 == 0 ? 20 : 0;
        part += k % 16 == 1 ? 20 : 0;
        for (int i = 0; i < whole + part; i++) {
            if (i == whole) {
                *t++ = '.';
            }
            *t++ = (char)('0' + nw_fp_next() % 10);
        }
        if (k % 8 == 2) {
            t += snprintf(t, 8, "e%d", (int)(r >> 32 & 127) - 64);
        }
        *t = '\0';
        nw_fp_set(nw_fp_game(mode));
        double d = nw_host_atof(text);
        nw_fp_set(mode);
        h = nw_fp_hash(h, nw_fpops_f64(d));
    }
    return !nw_fp_report("atof", h, 0x633cb462);
}

/* src/gameplay/jetpack.c's calls with the profiles' own settings. */
static int nw_fp_powf(void)
{
    static const struct {
        const char *name;
        uint32_t x, y, want;
    } calls[] = {
        { "powf accel 50 Hz", 0x3f7ae147, 0x40000000, 0x3f75dcc5 },
        { "powf accel 60 Hz", 0x3f7bbbbb, 0x40000000, 0x3f7789aa },
        { "powf stop 50 Hz", 0x3f7e4b87, 0x40c00000, 0x3f75f062 },
        { "powf stop 60 Hz", 0x3f7e9446, 0x40c00000, 0x3f7797b3 },
        { "powf turn 50 Hz", 0x3f700000, 0x40649249, 0x3f4b4ccd },
        { "powf turn 60 Hz", 0x3f700000, 0x40555555, 0x3f4e72b7 },
    };
    int failures = 0;
    for (size_t i = 0; i < sizeof(calls) / sizeof(calls[0]); i++) {
        float r = nw_host_powf(nw_fp_float(calls[i].x), nw_fp_float(calls[i].y));
        failures += !nw_fp_report(calls[i].name, nw_fpops_f32(r), calls[i].want);
    }
    return failures;
}

int main(int argc, char **argv)
{
    const char *which = argc > 1 ? argv[1] : "";
    int failures = 0;
    if (strcmp(which, "game") == 0) {
        failures = nw_fp_run(nw_fpops, nw_fpops_count, false) + nw_fp_run(nw_fpops_vu0, nw_fpops_vu0_count, false);
    } else if (strcmp(which, "helpers") == 0) {
        failures = nw_fp_run(nw_fp_helpers, sizeof(nw_fp_helpers) / sizeof(nw_fp_helpers[0]), false) +
                   nw_fp_run(nw_fp_dense, sizeof(nw_fp_dense) / sizeof(nw_fp_dense[0]), true);
    } else if (strcmp(which, "atof") == 0) {
        failures = nw_fp_atof();
    } else if (strcmp(which, "powf") == 0) {
        failures = nw_fp_powf();
    } else {
        fputs("test_fp game|helpers|atof|powf\n", stderr);
        return 2;
    }
    return failures ? 1 : 0;
}
