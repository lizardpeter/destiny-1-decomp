// SPDX-License-Identifier: GPL-2.0-or-later
// Checks src/gcn_tile.c: every tile mode's address is a one-to-one map over the padded level, the
// fast untiler agrees with the plain address functions, and those agree with shadPS4's.
//   gcc -O2 -DGCN_TILE_REFERENCE -Isrc -o /tmp/gcn_tile_test tools/gcn_tile_test.c src/gcn_tile.c && /tmp/gcn_tile_test
#include "gcn_tile.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
// FNV-1a style fingerprints of every element's byte offset (512x384, slices 0-2, one per bytes per
// element 1 2 4 8 16), computed with shadPS4's own code: host_shaders/tiling.comp built for the CPU,
// set up by amdgpu/tiling.cpp. The checks below only compare gcn_tile.c with itself; a wrong
// formula or macro tile mode table shows up here.
static const struct { u32 tile, h[5]; } SHADPS4[] = {
    {0, {0xa595fdc5, 0x5a125dc5, 0xe52bddc5, 0x2b309dc5, 0x54911dc5}},
    {1, {0xa595fdc5, 0x9c847dc5, 0x46755dc5, 0x1fb01dc5, 0xfe8c9dc5}},
    {2, {0xa595fdc5, 0x9c847dc5, 0x166a1dc5, 0x4a5c5dc5, 0xac079dc5}},
    {3, {0xa595fdc5, 0x9c847dc5, 0x166a1dc5, 0xe6f91dc5, 0xaf949dc5}},
    {4, {0xa595fdc5, 0x9c847dc5, 0x166a1dc5, 0xe6f91dc5, 0x22549dc5}},
    {5, {0x70b71dc5, 0x2ed49dc5, 0x92689dc5, 0xc68a9dc5, 0xffe69dc5}},
    {9, {0x38ac5dc5, 0xd6af9dc5, 0x4dec9dc5, 0x4c4a9dc5, 0xffe69dc5}},
    {10, {0x61a2adc5, 0xe173bdc5, 0x82a61dc5, 0x160c1dc5, 0x22549dc5}},
    {13, {0x70b71dc5, 0x2ed49dc5, 0x92689dc5, 0xc68a9dc5, 0xffe69dc5}},
    {14, {0xa595fdc5, 0x9c847dc5, 0x166a1dc5, 0xe6f91dc5, 0x22549dc5}},
};
static int check_known(void) {
    int bad = 0;
    for (size_t t = 0; t < sizeof SHADPS4 / sizeof *SHADPS4; t++) for (int b = 0; b < 5; b++) {
        u32 tile = SHADPS4[t].tile, bpe = 1u << b, h = 2166136261u;
        GcnLevel L;
        if (gcn_tile_level(tile, bpe, 512, 384, 0, &L)) return 1;
        for (u32 s = 0; s < 3; s++) for (u32 y = 0; y < L.height; y++) for (u32 x = 0; x < L.pitch; x++) {
            u64 a = L.micro ? s * L.bytes + gcn_tile_addr_micro(tile, bpe, x, y, L.pitch) : gcn_tile_addr_macro(tile, bpe, x, y, s, L.pitch, L.height, 0);
            h = (h ^ (u32)a) * 16777619u;
        }
        if (h != SHADPS4[t].h[b]) { bad++; printf("tile %u bpe %u: addresses differ from shadPS4's\n", tile, bpe); }
    }
    return bad;
}
// an untile given less memory than the level needs must not read past it
static int check_short(void) {
    int bad = 0;
    u32 tiles[] = {5, 9, 13, 14};
    for (int t = 0; t < 4; t++) {
        GcnLevel L;
        if (gcn_tile_level(tiles[t], 4, 256, 256, 0, &L)) return 1;
        u8 *src = malloc(L.bytes), *dst = calloc(256 * 256, 4);
        u32* scr = malloc(16 * 256 + 64);
        memset(src, 1, L.bytes / 2);
        memset(src + L.bytes / 2, 2, L.bytes - L.bytes / 2);
        gcn_untile(dst, src, L.bytes / 2, 256, 256, &L, tiles[t], 4, 0, 0, scr);
        for (int i = 0; i < 256 * 256 * 4; i++) if (dst[i] == 2) { bad++; printf("tile %u read past its memory\n", tiles[t]); break; }
        free(src); free(dst); free(scr);
    }
    return bad;
}
int main(void) {
    // linear aligned pitches: a multiple of 8 elements or 64 bytes, a slice a multiple of 256 bytes and 64 elements
    if (gcn_linear_pitch(256, 256, 4) != 256 || gcn_linear_pitch(100, 1, 4) != 128 || gcn_linear_pitch(3, 2, 8) != 32 ||
        gcn_linear_pitch(3, 1, 16) != 64 || gcn_linear_pitch(65, 3, 1) != 256) { printf("linear pitch wrong\n"); return 1; }
    int known = check_known(), shrt = check_short();
    printf("known addresses: %d wrong; short memory: %d wrong\n", known, shrt);
    u32 tiles[] = {0,1,2,3,4,5,9,10,13,14}, bpes[] = {1,2,4,8,16};
    int bad = 0;
    for (int ti = 0; ti < 10; ti++) for (int bi = 0; bi < 5; bi++) {
        u32 tile = tiles[ti], bpe = bpes[bi];
        u32 sizes[][2] = {{256,256},{512,128},{300,200},{64,64},{40,24},{128,512}};
        for (int si = 0; si < 6; si++) for (u32 lvl = 0; lvl < 3; lvl++) {
            u32 w = sizes[si][0] >> lvl, h = sizes[si][1] >> lvl;
            GcnLevel L; if (gcn_tile_level(tile, bpe, w, h, lvl, &L)) { printf("lvl fail\n"); return 1; }
            for (u32 slice = 0; slice < 3; slice++) {
            // bijectivity of the address over the padded level
            u64 n = L.bytes / bpe; u8* seen = calloc(n, 1);
            for (u32 y = 0; y < L.height; y++) for (u32 x = 0; x < L.pitch; x++) {
                u64 a = L.micro ? gcn_tile_addr_micro(tile, bpe, x, y, L.pitch)
                                : gcn_tile_addr_macro(tile, bpe, x, y, slice, L.pitch, L.height, 0) - (u64)slice * L.bytes;
                if (a % bpe || a / bpe >= n || seen[a / bpe]++) { if (bad++ < 10) printf("tile %u bpe %u %ux%u l%u s%u: (%u,%u) -> %llu bad\n", tile, bpe, w, h, lvl, slice, x, y, (unsigned long long)a); }
            }
            free(seen);
            // fast path vs reference
            u64 len = L.bytes * 3; u8* src = malloc(len); for (u64 i = 0; i < len; i++) src[i] = rand();
            u8* dst = malloc((u64)w * h * bpe); u32* scr = malloc(16 * w + 64);
            const u8* base = L.micro ? src + slice * L.bytes : src;
            gcn_untile(dst, base, L.micro ? L.bytes : len, w, h, &L, tile, bpe, slice, 0, scr);
            for (u32 y = 0; y < h; y++) for (u32 x = 0; x < w; x++) {
                u64 a = L.micro ? slice * L.bytes + gcn_tile_addr_micro(tile, bpe, x, y, L.pitch) : gcn_tile_addr_macro(tile, bpe, x, y, slice, L.pitch, L.height, 0);
                if (memcmp(dst + ((u64)y * w + x) * bpe, src + a, bpe)) { if (bad++ < 20) printf("fast mismatch tile %u bpe %u (%u,%u) s%u\n", tile, bpe, x, y, slice); }
            }
            free(src); free(dst); free(scr);
            }
        }
    }
    printf("bad=%d\n", bad);
    // extents table spot checks (from the known table: mode 14 rows, mode 0 row)
    u32 ew, eh; int b[] = {1,2,4,8,16};
    for (int i = 0; i < 5; i++) { gcn_tile_macro_extent(14, b[i], &ew, &eh); printf("14/%d: %u,%u  ", b[i]*8, ew, eh); } printf("\n");
    for (int t = 0; t < 5; t++) { for (int i = 0; i < 5; i++) { gcn_tile_macro_extent(t, b[i], &ew, &eh); printf("%u,%u ", ew, eh); } printf("\n"); }
    return bad || known || shrt;
}
