// The probe for verify_device_save.py: the reconstruction of device_save_state (007db900, in
// engine/gfx/device_context.cpp) and the memory it reads and writes: a device with random contents, its
// stage slots pointing at random sampler and texture objects (or null), its context, the context's block
// and its globals; and the saved state, prefilled at random.
#include <cstdint>
#include <cstring>

#include "engine/gfx/device_context.h"

namespace {
alignas(16) uint8_t g_device[0x2900], g_objects[224][32], g_context[0xC80], g_block[0xC000], g_globals[0x100], g_saved[0xE340];
uint64_t g_seed;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
void fill(uint8_t* p, size_t n) { for (size_t i = 0; i < n; ++i) p[i] = uint8_t(next()); }
void put(uint8_t* at, const void* p) { std::memcpy(at, &p, 8); }
}  // namespace

D1_GAME_ABI void* probe_memcpy(void* d, const void* s, size_t n) { return std::memcpy(d, s, n); }

namespace d1 {
uint32_t device_list_depth(uint64_t) { return 0x5A5A1234; }  // (the enhanced save's native call)
namespace engine::gfx {
D1_GAME_ABI void device_save_state_enhanced(SavedDeviceState*, GfxDevice*);
}
}  // namespace d1

extern "C" {
uint64_t probe_memcpy_fn() { return uint64_t(&probe_memcpy); }
uint64_t probe_saved() { return uint64_t(g_saved); }
uint64_t probe_saved_size() { return sizeof g_saved; }
uint64_t probe_device() { return uint64_t(g_device); }
void probe_case(uint64_t seed) {
    g_seed = seed;
    fill(g_device, sizeof g_device), fill(&g_objects[0][0], sizeof g_objects), fill(g_context, sizeof g_context);
    fill(g_block, sizeof g_block), fill(g_globals, sizeof g_globals), fill(g_saved, sizeof g_saved);
    for (int k = 0; k < 224; ++k)  // (the 7 x 16 texture slots at +0x1e78, then the sampler slots at +0x21f8)
        put(g_device + (k < 112 ? 0x1E78 + k * 8 : 0x21F8 + (k - 112) * 8), next() % 3 ? g_objects[k] : nullptr);
    put(g_device + 0x50, g_context), put(g_context + 0xC8, g_block), put(g_device, g_globals);
}
void enhanced_save() {
    d1::engine::gfx::device_save_state_enhanced(reinterpret_cast<d1::engine::gfx::SavedDeviceState*>(probe_saved()),
                                                reinterpret_cast<d1::engine::gfx::GfxDevice*>(probe_device()));
}
void recon_save() {
    d1::engine::gfx::device_save_state(reinterpret_cast<d1::engine::gfx::SavedDeviceState*>(g_saved),
                                       reinterpret_cast<d1::engine::gfx::GfxDevice*>(g_device));
}
}
