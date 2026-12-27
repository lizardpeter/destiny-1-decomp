// SPDX-License-Identifier: GPL-2.0-or-later
// GCN (PS4) texture tiling: micro (1D) and macro (2D) tiled layouts, read back to linear rows.
// Written from the documented GCN address formulas (pipe/bank swizzles, tile splits, macro tile
// modes); 1 sample, thin (non-3D) modes only. The 1D thick mode used by volumes is in draw.c.
// The macro tile mode table, tile splits and pipe/bank equations for the PS4's GPU are the ones in
// shadPS4 (GPL-2.0-or-later: video_core/amdgpu/tiling.cpp and host_shaders/tiling.comp);
// tools/gcn_tile_test.c holds fingerprints of the addresses that code computes.
#include "gcn_tile.h"
#include <string.h>

enum { MT_DISPLAY = 0, MT_THIN = 1, MT_DEPTH = 2 };

typedef struct {
    int ok, macro, micro;          // micro tile order
    u32 bpe, split;                // bytes per element, tile split (bytes)
    u32 bankh, banks, bank_bits, aspect;
    u32 mpitch, mheight;           // macro tile extent in elements
    u32 micro_bytes, macro_bytes;  // after the split
    u32 spt;                       // slices per tile (tile split)
    u32 ix[8], iy[8];              // pixel index bits within a micro tile, per x / y (0..7)
} Mode;

static u32 bitw(u32 v) { u32 n = 0; while (v) { n++; v >>= 1; } return n; }

// pixel number within an 8x8 micro tile, split into the x part and the y part (disjoint bits)
static void micro_order(Mode* M) {
    // bit positions of x0 x1 x2 y0 y1 y2 in the pixel number
    int px[3], py[3];
    if (M->micro == MT_DISPLAY) {
        switch (M->bpe) {
        case 1: px[0] = 0; px[1] = 1; px[2] = 2; py[1] = 3; py[0] = 4; py[2] = 5; break;
        case 2: px[0] = 0; px[1] = 1; px[2] = 2; py[0] = 3; py[1] = 4; py[2] = 5; break;
        case 4: px[0] = 0; px[1] = 1; py[0] = 2; px[2] = 3; py[1] = 4; py[2] = 5; break;
        case 8: px[0] = 0; py[0] = 1; px[1] = 2; px[2] = 3; py[1] = 4; py[2] = 5; break;
        default: px[0] = 0; py[0] = 1; px[1] = 2; py[1] = 3; px[2] = 4; py[2] = 5; break;
        }
    } else {
        px[0] = 0; py[0] = 1; px[1] = 2; py[1] = 3; px[2] = 4; py[2] = 5;
    }
    for (u32 v = 0; v < 8; v++) {
        M->ix[v] = M->iy[v] = 0;
        for (int b = 0; b < 3; b++) {
            if (v >> b & 1) { M->ix[v] |= 1u << px[b]; M->iy[v] |= 1u << py[b]; }
        }
    }
}

static int mode_of(u32 tile, u32 bpe, Mode* M) {
    memset(M, 0, sizeof *M);
    M->bpe = bpe;
    switch (tile) {
    case 0: case 1: case 2: case 3: case 4: M->macro = 1; M->micro = MT_DEPTH; break;
    case 5: M->micro = MT_DEPTH; break;
    case 9: M->micro = MT_DISPLAY; break;
    case 10: M->macro = 1; M->micro = MT_DISPLAY; break;
    case 13: M->micro = MT_THIN; break;
    case 14: M->macro = 1; M->micro = MT_THIN; break;
    default: return 0;
    }
    if (bpe != 1 && bpe != 2 && bpe != 4 && bpe != 8 && bpe != 16) return 0;
    micro_order(M);
    M->micro_bytes = 64 * bpe;
    M->ok = 1;
    if (!M->macro) return 1;
    // tile split: depth modes have a fixed one, colour modes take 2 samples' worth (256 at least)
    static const u32 depth_split[5] = {64, 128, 256, 512, 1024};
    u32 split = M->micro == MT_DEPTH ? depth_split[tile] : (2 * M->micro_bytes > 256 ? 2 * M->micro_bytes : 256);
    if (split > 1024) split = 1024;
    M->split = split;
    u32 tile_bytes = split < M->micro_bytes ? split : M->micro_bytes;
    u32 idx = bitw(tile_bytes / 64) - 1;  // macro tile mode 0..4
    static const u8 bh[5] = {4, 2, 1, 1, 1}, nb[5] = {16, 16, 16, 16, 8}, asp[5] = {4, 2, 2, 2, 1};
    M->bankh = bh[idx]; M->banks = nb[idx]; M->aspect = asp[idx];
    M->bank_bits = bitw(M->banks) - 1;
    // 8 pipes (P8_32x32_16x16), bank width 1
    M->mpitch = 8 * 1 * 8 * M->aspect;
    M->mheight = 8 * M->bankh * M->banks / M->aspect;
    M->spt = 1;
    if (M->micro_bytes > split) { M->spt = M->micro_bytes / split; M->micro_bytes = split; }
    M->macro_bytes = M->micro_bytes * (M->mpitch / 8) * (M->mheight / 8) / (8 * M->banks);
    return 1;
}

int gcn_tile_supported(u32 tile) { Mode M; return mode_of(tile, 4, &M); }

#ifdef GCN_TILE_REFERENCE
int gcn_tile_macro_extent(u32 tile, u32 bpe, u32* w, u32* h) {
    Mode M;
    if (!mode_of(tile, bpe, &M) || !M.macro) return 0;
    *w = M.mpitch; *h = M.mheight;
    return 1;
}
#endif

// layout of one mip level (sizes in elements): padded pitch and height, bytes per slice,
// and whether this level of a macro tiled surface falls back to micro tiling
int gcn_tile_level(u32 tile, u32 bpe, u32 ew, u32 eh, u32 level, GcnLevel* out) {
    Mode M;
    if (!mode_of(tile, bpe, &M)) return -1;
    out->micro = 1;
    if (M.macro && (level == 0 || (ew >= M.mpitch && eh >= M.mheight))) {
        out->micro = 0;
        out->pitch = (ew + M.mpitch - 1) / M.mpitch * M.mpitch;
        out->height = (eh + M.mheight - 1) / M.mheight * M.mheight;
        out->bytes = (u64)out->pitch * out->height * bpe;
        return 0;
    }
    u32 p = (ew + 7) & ~7u, h = (eh + 7) & ~7u;
    while (((u64)p * h * bpe) % 256) p += 8;  // a micro tiled level is a whole number of 256-byte blocks
    out->pitch = p;
    out->height = h;
    out->bytes = (u64)p * h * bpe;
    return 0;
}

#ifdef GCN_TILE_REFERENCE  // per-element address functions: the tests compare gcn_untile with them
// reference: byte offset of element (x, y) of slice `slice` of a macro tiled level
u64 gcn_tile_addr_macro(u32 tile, u32 bpe, u32 x, u32 y, u32 slice, u32 pitch, u32 height, u32 bank_swizzle) {
    Mode M;
    if (!mode_of(tile, bpe, &M) || !M.macro) return 0;
    u32 pix = M.ix[x & 7] | M.iy[y & 7];
    u32 elem = pix * bpe, tss = 0;
    if (M.spt > 1) { tss = elem / M.split; elem %= M.split; }
    u32 mpr = pitch / M.mpitch;
    u64 macro_off = ((u64)(y / M.mheight) * mpr + x / M.mpitch) * M.macro_bytes;
    u64 slice_bytes = (u64)mpr * (height / M.mheight) * M.macro_bytes;
    u64 slice_off = slice_bytes * (tss + (u64)M.spt * slice);
    u32 tile_off = ((y / 8) % M.bankh) * M.micro_bytes;  // bank width 1: no column term
    u64 total = slice_off + macro_off + elem + tile_off;
    u32 tx = x / 8, ty = y / 8;
#define B(v, n) (((v) >> (n)) & 1)
    u32 pipe = (B(tx, 0) ^ B(ty, 0) ^ B(tx, 1)) | (B(tx, 1) ^ B(ty, 1)) << 1 | (B(tx, 2) ^ B(ty, 2)) << 2;
    u32 bx = x / 8 / 8, by = y / 8 / M.bankh, bank = 0;
    switch (M.banks) {
    case 16: bank = (B(bx, 0) ^ B(by, 3)) | (B(bx, 1) ^ B(by, 2) ^ B(by, 3)) << 1 | (B(bx, 2) ^ B(by, 1)) << 2 | (B(bx, 3) ^ B(by, 0)) << 3; break;
    case 8: bank = (B(bx, 0) ^ B(by, 2)) | (B(bx, 1) ^ B(by, 1) ^ B(by, 2)) << 1 | (B(bx, 2) ^ B(by, 0)) << 2; break;
    case 4: bank = (B(bx, 0) ^ B(by, 1)) | (B(bx, 1) ^ B(by, 0)) << 1; break;
    case 2: bank = B(bx, 0) ^ B(by, 0); break;
    }
#undef B
    u32 slice_rot = (M.banks / 2 - 1) * slice;
    u32 split_rot = (M.banks / 2 + 1) * tss;
    bank ^= bank_swizzle + slice_rot;
    bank ^= split_rot;
    bank &= M.banks - 1;
    return (total & 255) | (u64)pipe << 8 | (u64)bank << 11 | (total >> 8) << (11 + M.bank_bits);
}

// reference: byte offset of element (x, y) in a micro tiled level
u64 gcn_tile_addr_micro(u32 tile, u32 bpe, u32 x, u32 y, u32 pitch) {
    Mode M;
    if (!mode_of(tile, bpe, &M)) return 0;
    return ((u64)(y / 8) * (pitch / 8) + x / 8) * 64 * bpe + (u64)(M.ix[x & 7] | M.iy[y & 7]) * bpe;
}
#endif

static inline void cp(u8* d, const u8* s, u32 bpe) {
    switch (bpe) {
    case 1: *d = *s; break;
    case 2: memcpy(d, s, 2); break;
    case 4: memcpy(d, s, 4); break;
    case 8: memcpy(d, s, 8); break;
    default: memcpy(d, s, 16); break;
    }
}

// One whole 8x8 tile: off[] holds its elements' offsets from p, `step` neighbours in a row lie together.
static inline __attribute__((always_inline)) void cp_tile(u8* d, const u8* p, u64 stride, const u32* off, u32 step, u32 bytes) {
    for (u32 y = 0; y < 8; y++, d += stride, off += 8)
        for (u32 x = 0; x < 8; x += step) __builtin_memcpy(d + x / step * bytes, p + off[x], bytes);
}
static void untile_tile(u8* d, const u8* p, u64 stride, const u32* off, u32 step, u32 bytes) {
    switch (bytes) {  // constant sizes: each case is plain loads and stores
    case 1: cp_tile(d, p, stride, off, step, 1); break;
    case 2: cp_tile(d, p, stride, off, step, 2); break;
    case 4: cp_tile(d, p, stride, off, step, 4); break;
    case 8: cp_tile(d, p, stride, off, step, 8); break;
    case 16: cp_tile(d, p, stride, off, step, 16); break;
    default: cp_tile(d, p, stride, off, step, 32); break;
    }
}
// Offsets of a tile's elements within it (`shift`: where the bytes above 256 go in a macro tiled
// surface, 8 in a micro tiled one, where they just follow). Returns how many neighbours to copy at once.
static u32 tile_offsets(const Mode* M, u32 bpe, u32 shift, u32 off[64]) {
    u32 pairs = 2;
    for (u32 i = 0; i < 64; i++) {
        u32 e = (u32)(M->ix[i & 7] | M->iy[i >> 3]) * bpe;
        off[i] = (e & 255) + ((e >> 8) << shift);
        if ((i & 1) && off[i] != off[i - 1] + bpe) pairs = 1;
    }
    return pairs;
}

// Untile one slice of one level into packed rows of w elements. `src` points at the level's
// first slice for macro tiling (the slice index takes part in the bank rotation and offset) and
// at this slice for micro tiling.
void gcn_untile(u8* dst, const u8* src, u64 src_len, u32 w, u32 h, const GcnLevel* lv, u32 tile, u32 bpe, u32 slice,
                u32 bank_swizzle, u32* scratch) {
    Mode M;
    if (!mode_of(tile, bpe, &M)) return;
    if (!M.macro || lv->micro) {
        u32 tpr = lv->pitch / 8;
        u32 fw = 0, fh = 0;  // whole tiles done at once, when all of the level is there
        if (src_len >= lv->bytes && w <= lv->pitch && h <= lv->height) {
            u32 off[64], step = tile_offsets(&M, bpe, 8, off);
            fw = w & ~7u; fh = h & ~7u;
            for (u32 y = 0; y < fh; y += 8)
                for (u32 x = 0; x < fw; x += 8)
                    untile_tile(dst + ((u64)y * w + x) * bpe, src + ((u64)(y >> 3) * tpr + (x >> 3)) * 64 * bpe,
                                (u64)w * bpe, off, step, step * bpe);
        }
        for (u32 y = 0; y < h; y++) {
            u64 row = (u64)(y >> 3) * tpr * 64 * bpe;
            u32 iy = M.iy[y & 7];
            u32 x0 = y < fh ? fw : 0;
            u8* d = dst + ((u64)y * w + x0) * bpe;
            for (u32 x = x0; x < w; x++, d += bpe) {
                u64 o = row + ((u64)(x >> 3) * 64 + (M.ix[x & 7] | iy)) * bpe;
                if (o + bpe <= src_len) cp(d, src + o, bpe);
            }
        }
        return;
    }
    // The address splits into an x part and a y part: offsets add, pipe and bank bits xor, and the
    // tile split slice (bits of the pixel number, disjoint between x and y) adds. Work out the
    // x parts once per row of the level (scratch: 4 words per column).
    u32 mpr = lv->pitch / M.mpitch;
    u64 slice_bytes = (u64)mpr * (lv->height / M.mheight) * M.macro_bytes;
    u32* ax = scratch;            // offset part
    u32* tx_ = scratch + w;       // tile split slice part
    u32* px = scratch + 2 * w;    // pipe part
    u32* bxp = scratch + 3 * w;   // bank part
    u32 shs = M.spt > 1 ? bitw(M.split) - 1 : 31;
    for (u32 x = 0; x < w; x++) {
        u32 e = M.ix[x & 7] * bpe;
        u32 ts = M.spt > 1 ? e >> shs : 0;
        if (M.spt > 1) e &= M.split - 1;
        ax[x] = (x / M.mpitch) * M.macro_bytes + e;
        tx_[x] = ts;
        u32 t = x / 8, b = x / 64;
        px[x] = ((t & 1) ^ (t >> 1 & 1)) | (t >> 1 & 1) << 1 | (t >> 2 & 1) << 2;
        bxp[x] = M.banks == 16 ? (b & 15) : M.banks == 8 ? (b & 7) : M.banks == 4 ? (b & 3) : (b & 1);
    }
    u32 slice_rot = (M.banks / 2 - 1) * slice;
    u32 bshift = 11 + M.bank_bits;
    // Without a tile split a whole tile lies in one pipe and bank: its address once, then the offsets.
    u32 fw = 0, fh = 0, off[64], step = 1;
    if (M.spt == 1 && src_len >= lv->bytes * (slice + 1ull) && w <= lv->pitch && h <= lv->height) {
        step = tile_offsets(&M, bpe, bshift, off);
        fw = w & ~7u; fh = h & ~7u;
    }
    for (u32 y = 0; y < h; y++) {
        u32 e = M.iy[y & 7] * bpe;
        u32 ts_y = M.spt > 1 ? e >> shs : 0;
        if (M.spt > 1) e &= M.split - 1;
        u64 ay = (u64)(y / M.mheight) * mpr * M.macro_bytes + e + ((y / 8) % M.bankh) * M.micro_bytes;
        u32 ty = y / 8, by = y / 8 / M.bankh;
#define B(v, n) (((v) >> (n)) & 1)
        u32 py = B(ty, 0) | B(ty, 1) << 1 | B(ty, 2) << 2, bank_y = 0;
        switch (M.banks) {
        case 16: bank_y = B(by, 3) | (B(by, 2) ^ B(by, 3)) << 1 | B(by, 1) << 2 | B(by, 0) << 3; break;
        case 8: bank_y = B(by, 2) | (B(by, 1) ^ B(by, 2)) << 1 | B(by, 0) << 2; break;
        case 4: bank_y = B(by, 1) | B(by, 0) << 1; break;
        case 2: bank_y = B(by, 0); break;
        }
#undef B
        if (y < fh && !(y & 7))
            for (u32 x = 0; x < fw; x += 8) {  // (e, the element's own offset, is 0 here)
                u64 total = slice_bytes * slice + ay + ax[x];
                u32 bank = ((bxp[x] ^ bank_y) ^ (bank_swizzle + slice_rot)) & (M.banks - 1);
                u64 o = (total & 255) | (u64)(px[x] ^ py) << 8 | (u64)bank << 11 | (total >> 8) << bshift;
                untile_tile(dst + ((u64)y * w + x) * bpe, src + o, (u64)w * bpe, off, step, step * bpe);
            }
        u32 x0 = y < fh ? fw : 0;
        u8* d = dst + ((u64)y * w + x0) * bpe;
        for (u32 x = x0; x < w; x++, d += bpe) {
            u32 tss = tx_[x] + ts_y;
            u64 total = slice_bytes * (tss + (u64)M.spt * slice) + ay + ax[x];
            u32 bank = ((bxp[x] ^ bank_y) ^ (bank_swizzle + slice_rot)) ^ ((M.banks / 2 + 1) * tss);
            bank &= M.banks - 1;
            u64 o = (total & 255) | (u64)(px[x] ^ py) << 8 | (u64)bank << 11 | (total >> 8) << bshift;
            if (o + bpe <= src_len) cp(d, src + o, bpe);
        }
    }
}

// as shadPS4's ImageSizeLinearAligned (video_core/texture_cache/tile.h): pitch a multiple of 8 elements or 64 bytes,
// grown until a slice is a multiple of 256 bytes (at least 64 elements)
u32 gcn_linear_pitch(u32 w, u32 h, u32 bpe) {
    u32 al = 64 / bpe > 8 ? 64 / bpe : 8, slice = 256 / bpe > 64 ? 256 / bpe : 64;
    u32 p = (w + al - 1) / al * al;
    while ((u64)p * h % slice) p += al;
    return p;
}
