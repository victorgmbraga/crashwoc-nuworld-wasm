/* The game's float operations, compiled as the game is; test_fp.c runs them. */
#include "fpops.h"

#include <math.h>

NW_FPOP(nw_fpop_add, nw_fpops_f32, a + b)
NW_FPOP(nw_fpop_sub, nw_fpops_f32, a - b)
NW_FPOP(nw_fpop_mul, nw_fpops_f32, a * b)
NW_FPOP(nw_fpop_div, nw_fpops_f32, a / b)
NW_FPOP(nw_fpop_neg, nw_fpops_f32, -a)
NW_FPOP(nw_fpop_fabs, nw_fpops_f32, fabsf(a))
NW_FPOP(nw_fpop_mul_add, nw_fpops_f32, a * b + c)
NW_FPOP(nw_fpop_mul_sub, nw_fpops_f32, c - a * b)
NW_FPOP(nw_fpop_sum_of_squares, nw_fpops_f32, a * a + b * b + c * c)
NW_FPOP(nw_fpop_sqrt, nw_fpops_f32, sqrtf(a))
NW_FPOP(nw_fpop_sqrt_of_squares, nw_fpops_f32, sqrtf(a * a + b * b))
NW_FPOP(nw_fpop_floor, nw_fpops_f32, floorf(a))
NW_FPOP(nw_fpop_ceil, nw_fpops_f32, ceilf(a))
NW_FPOP(nw_fpop_round, nw_fpops_f32, roundf(a))
NW_FPOP(nw_fpop_lround, (uint64_t), (int64_t)(int)lroundf(a))
NW_FPOP(nw_fpop_fmin, nw_fpops_f32, fminf(a, b))
NW_FPOP(nw_fpop_fmax, nw_fpops_f32, fmaxf(a, b))
NW_FPOP(nw_fpop_less, (uint64_t), a < b)
NW_FPOP(nw_fpop_less_equal, (uint64_t), a <= b)
NW_FPOP(nw_fpop_equal, (uint64_t), a == b)
NW_FPOP(nw_fpop_not_equal, (uint64_t), a != b)
NW_FPOP(nw_fpop_greater, (uint64_t), a > b)
NW_FPOP(nw_fpop_greater_equal, (uint64_t), a >= b)
NW_FPOP(nw_fpop_is_zero, (uint64_t), a == 0.0f)
NW_FPOP(nw_fpop_select_less, nw_fpops_f32, a < b ? a : b)
NW_FPOP(nw_fpop_select_greater, nw_fpops_f32, a > b ? a : b)
NW_FPOP(nw_fpop_select_not_less, nw_fpops_f32, !(a < b) ? a : b)
NW_FPOP(nw_fpop_clamp, nw_fpops_f32, a < 0.0f ? 0.0f : a > 1.0f ? 1.0f : a)
NW_FPOP(nw_fpop_select_abs, nw_fpops_f32, a < 0.0f ? -a : a)
NW_FPOP(nw_fpop_to_s8, (uint64_t), (int8_t)a)
NW_FPOP(nw_fpop_to_u8, (uint64_t), (uint8_t)a)
NW_FPOP(nw_fpop_to_s16, (uint64_t), (int16_t)a)
NW_FPOP(nw_fpop_to_u16, (uint64_t), (uint16_t)a)
NW_FPOP(nw_fpop_to_s32, (uint64_t), (int32_t)a)
NW_FPOP(nw_fpop_to_u32, (uint64_t), (uint32_t)a)
NW_FPOP(nw_fpop_to_s64, (uint64_t), (int64_t)a)
NW_FPOP(nw_fpop_to_u64, (uint64_t), (uint64_t)a)
NW_FPOP(nw_fpop_to_angle, nw_fpops_f32, (float)(uint16_t)(int)(a * 65536.0f))
NW_FPOP(nw_fpop_from_s8, nw_fpops_f32, (float)(int8_t)i)
NW_FPOP(nw_fpop_from_u8, nw_fpops_f32, (float)(uint8_t)i)
NW_FPOP(nw_fpop_from_s16, nw_fpops_f32, (float)(int16_t)i)
NW_FPOP(nw_fpop_from_u16, nw_fpops_f32, (float)(uint16_t)i)
NW_FPOP(nw_fpop_from_s32, nw_fpops_f32, (float)(int32_t)i)
NW_FPOP(nw_fpop_from_u32, nw_fpops_f32, (float)(uint32_t)i)
NW_FPOP(nw_fpop_from_s64, nw_fpops_f32, (float)i)
NW_FPOP(nw_fpop_from_u64, nw_fpops_f32, (float)(uint64_t)i)
NW_FPOP(nw_fpop_add_double, nw_fpops_f64, x + y)
NW_FPOP(nw_fpop_sub_double, nw_fpops_f64, x - y)
NW_FPOP(nw_fpop_mul_double, nw_fpops_f64, x * y)
NW_FPOP(nw_fpop_div_double, nw_fpops_f64, x / y)
NW_FPOP(nw_fpop_neg_double, nw_fpops_f64, -x)
NW_FPOP(nw_fpop_fabs_double, nw_fpops_f64, fabs(x))
NW_FPOP(nw_fpop_floor_double, nw_fpops_f64, floor(x))
NW_FPOP(nw_fpop_ceil_double, nw_fpops_f64, ceil(x))
NW_FPOP(nw_fpop_trunc_double, nw_fpops_f64, trunc(x))
NW_FPOP(nw_fpop_round_double, nw_fpops_f64, round(x))
NW_FPOP(nw_fpop_fmin_double, nw_fpops_f64, fmin(x, y))
NW_FPOP(nw_fpop_fmax_double, nw_fpops_f64, fmax(x, y))
NW_FPOP(nw_fpop_less_double, (uint64_t), x < y)
NW_FPOP(nw_fpop_less_equal_double, (uint64_t), x <= y)
NW_FPOP(nw_fpop_equal_double, (uint64_t), x == y)
NW_FPOP(nw_fpop_not_equal_double, (uint64_t), x != y)
NW_FPOP(nw_fpop_select_less_double, nw_fpops_f64, x < y ? x : y)
NW_FPOP(nw_fpop_select_greater_double, nw_fpops_f64, x > y ? x : y)
NW_FPOP(nw_fpop_double_to_float, nw_fpops_f32, (float)x)
NW_FPOP(nw_fpop_float_to_double, nw_fpops_f64, (double)a)
NW_FPOP(nw_fpop_double_to_s8, (uint64_t), (int8_t)x)
NW_FPOP(nw_fpop_double_to_u8, (uint64_t), (uint8_t)x)
NW_FPOP(nw_fpop_double_to_s16, (uint64_t), (int16_t)x)
NW_FPOP(nw_fpop_double_to_u16, (uint64_t), (uint16_t)x)
NW_FPOP(nw_fpop_double_to_s32, (uint64_t), (int32_t)x)
NW_FPOP(nw_fpop_double_to_u32, (uint64_t), (uint32_t)x)
NW_FPOP(nw_fpop_double_to_s64, (uint64_t), (int64_t)x)
NW_FPOP(nw_fpop_double_to_u64, (uint64_t), (uint64_t)x)
NW_FPOP(nw_fpop_double_from_s16, nw_fpops_f64, (double)(int16_t)i)
NW_FPOP(nw_fpop_double_from_s32, nw_fpops_f64, (double)(int32_t)i)
NW_FPOP(nw_fpop_double_from_u32, nw_fpops_f64, (double)(uint32_t)i)
NW_FPOP(nw_fpop_through_double, nw_fpops_f32, (float)(a + 0.1))
NW_FPOP(nw_fpop_scaled_through_double, nw_fpops_f32, (float)(a * 0.7 / 3.0))
NW_FPOP(nw_fpop_int_through_double, (uint64_t), (int32_t)(a * 1.0000001))

const NwFpOp nw_fpops[] = {
    { "a + b", nw_fpop_add, NW_FP_F32, 0xf28f2cad },
    { "a - b", nw_fpop_sub, NW_FP_F32, 0xda15b650 },
    { "a * b", nw_fpop_mul, NW_FP_F32_FREE, 0x0258f142 },
    { "a / b", nw_fpop_div, NW_FP_F32, 0x237be7a3 },
    { "-a", nw_fpop_neg, NW_FP_F32, 0x5c821472 },
    { "fabsf(a)", nw_fpop_fabs, NW_FP_F32, 0x1700faf4 },
    { "a * b + c", nw_fpop_mul_add, NW_FP_F32_FREE, 0x7d5f0d12 },
    { "c - a * b", nw_fpop_mul_sub, NW_FP_F32_FREE, 0xeca8817a },
    { "a * a + b * b + c * c", nw_fpop_sum_of_squares, NW_FP_F32_FREE, 0x76b4fa45 },
    { "sqrtf(a)", nw_fpop_sqrt, NW_FP_F32, 0xe236e904 },
    { "sqrtf(a * a + b * b)", nw_fpop_sqrt_of_squares, NW_FP_F32_FREE, 0xef41c3b9 },
    { "floorf(a)", nw_fpop_floor, NW_FP_F32, 0x3db60aa6 },
    { "ceilf(a)", nw_fpop_ceil, NW_FP_F32, 0xf575d5af },
    { "roundf(a)", nw_fpop_round, NW_FP_F32, 0x0231cf77 },
    { "(int64_t)(int)lroundf(a)", nw_fpop_lround, NW_FP_INT, 0x21f36708 },
    { "fminf(a, b)", nw_fpop_fmin, NW_FP_F32, 0xdd78263d },
    { "fmaxf(a, b)", nw_fpop_fmax, NW_FP_F32, 0xb69bd18c },
    { "a < b", nw_fpop_less, NW_FP_INT, 0xb5496464 },
    { "a <= b", nw_fpop_less_equal, NW_FP_INT, 0x2b928f1d },
    { "a == b", nw_fpop_equal, NW_FP_INT, 0xd55d057d },
    { "a != b", nw_fpop_not_equal, NW_FP_INT, 0x0eb934ad },
    { "a > b", nw_fpop_greater, NW_FP_INT, 0xdaf1f5a3 },
    { "a >= b", nw_fpop_greater_equal, NW_FP_INT, 0xd4363a11 },
    { "a == 0.0f", nw_fpop_is_zero, NW_FP_INT, 0xc84c763e },
    { "a < b ? a : b", nw_fpop_select_less, NW_FP_F32_PICK, 0x375d41d5 },
    { "a > b ? a : b", nw_fpop_select_greater, NW_FP_F32_PICK, 0xd63a1e22 },
    { "!(a < b) ? a : b", nw_fpop_select_not_less, NW_FP_F32_PICK, 0x8553c16e },
    { "a < 0.0f ? 0.0f : a > 1.0f ? 1.0f : a", nw_fpop_clamp, NW_FP_F32, 0x157867b3 },
    { "a < 0.0f ? -a : a", nw_fpop_select_abs, NW_FP_F32, 0xde83c061 },
    { "(int8_t)a", nw_fpop_to_s8, NW_FP_INT, 0x5b09360f },
    { "(uint8_t)a", nw_fpop_to_u8, NW_FP_INT, 0x618dfb0e },
    { "(int16_t)a", nw_fpop_to_s16, NW_FP_INT, 0x4bf1a4ec },
    { "(uint16_t)a", nw_fpop_to_u16, NW_FP_INT, 0x3c2b8b8f },
    { "(int32_t)a", nw_fpop_to_s32, NW_FP_INT, 0x09e5f4f9 },
    { "(uint32_t)a", nw_fpop_to_u32, NW_FP_INT, 0x245a6e81 },
    { "(int64_t)a", nw_fpop_to_s64, NW_FP_INT, 0x518b40cd },
    { "(uint64_t)a", nw_fpop_to_u64, NW_FP_INT, 0x2d5a61fe },
    { "(float)(uint16_t)(int)(a * 65536.0f)", nw_fpop_to_angle, NW_FP_F32, 0xd778f9d9 },
    { "(float)(int8_t)i", nw_fpop_from_s8, NW_FP_F32, 0x6815a163 },
    { "(float)(uint8_t)i", nw_fpop_from_u8, NW_FP_F32, 0x3991b8b7 },
    { "(float)(int16_t)i", nw_fpop_from_s16, NW_FP_F32, 0x6eaf2d26 },
    { "(float)(uint16_t)i", nw_fpop_from_u16, NW_FP_F32, 0xcf1c12b7 },
    { "(float)(int32_t)i", nw_fpop_from_s32, NW_FP_F32, 0xf7162d42 },
    { "(float)(uint32_t)i", nw_fpop_from_u32, NW_FP_F32, 0x99e2d29d },
    { "(float)i", nw_fpop_from_s64, NW_FP_F32, 0x946b04d4 },
    { "(float)(uint64_t)i", nw_fpop_from_u64, NW_FP_F32, 0xb1d7a19d },
    { "x + y", nw_fpop_add_double, NW_FP_F64, 0x38862b8e },
    { "x - y", nw_fpop_sub_double, NW_FP_F64, 0x68ac0079 },
    { "x * y", nw_fpop_mul_double, NW_FP_F64, 0x299cd8e1 },
    { "x / y", nw_fpop_div_double, NW_FP_F64, 0x19a9bf1c },
    { "-x", nw_fpop_neg_double, NW_FP_F64, 0xbf584711 },
    { "fabs(x)", nw_fpop_fabs_double, NW_FP_F64, 0xfc6651ac },
    { "floor(x)", nw_fpop_floor_double, NW_FP_F64, 0xe44e85d3 },
    { "ceil(x)", nw_fpop_ceil_double, NW_FP_F64, 0x7190b309 },
    { "trunc(x)", nw_fpop_trunc_double, NW_FP_F64, 0x2d964758 },
    { "round(x)", nw_fpop_round_double, NW_FP_F64, 0x0cbb47c0 },
    { "fmin(x, y)", nw_fpop_fmin_double, NW_FP_F64, 0x5ab35ec3 },
    { "fmax(x, y)", nw_fpop_fmax_double, NW_FP_F64, 0x6628bb15 },
    { "x < y", nw_fpop_less_double, NW_FP_INT, 0x14194dc3 },
    { "x <= y", nw_fpop_less_equal_double, NW_FP_INT, 0xd98782b7 },
    { "x == y", nw_fpop_equal_double, NW_FP_INT, 0xf5ea3467 },
    { "x != y", nw_fpop_not_equal_double, NW_FP_INT, 0x25d43b61 },
    { "x < y ? x : y", nw_fpop_select_less_double, NW_FP_F64_PICK, 0x734ca770 },
    { "x > y ? x : y", nw_fpop_select_greater_double, NW_FP_F64_PICK, 0x9aeaeaa1 },
    { "(float)x", nw_fpop_double_to_float, NW_FP_F32, 0x559e6d9c },
    { "(double)a", nw_fpop_float_to_double, NW_FP_F64, 0x9edbcc6f },
    { "(int8_t)x", nw_fpop_double_to_s8, NW_FP_INT, 0x0c666eff },
    { "(uint8_t)x", nw_fpop_double_to_u8, NW_FP_INT, 0xaf43b307 },
    { "(int16_t)x", nw_fpop_double_to_s16, NW_FP_INT, 0x6f25b81c },
    { "(uint16_t)x", nw_fpop_double_to_u16, NW_FP_INT, 0x72c367bb },
    { "(int32_t)x", nw_fpop_double_to_s32, NW_FP_INT, 0xd79efa5c },
    { "(uint32_t)x", nw_fpop_double_to_u32, NW_FP_INT, 0x39ab816a },
    { "(int64_t)x", nw_fpop_double_to_s64, NW_FP_INT, 0x930e83d6 },
    { "(uint64_t)x", nw_fpop_double_to_u64, NW_FP_INT, 0x060effde },
    { "(double)(int16_t)i", nw_fpop_double_from_s16, NW_FP_F64, 0xf405876b },
    { "(double)(int32_t)i", nw_fpop_double_from_s32, NW_FP_F64, 0xffb0ae59 },
    { "(double)(uint32_t)i", nw_fpop_double_from_u32, NW_FP_F64, 0x38c240e9 },
    { "(float)(a + 0.1)", nw_fpop_through_double, NW_FP_F32, 0xacda1eb5 },
    { "(float)(a * 0.7 / 3.0)", nw_fpop_scaled_through_double, NW_FP_F32, 0xf405c848 },
    { "(int32_t)(a * 1.0000001)", nw_fpop_int_through_double, NW_FP_INT, 0x509d0458 },
};
const int nw_fpops_count = sizeof(nw_fpops) / sizeof(nw_fpops[0]);
