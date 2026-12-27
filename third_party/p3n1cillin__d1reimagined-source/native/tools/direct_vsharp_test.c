// SPDX-License-Identifier: GPL-2.0-or-later
// D1_DIRECT_VSHARP in the draw front end: the switches, the encoded V#, and no reuse of a block after the maps changed.
#ifdef NDEBUG
#error This test requires assertions; compile with -UNDEBUG.
#endif
#include "../src/draw.c"
#include <assert.h>

static _Alignas(16) u32 table[4];
static _Alignas(16) u8 buffer[64], shadow[1 << 16];
static u64 pages_gen = 1, moved, asked;
static int stale;
static u64 map_end = ~0ull;

int d1_mem_valid(u64 a, u64 n) { return a == (u64)(uintptr_t)table && n <= sizeof table; }
int d1_vk_guest_dev(u64 a, u64 n, u64* dev) { asked = n; *dev = a + (1ull << 40) + moved; return stale || a + n > map_end ? -1 : 0; }
u64 d1_gpu_pages_gen(void) { return pages_gen; }
int d1vk_mirrored(u64 a) { (void)a; return 0; }
void d1vk_geo_use(u64 a, u64 n) { (void)a; (void)n; }
void d1_log(const char* fmt, ...) { (void)fmt; }
// reached only with a DMA copy pending or a second thread, neither of which is set up here
u64 d1_tsc_freq(void) { return 0; }
void dq_drain(DrawQ* q) { (void)q; abort(); }
#define X(n) PFN_##n n;
FUNCS(X)
#undef X

static u64 address(const u32* v) { return v[0] | (u64)(v[1] & 0xffff) << 32; }

int main(void) {
    unsetenv("X");
    assert(!env_on("X"));
    const char* off[] = {"", "0", "yes", "10"};
    for (int i = 0; i < 4; i++) { setenv("X", off[i], 1); assert(!env_on("X")); }
    setenv("X", "1", 1);
    assert(env_on("X"));
    setenv("D1_DIRECT_VSHARP", "1", 1);

    u64 base = (u64)(uintptr_t)buffer;
    u32 v[4] = {(u32)base, (u32)(base >> 32) | 4u << 16, 8, 0x20007u};
    u32 w[4];
    memcpy(table, v, sizeof v);
    memcpy(w, v, sizeof v);
    assert(!snap_vsharp(w, 0) && !memcmp(w, v, sizeof v));  // only a V# a shader is known to use
    u32 bytes[4] = {(u32)base, (u32)(base >> 32), 7, 0x20007u};  // stride 0: records are bytes; whole dwords are read
    assert(encode_direct(bytes) && asked == 24);
    u32 end[4] = {(u32)base, (u32)(base >> 32) | 4u << 16, 16, 0x20007u};  // 64 bytes; 16 more must be mapped
    map_end = base + 64 + 8;
    assert(!encode_direct(end) && asked == 80);
    map_end = base + 80;
    assert(encode_direct(end));
    map_end = ~0ull;
    assert(snap_vsharp(w, 1) && address(w) == ((base + (1ull << 40)) | 1ull << 47) && w[1] >> 16 == 4);

    static GcnFlat load = {.ref = {.nlevels = 1}, .dwords = 4};
    ShaderEnt e = {.flat = &load, .nflat = 1, .flat_dwords = 4, .nvsh = 1};
    u32 user[2] = {(u32)(uintptr_t)table, (u32)((uintptr_t)table >> 32)};
    D.sh_ok = 1;
    D.sh_map = shadow;
    P.batch = 1;
    P.end = sizeof shadow;
    u64 first = flat_fill(&e, user);
    assert(first && flat_fill(&e, user) == first);
    pages_gen++;  // the same words, but the memory behind them is another
    moved = 1 << 20;
    u64 again = flat_fill(&e, user);
    assert(again != first && address((u32*)(shadow + (again - SHADOW_VA))) == ((base + (1ull << 40) + moved) | 1ull << 47));

    // split: the reader leaves guest addresses, the recorder takes them from the maps as they are when it records
    d1_split = (DrawQ*)1;
    moved = 0;
    g_ndirect = 0;
    u64 queued = flat_fill(&e, user);
    u32* blk = (u32*)(shadow + (queued - SHADOW_VA));
    assert(queued != again && address(blk) == base && g_ndirect == 1);
    assert(flat_fill(&e, user) != queued);  // no block is shared: the recorder writes into it
    memcpy(w, v, sizeof v);
    assert(!snap_vsharp(w, 1) && !memcmp(w, v, sizeof v));
    stale = 1;  // remapped, not yet imported
    direct_blocks(g_direct, 1);
    assert(address(blk) == base);
    stale = 0;
    pages_gen++;  // remapped between the queue and the recording
    moved = 2 << 20;
    direct_blocks(g_direct, 1);
    assert(address(blk) == ((base + (1ull << 40) + moved) | 1ull << 47));
    u32 ud[16] = {0};
    memcpy(ud + 4, v, sizeof v);
    direct_record(ud, 1 << 4);
    assert(address(ud + 4) == ((base + (1ull << 40) + moved) | 1ull << 47));
    puts("direct V# tests passed");
}
