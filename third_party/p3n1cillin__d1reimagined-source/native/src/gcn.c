// SPDX-License-Identifier: GPL-2.0-or-later
// d1native: GCN (Sea Islands / GFX7) decoder and disassembler. Opcode numbering follows the
// AMD "Sea Islands Series Instruction Set Architecture" reference.
#include "gcn.h"

#include <stdio.h>
#include <string.h>

// ------------------------------------------------------------------------------------------
// opcode tables
#define N(x) [x]
static const char* const SOP2[64] = {
    "s_add_u32", "s_sub_u32", "s_add_i32", "s_sub_i32", "s_addc_u32", "s_subb_u32", "s_min_i32",
    "s_min_u32", "s_max_i32", "s_max_u32", "s_cselect_b32", "s_cselect_b64", NULL, NULL,
    "s_and_b32", "s_and_b64", "s_or_b32", "s_or_b64", "s_xor_b32", "s_xor_b64", "s_andn2_b32",
    "s_andn2_b64", "s_orn2_b32", "s_orn2_b64", "s_nand_b32", "s_nand_b64", "s_nor_b32", "s_nor_b64",
    "s_xnor_b32", "s_xnor_b64", "s_lshl_b32", "s_lshl_b64", "s_lshr_b32", "s_lshr_b64", "s_ashr_i32",
    "s_ashr_i64", "s_bfm_b32", "s_bfm_b64", "s_mul_i32", "s_bfe_u32", "s_bfe_i32", "s_bfe_u64",
    "s_bfe_i64", "s_cbranch_g_fork", "s_absdiff_i32",
};
static const char* const SOPK[32] = {
    "s_movk_i32", NULL, "s_cmovk_i32", "s_cmpk_eq_i32", "s_cmpk_lg_i32", "s_cmpk_gt_i32",
    "s_cmpk_ge_i32", "s_cmpk_lt_i32", "s_cmpk_le_i32", "s_cmpk_eq_u32", "s_cmpk_lg_u32",
    "s_cmpk_gt_u32", "s_cmpk_ge_u32", "s_cmpk_lt_u32", "s_cmpk_le_u32", "s_addk_i32", "s_mulk_i32",
    "s_cbranch_i_fork", "s_getreg_b32", "s_setreg_b32", NULL, "s_setreg_imm32_b32",
};
static const char* const SOP1[64] = {
    N(3) "s_mov_b32", "s_mov_b64", "s_cmov_b32", "s_cmov_b64", "s_not_b32", "s_not_b64",
    "s_wqm_b32", "s_wqm_b64", "s_brev_b32", "s_brev_b64", "s_bcnt0_i32_b32", "s_bcnt0_i32_b64",
    "s_bcnt1_i32_b32", "s_bcnt1_i32_b64", "s_ff0_i32_b32", "s_ff0_i32_b64", "s_ff1_i32_b32",
    "s_ff1_i32_b64", "s_flbit_i32_b32", "s_flbit_i32_b64", "s_flbit_i32", "s_flbit_i32_i64",
    "s_sext_i32_i8", "s_sext_i32_i16", "s_bitset0_b32", "s_bitset0_b64", "s_bitset1_b32",
    "s_bitset1_b64", "s_getpc_b64", "s_setpc_b64", "s_swappc_b64", "s_rfe_b64", NULL,
    "s_and_saveexec_b64", "s_or_saveexec_b64", "s_xor_saveexec_b64", "s_andn2_saveexec_b64",
    "s_orn2_saveexec_b64", "s_nand_saveexec_b64", "s_nor_saveexec_b64", "s_xnor_saveexec_b64",
    "s_quadmask_b32", "s_quadmask_b64", "s_movrels_b32", "s_movrels_b64", "s_movreld_b32",
    "s_movreld_b64", "s_cbranch_join", NULL, "s_abs_i32", "s_mov_fed_b32",
};
static const char* const SOPC[32] = {
    "s_cmp_eq_i32", "s_cmp_lg_i32", "s_cmp_gt_i32", "s_cmp_ge_i32", "s_cmp_lt_i32", "s_cmp_le_i32",
    "s_cmp_eq_u32", "s_cmp_lg_u32", "s_cmp_gt_u32", "s_cmp_ge_u32", "s_cmp_lt_u32", "s_cmp_le_u32",
    "s_bitcmp0_b32", "s_bitcmp1_b32", "s_bitcmp0_b64", "s_bitcmp1_b64", "s_setvskip",
};
static const char* const SOPP[32] = {
    "s_nop", "s_endpgm", "s_branch", NULL, "s_cbranch_scc0", "s_cbranch_scc1", "s_cbranch_vccz",
    "s_cbranch_vccnz", "s_cbranch_execz", "s_cbranch_execnz", "s_barrier", NULL, "s_waitcnt",
    "s_sethalt", "s_sleep", "s_setprio", "s_sendmsg", "s_sendmsghalt", "s_trap", "s_icache_inv",
    "s_incperflevel", "s_decperflevel", "s_ttracedata", "s_cbranch_cdbgsys", "s_cbranch_cdbguser",
    "s_cbranch_cdbgsys_or_user", "s_cbranch_cdbgsys_and_user",
};
static const char* const SMRD[32] = {
    "s_load_dword", "s_load_dwordx2", "s_load_dwordx4", "s_load_dwordx8", "s_load_dwordx16", NULL,
    NULL, NULL, "s_buffer_load_dword", "s_buffer_load_dwordx2", "s_buffer_load_dwordx4",
    "s_buffer_load_dwordx8", "s_buffer_load_dwordx16", N(0x1d) "s_dcache_inv_vol", "s_memtime",
    "s_dcache_inv",
};
static const char* const VOP2[64] = {
    "v_cndmask_b32", "v_readlane_b32", "v_writelane_b32", "v_add_f32", "v_sub_f32", "v_subrev_f32",
    "v_mac_legacy_f32", "v_mul_legacy_f32", "v_mul_f32", "v_mul_i32_i24", "v_mul_hi_i32_i24",
    "v_mul_u32_u24", "v_mul_hi_u32_u24", "v_min_legacy_f32", "v_max_legacy_f32", "v_min_f32",
    "v_max_f32", "v_min_i32", "v_max_i32", "v_min_u32", "v_max_u32", "v_lshr_b32", "v_lshrrev_b32",
    "v_ashr_i32", "v_ashrrev_i32", "v_lshl_b32", "v_lshlrev_b32", "v_and_b32", "v_or_b32",
    "v_xor_b32", "v_bfm_b32", "v_mac_f32", "v_madmk_f32", "v_madak_f32", "v_bcnt_u32_b32",
    "v_mbcnt_lo_u32_b32", "v_mbcnt_hi_u32_b32", "v_add_i32", "v_sub_i32", "v_subrev_i32",
    "v_addc_u32", "v_subb_u32", "v_subbrev_u32", "v_ldexp_f32", "v_cvt_pkaccum_u8_f32",
    "v_cvt_pknorm_i16_f32", "v_cvt_pknorm_u16_f32", "v_cvt_pkrtz_f16_f32", "v_cvt_pk_u16_u32",
    "v_cvt_pk_i16_i32",
};
static const char* const VOP1[128] = {
    "v_nop", "v_mov_b32", "v_readfirstlane_b32", "v_cvt_i32_f64", "v_cvt_f64_i32", "v_cvt_f32_i32",
    "v_cvt_f32_u32", "v_cvt_u32_f32", "v_cvt_i32_f32", "v_mov_fed_b32", "v_cvt_f16_f32",
    "v_cvt_f32_f16", "v_cvt_rpi_i32_f32", "v_cvt_flr_i32_f32", "v_cvt_off_f32_i4", "v_cvt_f32_f64",
    "v_cvt_f64_f32", "v_cvt_f32_ubyte0", "v_cvt_f32_ubyte1", "v_cvt_f32_ubyte2", "v_cvt_f32_ubyte3",
    "v_cvt_u32_f64", "v_cvt_f64_u32", "v_trunc_f64", "v_ceil_f64", "v_rndne_f64", "v_floor_f64",
    N(32) "v_fract_f32", "v_trunc_f32", "v_ceil_f32", "v_rndne_f32", "v_floor_f32", "v_exp_f32",
    "v_log_clamp_f32", "v_log_f32", "v_rcp_clamp_f32", "v_rcp_legacy_f32", "v_rcp_f32",
    "v_rcp_iflag_f32", "v_rsq_clamp_f32", "v_rsq_legacy_f32", "v_rsq_f32", "v_rcp_f64",
    "v_rcp_clamp_f64", "v_rsq_f64", "v_rsq_clamp_f64", "v_sqrt_f32", "v_sqrt_f64", "v_sin_f32",
    "v_cos_f32", "v_not_b32", "v_bfrev_b32", "v_ffbh_u32", "v_ffbl_b32", "v_ffbh_i32",
    "v_frexp_exp_i32_f64", "v_frexp_mant_f64", "v_fract_f64", "v_frexp_exp_i32_f32",
    "v_frexp_mant_f32", "v_clrexcp", "v_movreld_b32", "v_movrels_b32", "v_movrelsd_b32",
    "v_log_legacy_f32", "v_exp_legacy_f32",
};
static const char* const VOP3ONLY[64] = { // VOP3 opcodes 320..383
    "v_mad_legacy_f32", "v_mad_f32", "v_mad_i32_i24", "v_mad_u32_u24", "v_cubeid_f32",
    "v_cubesc_f32", "v_cubetc_f32", "v_cubema_f32", "v_bfe_u32", "v_bfe_i32", "v_bfi_b32",
    "v_fma_f32", "v_fma_f64", "v_lerp_u8", "v_alignbit_b32", "v_alignbyte_b32", "v_mullit_f32",
    "v_min3_f32", "v_min3_i32", "v_min3_u32", "v_max3_f32", "v_max3_i32", "v_max3_u32", "v_med3_f32",
    "v_med3_i32", "v_med3_u32", "v_sad_u8", "v_sad_hi_u8", "v_sad_u16", "v_sad_u32",
    "v_cvt_pk_u8_f32", "v_div_fixup_f32", "v_div_fixup_f64", "v_lshl_b64", "v_lshr_b64",
    "v_ashr_i64", "v_add_f64", "v_mul_f64", "v_min_f64", "v_max_f64", "v_ldexp_f64", "v_mul_lo_u32",
    "v_mul_hi_u32", "v_mul_lo_i32", "v_mul_hi_i32", "v_div_scale_f32", "v_div_scale_f64",
    "v_div_fmas_f32", "v_div_fmas_f64", "v_msad_u8", "v_qsad_pk_u16_u8", "v_mqsad_pk_u16_u8",
    "v_trig_preop_f64", "v_mqsad_u32_u8", "v_mad_u64_u32", "v_mad_i64_i32",
};
static const char* const MUBUF[128] = {
    "buffer_load_format_x", "buffer_load_format_xy", "buffer_load_format_xyz",
    "buffer_load_format_xyzw", "buffer_store_format_x", "buffer_store_format_xy",
    "buffer_store_format_xyz", "buffer_store_format_xyzw", "buffer_load_ubyte", "buffer_load_sbyte",
    "buffer_load_ushort", "buffer_load_sshort", "buffer_load_dword", "buffer_load_dwordx2",
    "buffer_load_dwordx4", "buffer_load_dwordx3", N(24) "buffer_store_byte", NULL,
    "buffer_store_short", NULL, "buffer_store_dword", "buffer_store_dwordx2", "buffer_store_dwordx4",
    "buffer_store_dwordx3", N(48) "buffer_atomic_swap", "buffer_atomic_cmpswap", "buffer_atomic_add",
    "buffer_atomic_sub", NULL, "buffer_atomic_smin", "buffer_atomic_umin", "buffer_atomic_smax",
    "buffer_atomic_umax", "buffer_atomic_and", "buffer_atomic_or", "buffer_atomic_xor",
    "buffer_atomic_inc", "buffer_atomic_dec", N(112) "buffer_wbinvl1_vol", "buffer_wbinvl1",
};
static const char* const MTBUF[8] = {
    "tbuffer_load_format_x", "tbuffer_load_format_xy", "tbuffer_load_format_xyz",
    "tbuffer_load_format_xyzw", "tbuffer_store_format_x", "tbuffer_store_format_xy",
    "tbuffer_store_format_xyz", "tbuffer_store_format_xyzw",
};
static const char* const MIMG[128] = {
    "image_load", "image_load_mip", "image_load_pck", "image_load_pck_sgn", "image_load_mip_pck",
    "image_load_mip_pck_sgn", N(8) "image_store", "image_store_mip", "image_store_pck",
    "image_store_mip_pck", N(14) "image_get_resinfo", "image_atomic_swap", "image_atomic_cmpswap",
    "image_atomic_add", "image_atomic_sub", NULL, "image_atomic_smin", "image_atomic_umin",
    "image_atomic_smax", "image_atomic_umax", "image_atomic_and", "image_atomic_or",
    "image_atomic_xor", "image_atomic_inc", "image_atomic_dec",
    N(32) "image_sample", "image_sample_cl", "image_sample_d", "image_sample_d_cl", "image_sample_l",
    "image_sample_b", "image_sample_b_cl", "image_sample_lz", "image_sample_c", "image_sample_c_cl",
    "image_sample_c_d", "image_sample_c_d_cl", "image_sample_c_l", "image_sample_c_b",
    "image_sample_c_b_cl", "image_sample_c_lz", "image_sample_o", "image_sample_cl_o",
    "image_sample_d_o", "image_sample_d_cl_o", "image_sample_l_o", "image_sample_b_o",
    "image_sample_b_cl_o", "image_sample_lz_o", "image_sample_c_o", "image_sample_c_cl_o",
    "image_sample_c_d_o", "image_sample_c_d_cl_o", "image_sample_c_l_o", "image_sample_c_b_o",
    "image_sample_c_b_cl_o", "image_sample_c_lz_o", "image_gather4", "image_gather4_cl", NULL, NULL,
    "image_gather4_l", "image_gather4_b", "image_gather4_b_cl", "image_gather4_lz", "image_gather4_c",
    "image_gather4_c_cl", NULL, NULL, "image_gather4_c_l", "image_gather4_c_b", "image_gather4_c_b_cl",
    "image_gather4_c_lz", "image_gather4_o", "image_gather4_cl_o", NULL, NULL, "image_gather4_l_o",
    "image_gather4_b_o", "image_gather4_b_cl_o", "image_gather4_lz_o", "image_gather4_c_o",
    "image_gather4_c_cl_o", NULL, NULL, "image_gather4_c_l_o", "image_gather4_c_b_o",
    "image_gather4_c_b_cl_o", "image_gather4_c_lz_o", "image_get_lod", N(104) "image_sample_cd",
    "image_sample_cd_cl", "image_sample_c_cd", "image_sample_c_cd_cl", "image_sample_cd_o",
    "image_sample_cd_cl_o", "image_sample_c_cd_o", "image_sample_c_cd_cl_o",
};
static const char* const VINTRP[4] = {"v_interp_p1_f32", "v_interp_p2_f32", "v_interp_mov_f32"};

static char vopc_buf[512][24];

static const char* vopc_name(unsigned op) {
    static const char* fcmp[16] = {"f", "lt", "eq", "le", "gt", "lg", "ge", "o",
                                   "u", "nge", "nlg", "ngt", "nle", "neq", "nlt", "tru"};
    static const char* icmp[8] = {"f", "lt", "eq", "le", "gt", "ne", "ge", "t"};
    if (op >= 256) return NULL;
    if (vopc_buf[op][0]) return vopc_buf[op];
    char* b = vopc_buf[op];
    if (op < 0x80) {
        static const char* kinds[8] = {"v_cmp_%s_f32", "v_cmpx_%s_f32", "v_cmp_%s_f64", "v_cmpx_%s_f64",
                                       "v_cmps_%s_f32", "v_cmpsx_%s_f32", "v_cmps_%s_f64", "v_cmpsx_%s_f64"};
        snprintf(b, 24, kinds[op >> 4], fcmp[op & 15]);
    } else {
        unsigned grp = (op - 0x80) >> 3, c = op & 7;
        static const char* kinds[16] = {"v_cmp_%s_i32", "v_cmp_class_f32", "v_cmpx_%s_i32", "v_cmpx_class_f32",
                                        "v_cmp_%s_i64", "v_cmp_class_f64", "v_cmpx_%s_i64", "v_cmpx_class_f64",
                                        "v_cmp_%s_u32", NULL, "v_cmpx_%s_u32", NULL,
                                        "v_cmp_%s_u64", NULL, "v_cmpx_%s_u64", NULL};
        if (!kinds[grp] || ((grp & 1) && c)) return NULL;
        snprintf(b, 24, kinds[grp], icmp[c]);
    }
    return b;
}

const char* gcn_op_name(int enc, unsigned op) {
#define T(tab) return op < sizeof tab / sizeof *tab ? tab[op] : NULL
    switch (enc) {
    case GCN_SOP2: T(SOP2);
    case GCN_SOPK: T(SOPK);
    case GCN_SOP1: T(SOP1);
    case GCN_SOPC: T(SOPC);
    case GCN_SOPP: T(SOPP);
    case GCN_SMRD: T(SMRD);
    case GCN_VOP2: T(VOP2);
    case GCN_VOP1: T(VOP1);
    case GCN_VOPC: return vopc_name(op);
    case GCN_VINTRP: T(VINTRP);
    case GCN_MUBUF: T(MUBUF);
    case GCN_MTBUF: T(MTBUF);
    case GCN_MIMG: T(MIMG);
    case GCN_EXP: return "exp";
    case GCN_DS: return NULL;
    case GCN_VOP3:
        if (op < 256) return vopc_name(op);
        if (op < 320) return op - 256 < 64 ? VOP2[op - 256] : NULL;
        if (op < 384) return VOP3ONLY[op - 320];
        return op - 384 < 128 ? VOP1[op - 384] : NULL;
    default: return NULL;
    }
#undef T
}

const char* gcn_enc_name(int enc) {
    static const char* n[] = {"SOP2", "SOPK", "SOP1", "SOPC", "SOPP", "SMRD", "VOP2", "VOP1", "VOPC",
                              "VOP3", "VINTRP", "DS", "MUBUF", "MTBUF", "MIMG", "EXP", "UNKNOWN"};
    return enc >= 0 && enc <= GCN_UNKNOWN ? n[enc] : "?";
}

// ------------------------------------------------------------------------------------------
// decoding
int gcn_decode(const uint32_t* code, size_t n, GcnInst* in) {
    memset(in, 0, sizeof *in);
    if (!n) return -1;
    uint32_t d = code[0];
    unsigned size = 1;
    int lit = 0;
    in->w0 = d;
    if (d >> 23 == 0x17F) { in->enc = GCN_SOPP; in->op = (d >> 16) & 0x7f; }
    else if (d >> 23 == 0x17E) { in->enc = GCN_SOPC; in->op = (d >> 16) & 0x7f; lit = (d & 0xff) == 255 || ((d >> 8) & 0xff) == 255; }
    else if (d >> 23 == 0x17D) { in->enc = GCN_SOP1; in->op = (d >> 8) & 0xff; lit = (d & 0xff) == 255; }
    else if (d >> 28 == 0xB) { in->enc = GCN_SOPK; in->op = (d >> 23) & 0x1f; lit = in->op == 21; }
    else if (d >> 30 == 2) { in->enc = GCN_SOP2; in->op = (d >> 23) & 0x7f; lit = (d & 0xff) == 255 || ((d >> 8) & 0xff) == 255; }
    else if (d >> 27 == 0x18) { in->enc = GCN_SMRD; in->op = (d >> 22) & 0x1f; lit = !((d >> 8) & 1) && (d & 0xff) == 255; }
    else if (d >> 25 == 0x3F) { in->enc = GCN_VOP1; in->op = (d >> 9) & 0xff; lit = (d & 0x1ff) == 255; }
    else if (d >> 25 == 0x3E) { in->enc = GCN_VOPC; in->op = (d >> 17) & 0xff; lit = (d & 0x1ff) == 255; }
    else if (d >> 31 == 0) { in->enc = GCN_VOP2; in->op = (d >> 25) & 0x3f; lit = (d & 0x1ff) == 255 || in->op == 32 || in->op == 33; }
    else if (d >> 26 == 0x32) { in->enc = GCN_VINTRP; in->op = (d >> 16) & 3; }
    else if (d >> 26 == 0x34) { in->enc = GCN_VOP3; in->op = (d >> 17) & 0x1ff; size = 2; }
    else if (d >> 26 == 0x36) { in->enc = GCN_DS; in->op = (d >> 18) & 0xff; size = 2; }
    else if (d >> 26 == 0x38) { in->enc = GCN_MUBUF; in->op = (d >> 18) & 0x7f; size = 2; }
    else if (d >> 26 == 0x3A) { in->enc = GCN_MTBUF; in->op = (d >> 16) & 7; size = 2; }
    else if (d >> 26 == 0x3C) { in->enc = GCN_MIMG; in->op = (d >> 18) & 0x7f; size = 2; }
    else if (d >> 26 == 0x3E) { in->enc = GCN_EXP; in->op = 0; size = 2; }
    else { in->enc = GCN_UNKNOWN; in->op = d >> 24; }
    if (size == 2) {
        if (n < 2) return -1;
        in->w1 = code[1];
    }
    if (lit) {
        if (n < size + 1) return -1;
        in->literal = code[size];
        in->has_literal = 1;
        size++;
    }
    in->dwords = size;
    return in->enc == GCN_UNKNOWN ? -1 : 0;
}

int gcn_is_end(const GcnInst* in) {
    return (in->enc == GCN_SOPP && in->op == 1) || (in->enc == GCN_SOP1 && in->op == 32);
}

// ------------------------------------------------------------------------------------------
// disassembly
typedef struct { char* p; size_t left; } Out;

static void put(Out* o, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
#include <stdarg.h>
static void put(Out* o, const char* fmt, ...) {
    va_list a;
    va_start(a, fmt);
    int n = vsnprintf(o->p, o->left, fmt, a);
    va_end(a);
    if (n < 0) return;
    if ((size_t)n >= o->left) n = (int)o->left - 1;
    o->p += n;
    o->left -= n;
}

static float as_float(uint32_t v) { float f; memcpy(&f, &v, 4); return f; }

// A scalar or vector source operand (9-bit field; 0..255 scalar space, 256+ VGPRs). count is the
// number of consecutive registers (1, 2, 4...).
static void operand(Out* o, unsigned s, unsigned count, uint32_t literal) {
    if (s >= 256) {
        if (count == 1) put(o, "v%u", s - 256);
        else put(o, "v[%u:%u]", s - 256, s - 256 + count - 1);
        return;
    }
    if (s <= 103) {
        if (count == 1) put(o, "s%u", s);
        else put(o, "s[%u:%u]", s, s + count - 1);
        return;
    }
    if (s >= 112 && s <= 123) { put(o, count == 1 ? "ttmp%u" : "ttmp[%u:...]", s - 112); return; }
    if (s >= 129 && s <= 192) { put(o, "%u", s - 128); return; }
    if (s >= 193 && s <= 208) { put(o, "-%u", s - 192); return; }
    switch (s) {
    case 104: put(o, count == 2 ? "flat_scratch" : "flat_scratch_lo"); return;
    case 105: put(o, "flat_scratch_hi"); return;
    case 106: put(o, count == 2 ? "vcc" : "vcc_lo"); return;
    case 107: put(o, "vcc_hi"); return;
    case 108: put(o, count == 2 ? "tba" : "tba_lo"); return;
    case 109: put(o, "tba_hi"); return;
    case 110: put(o, count == 2 ? "tma" : "tma_lo"); return;
    case 111: put(o, "tma_hi"); return;
    case 124: put(o, "m0"); return;
    case 126: put(o, count == 2 ? "exec" : "exec_lo"); return;
    case 127: put(o, "exec_hi"); return;
    case 128: put(o, "0"); return;
    case 240: put(o, "0.5"); return;
    case 241: put(o, "-0.5"); return;
    case 242: put(o, "1.0"); return;
    case 243: put(o, "-1.0"); return;
    case 244: put(o, "2.0"); return;
    case 245: put(o, "-2.0"); return;
    case 246: put(o, "4.0"); return;
    case 247: put(o, "-4.0"); return;
    case 251: put(o, "vccz"); return;
    case 252: put(o, "execz"); return;
    case 253: put(o, "scc"); return;
    case 254: put(o, "lds_direct"); return;
    case 255:
        put(o, "0x%08x", literal);
        if ((literal & 0x7f800000) != 0x7f800000 && literal > 0x3000000) put(o, " (%g)", as_float(literal));
        return;
    default: put(o, "src%u", s); return;
    }
}

// 64-bit operands of scalar ops: an opcode name ending in 64 (with exceptions for shift counts)
static int is64(const char* name) {
    size_t n = strlen(name);
    return n > 2 && (!strcmp(name + n - 3, "b64") || !strcmp(name + n - 3, "u64") || !strcmp(name + n - 3, "i64"));
}

static void sop2(Out* o, const GcnInst* in, const char* name) {
    int w = is64(name) ? 2 : 1;
    int w1 = w;
    if (strstr(name, "lshl_b64") || strstr(name, "lshr_b64") || strstr(name, "ashr_i64") || strstr(name, "bfe_"))
        w1 = 1;
    if (!strcmp(name, "s_bfm_b64")) w = 1, w1 = 1;
    operand(o, (in->w0 >> 16) & 0x7f, strcmp(name, "s_bfm_b64") ? w : 2, 0);
    put(o, ", ");
    operand(o, in->w0 & 0xff, w, in->literal);
    put(o, ", ");
    operand(o, (in->w0 >> 8) & 0xff, w1, in->literal);
}

static void vop3(Out* o, const GcnInst* in, const char* name) {
    uint32_t w0 = in->w0, w1 = in->w1;
    unsigned op = in->op;
    unsigned vdst = w0 & 0xff, abs = (w0 >> 8) & 7, clamp = (w0 >> 11) & 1;
    unsigned src[3] = {w1 & 0x1ff, (w1 >> 9) & 0x1ff, (w1 >> 18) & 0x1ff};
    unsigned omod = (w1 >> 27) & 3, neg = (w1 >> 29) & 7;
    int nsrc = 2, is_cmp = op < 256;
    // VOP3b: a scalar carry/condition destination next to the vector one
    int vop3b = op == 256 + 37 || op == 256 + 38 || op == 256 + 39 || op == 256 + 40 || op == 256 + 41 ||
                op == 256 + 42 || op == 365 || op == 366;
    if (op >= 384) nsrc = 1;
    else if (op >= 320) {
        nsrc = 3;
        if (op == 353 || op == 354 || op == 355 || (op >= 356 && op <= 364) || op == 372) nsrc = 2;
    } else if (op >= 256) {
        unsigned v2 = op - 256;
        nsrc = (v2 == 0 || v2 == 40 || v2 == 41 || v2 == 42) ? 3 : 2; // cndmask/addc/subb take a mask
    }
    int wide = strstr(name, "_f64") || strstr(name, "_b64") || strstr(name, "_i64") || strstr(name, "_u64");
    if (is_cmp) {
        operand(o, vdst, 2, 0);
    } else {
        put(o, wide && !strstr(name, "cvt_") ? "v[%u:%u]" : "v%u", vdst, vdst + 1);
        if (vop3b) { put(o, ", "); operand(o, (w0 >> 8) & 0x7f, 2, 0); abs = 0; }
    }
    for (int i = 0; i < nsrc; i++) {
        put(o, ", ");
        if (neg & (1 << i)) put(o, "-");
        if (abs & (1 << i)) put(o, "|");
        int cnt = (wide && !(op >= 256 && op < 320 && i == 2)) ? 2 : 1;
        if (op >= 256 && op < 320 && i == 2) cnt = 2; // a VOP2 mask is an SGPR pair
        if (op == 353 || op == 354 || op == 355) cnt = i == 0 ? 2 : 1;
        operand(o, src[i], cnt, 0);
        if (abs & (1 << i)) put(o, "|");
    }
    if (clamp) put(o, " clamp");
    if (omod) put(o, omod == 1 ? " mul:2" : omod == 2 ? " mul:4" : " div:2");
}

static void mimg(Out* o, const GcnInst* in) {
    uint32_t w0 = in->w0, w1 = in->w1;
    unsigned dmask = (w0 >> 8) & 15, n = __builtin_popcount(dmask);
    if (!n) n = 1;
    unsigned vdata = (w1 >> 8) & 0xff, vaddr = w1 & 0xff;
    if (n == 1) put(o, "v%u", vdata); else put(o, "v[%u:%u]", vdata, vdata + n - 1);
    put(o, ", v[%u:...], s[%u:%u]", vaddr, ((w1 >> 16) & 0x1f) * 4, ((w1 >> 16) & 0x1f) * 4 + 7);
    if (in->op >= 32) put(o, ", s[%u:%u]", ((w1 >> 21) & 0x1f) * 4, ((w1 >> 21) & 0x1f) * 4 + 3);
    put(o, " dmask:0x%x", dmask);
    if ((w0 >> 12) & 1) put(o, " unorm");
    if ((w0 >> 13) & 1) put(o, " glc");
    if ((w0 >> 14) & 1) put(o, " da");
    if ((w0 >> 16) & 1) put(o, " tfe");
    if ((w0 >> 25) & 1) put(o, " slc");
}

static void mubuf(Out* o, const GcnInst* in, int mt) {
    uint32_t w0 = in->w0, w1 = in->w1;
    unsigned vaddr = w1 & 0xff, vdata = (w1 >> 8) & 0xff, srsrc = ((w1 >> 16) & 0x1f) * 4;
    unsigned soff = (w1 >> 24) & 0xff;
    int n = 1;
    const char* name = mt ? MTBUF[in->op & 7] : (in->op < 128 ? MUBUF[in->op] : NULL);
    if (name) {
        if (strstr(name, "xyzw") || strstr(name, "x4")) n = 4;
        else if (strstr(name, "xyz") || strstr(name, "x3")) n = 3;
        else if (strstr(name, "xy") || strstr(name, "x2")) n = 2;
    }
    if (n == 1) put(o, "v%u", vdata); else put(o, "v[%u:%u]", vdata, vdata + n - 1);
    put(o, ", v%u, s[%u:%u], ", vaddr, srsrc, srsrc + 3);
    operand(o, soff, 1, 0);
    if ((w0 >> 12) & 1) put(o, " offen");
    if ((w0 >> 13) & 1) put(o, " idxen");
    if (w0 & 0xfff) put(o, " offset:%u", w0 & 0xfff);
    if ((w0 >> 14) & 1) put(o, " glc");
    if (!mt && ((w0 >> 15) & 1)) put(o, " addr64");
    if (mt) put(o, " dfmt:%u nfmt:%u", (w0 >> 19) & 15, (w0 >> 23) & 7);
}

static void sopp(Out* o, const GcnInst* in, uint32_t pc) {
    unsigned op = in->op;
    int16_t imm = (int16_t)(in->w0 & 0xffff);
    if (op == 12) { // s_waitcnt
        unsigned v = in->w0 & 0xffff, vm = v & 15, exp = (v >> 4) & 7, lgkm = (v >> 8) & 31;
        int any = 0;
        if (vm != 15) { put(o, "vmcnt(%u)", vm); any = 1; }
        if (exp != 7) { put(o, "%sexpcnt(%u)", any ? " " : "", exp); any = 1; }
        if (lgkm != 31) { put(o, "%slgkmcnt(%u)", any ? " " : "", lgkm); any = 1; }
        if (!any) put(o, "0x%x", v);
    } else if (op == 2 || (op >= 4 && op <= 9) || (op >= 23 && op <= 26)) {
        put(o, "0x%x", pc + 4 + imm * 4);
    } else if (op != 1 && op != 10 && imm) {
        put(o, "%d", imm);
    }
}

char* gcn_disasm(const GcnInst* in, uint32_t pc, char* buf, size_t len) {
    Out o = {buf, len};
    buf[0] = 0;
    const char* name = gcn_op_name(in->enc, in->op);
    if (!name) {
        put(&o, "%s_op%u", gcn_enc_name(in->enc), in->op);
        if (in->enc == GCN_DS) put(&o, " (ds)");
        return buf;
    }
    put(&o, "%-22s ", name);
    uint32_t w0 = in->w0;
    switch (in->enc) {
    case GCN_SOP2: sop2(&o, in, name); break;
    case GCN_SOPK:
        operand(&o, (w0 >> 16) & 0x7f, 1, 0);
        put(&o, ", 0x%x", w0 & 0xffff);
        if (in->has_literal) put(&o, ", 0x%08x", in->literal);
        break;
    case GCN_SOP1: {
        int w = is64(name) || strstr(name, "saveexec") || !strcmp(name, "s_getpc_b64") ? 2 : 1;
        if (strstr(name, "pc_b64") && strcmp(name, "s_getpc_b64")) {
            if (!strcmp(name, "s_swappc_b64")) { operand(&o, (w0 >> 16) & 0x7f, 2, 0); put(&o, ", "); }
            operand(&o, w0 & 0xff, 2, in->literal);
        } else if (!strcmp(name, "s_getpc_b64")) {
            operand(&o, (w0 >> 16) & 0x7f, 2, 0);
        } else {
            int wd = strstr(name, "bcnt") || strstr(name, "ff0") || strstr(name, "ff1") || strstr(name, "flbit") ? 1 : w;
            operand(&o, (w0 >> 16) & 0x7f, wd, 0);
            put(&o, ", ");
            operand(&o, w0 & 0xff, w, in->literal);
        }
        break;
    }
    case GCN_SOPC: {
        int w = strstr(name, "b64") ? 2 : 1;
        operand(&o, w0 & 0xff, w, in->literal);
        put(&o, ", ");
        operand(&o, (w0 >> 8) & 0xff, 1, in->literal);
        break;
    }
    case GCN_SOPP: sopp(&o, in, pc); break;
    case GCN_SMRD: {
        unsigned n = in->op == 0 || in->op == 8 ? 1 : in->op == 1 || in->op == 9 ? 2 : in->op == 2 || in->op == 10 ? 4
                   : in->op == 3 || in->op == 11 ? 8 : 16;
        unsigned sdst = (w0 >> 15) & 0x7f, sbase = ((w0 >> 9) & 0x3f) * 2;
        if (in->op >= 0x1d) { if (in->op == 0x1e) operand(&o, sdst, 2, 0); break; }
        operand(&o, sdst, n, 0);
        put(&o, ", s[%u:%u], ", sbase, sbase + (in->op >= 8 ? 3 : 1));
        if ((w0 >> 8) & 1) put(&o, "0x%x", (w0 & 0xff) * 4);
        else if (in->has_literal) put(&o, "0x%x", in->literal * 4);
        else operand(&o, w0 & 0xff, 1, 0);
        break;
    }
    case GCN_VOP2: {
        unsigned op = in->op, vdst = (w0 >> 17) & 0xff, src0 = w0 & 0x1ff, vsrc1 = (w0 >> 9) & 0xff;
        put(&o, "v%u, ", vdst);
        if (op == 37 || op == 38 || op == 39 || op == 40 || op == 41 || op == 42) put(&o, "vcc, ");
        if (op == 1) { put(&o, "v%u, ", src0 - 256); operand(&o, vsrc1, 1, 0); break; } // readlane
        operand(&o, src0, 1, in->literal);
        if (op == 32) put(&o, ", 0x%08x (%g)", in->literal, as_float(in->literal));
        put(&o, ", v%u", vsrc1);
        if (op == 33) put(&o, ", 0x%08x (%g)", in->literal, as_float(in->literal));
        if (op == 0 || op == 40 || op == 41 || op == 42) put(&o, ", vcc");
        break;
    }
    case GCN_VOP1: {
        int wd = strstr(name, "_f64") && !strstr(name, "cvt_f32_f64") && !strstr(name, "cvt_i32_f64") &&
                 !strstr(name, "cvt_u32_f64") && !strstr(name, "frexp_exp");
        int ws = strstr(name, "_f64") && !strstr(name, "cvt_f64_");
        if (in->op == 0) break;
        put(&o, wd ? "v[%u:%u], " : "v%u, ", (w0 >> 17) & 0xff, ((w0 >> 17) & 0xff) + 1);
        operand(&o, w0 & 0x1ff, ws ? 2 : 1, in->literal);
        break;
    }
    case GCN_VOPC:
        put(&o, "vcc, ");
        operand(&o, w0 & 0x1ff, strstr(name, "64") ? 2 : 1, in->literal);
        put(&o, ", v%u", (w0 >> 9) & 0xff);
        break;
    case GCN_VOP3: vop3(&o, in, name); break;
    case GCN_VINTRP: {
        unsigned vdst = (w0 >> 18) & 0xff, attr = (w0 >> 10) & 0x3f, chan = (w0 >> 8) & 3, vsrc = w0 & 0xff;
        static const char ch[] = "xyzw";
        if (in->op == 2) put(&o, "v%u, %s, attr%u.%c", vdst, vsrc == 0 ? "p10" : vsrc == 1 ? "p20" : "p0", attr, ch[chan]);
        else put(&o, "v%u, v%u, attr%u.%c", vdst, vsrc, attr, ch[chan]);
        break;
    }
    case GCN_MUBUF: mubuf(&o, in, 0); break;
    case GCN_MTBUF: mubuf(&o, in, 1); break;
    case GCN_MIMG: mimg(&o, in); break;
    case GCN_EXP: {
        unsigned en = w0 & 15, tgt = (w0 >> 4) & 0x3f, compr = (w0 >> 10) & 1, done = (w0 >> 11) & 1, vm = (w0 >> 12) & 1;
        if (tgt <= 7) put(&o, "mrt%u", tgt);
        else if (tgt == 8) put(&o, "mrtz");
        else if (tgt == 9) put(&o, "null");
        else if (tgt >= 12 && tgt <= 15) put(&o, "pos%u", tgt - 12);
        else if (tgt >= 32 && tgt <= 63) put(&o, "param%u", tgt - 32);
        else put(&o, "tgt%u", tgt);
        for (int i = 0; i < 4; i++) {
            if (en & (1 << i)) put(&o, ", v%u", (in->w1 >> (i * 8)) & 0xff);
            else put(&o, ", off");
        }
        if (compr) put(&o, " compr");
        if (done) put(&o, " done");
        if (vm) put(&o, " vm");
        break;
    }
    default: break;
    }
    // trim the padding if there were no operands
    while (o.p > buf && o.p[-1] == ' ') *--o.p = 0;
    return buf;
}
