// The probe for verify_resource_pool.py: the reconstruction of resource_pool_destroy (0006fbc0, in
// engine/tag/resource_pool.cpp), and stand-ins for what it calls: 00075860 and 000af8f0 (logged), and the
// two pool callbacks (logged; the first, by the case, points the pool table global at a second table, as a
// callback may change the global state the original reads again).
#include <cstdint>

#include "engine/tag/resource_pool.h"

namespace {
uint64_t g_log, g_swap_to, g_global;
bool g_swap;
void log(uint64_t v) { g_log = (g_log ^ v) * 0x100000001B3ull; }
}  // namespace

D1_GAME_ABI void k_free(uint64_t p) { log(1), log(p); }
D1_GAME_ABI bool k_release_tag(uint32_t tag) { log(2), log(tag); return true; }
D1_GAME_ABI void k_notify1(uint32_t i, uint32_t kind) {
    log(3), log(i), log(kind);
    if (g_swap) *reinterpret_cast<uint64_t*>(g_global) = g_swap_to;
}
D1_GAME_ABI void k_notify2(uint32_t i, uint32_t kind) { log(4), log(i), log(kind); }

extern "C" {
uint64_t probe_fn(int i) {
    const void* f[] = {(void*)&k_free, (void*)&k_release_tag, (void*)&k_notify1, (void*)&k_notify2};
    return uint64_t(f[i]);
}
uint64_t probe_log() { return g_log; }
void probe_case(uint64_t global, uint64_t swap_to, bool swap) { g_log = 0, g_global = global, g_swap_to = swap_to, g_swap = swap; }
void recon(uint32_t value) { d1::engine::resource_pool_destroy(value); }
}
