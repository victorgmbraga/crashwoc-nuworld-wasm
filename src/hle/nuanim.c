#include "hle/eefloat.h"
#include "nu3d/nuanim.h"
#include "nucore/nuerror.h"
#include "port/nw_newlib.h"

#define nuanim_srcfile "..\\nu2crash.ps2\\nu3d\\nuanim.c"

#define NUANIMKEYTYPE_NONE 0
#define NUANIMKEYTYPE_HERMITE 1
#define NUANIMKEYTYPE_SMALL 2
#define NUANIMKEYTYPE_STEP 3
#define NUANIMKEYTYPE_BOOLEAN 4

/* The exporter writes 1/0 dtimes (two keys on one frame) and FLT_MAX pads, which the EE keeps finite and saturates. */

static int nw_anim_nkey(const union nuanimmask_u *mask, const struct nuanimtime_s *atime)
{
    int nkey = 0;
    for (unsigned int i = 0; i < atime->time_byte; i++) {
        nkey += __builtin_popcount(mask->bytes[i]);
    }
    return nkey + __builtin_popcount(mask->bytes[atime->time_byte] & atime->time_mask);
}

float NuAnimCurveCalcVal2(struct nuanimcurve_s *curve, struct nuanimtime_s *atime)
{
    struct nuanimkey_s *next = &curve->animkeys[nw_anim_nkey(&curve->mask, atime)];
    struct nuanimkey_s *key = next - 1;
    if (curve->flags & 1) {
        return key->d;
    }
    return nw_ee_hermite(atime->time, key->time, next->time, key->dtime, key->d, next->d, key->c, next->c);
}

float NuAnimCurve2CalcVal(union nuanimcurve2_u *curve, struct nuanimtime_s *atime, int keytype)
{
    if (keytype == NUANIMKEYTYPE_NONE) {
        return curve->constant;
    }
    union nuanimmask_u *mask = &curve->curvedata->mask[atime->chunk];
    if (keytype == NUANIMKEYTYPE_BOOLEAN) {
        int bit = (int)floor(atime->time_offset) - 1;
        return mask->bits && (1 << bit) != 0; /* sic: any key */
    }
    int nkey = nw_anim_nkey(mask, atime);
    struct nuanimcurvedata2_s *curvedata = curve->curvedata;
    int ix = curvedata->key_ixs[atime->chunk];
    if (ix + nkey == 0 && keytype != NUANIMKEYTYPE_SMALL) {
        return 0.0f;
    }
    switch (keytype) {
    case NUANIMKEYTYPE_HERMITE: {
        struct nuanimkey2_s *key = &curvedata->keys[ix + nkey - 1];
        struct nuanimkey2_s *next = key + 1;
        return nw_ee_hermite(atime->time, key->time, next->time, key->dtime, key->value, next->value, key->slope,
                             next->slope);
    }
    case NUANIMKEYTYPE_SMALL:
        NuErrorProlog(nuanim_srcfile, 0x50C)("NuAnimCurve2CalcVal: not supporting NUANIMKEYTYPE_SMALL yet");
        break;
    case NUANIMKEYTYPE_STEP:
        return ((struct nuanimstepkey_s *)curvedata->keys)[ix + nkey - 1].value;
    }
    return 0.0f;
}
