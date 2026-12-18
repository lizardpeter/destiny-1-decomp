// The probe for verify_render_target_slice.py: the reconstruction of render_target_select_slice (0081a2a0,
// engine/gfx/render_target_records.cpp) and a record to run it on. Its callee (00f82410, the colour target's
// view-word setter) runs as the original's.
#include <cstdint>
#include <cstring>

#include "engine/gfx/render_target_records.h"

namespace {
alignas(16) uint8_t g_rec[0x100];
}

extern "C" {
uint64_t probe_record() { return uint64_t(g_rec); }
void probe_case(uint64_t seed) {
    for (size_t i = 0; i < sizeof g_rec; ++i) {
        seed = seed * 6364136223846793005ull + 1442695040888963407ull;
        g_rec[i] = uint8_t(seed >> 56);
    }
}
void recon_select(uint32_t slice) {
    d1::engine::gfx::render_target_select_slice(reinterpret_cast<d1::engine::gfx::RenderTargetRecord*>(g_rec), slice);
}
}
