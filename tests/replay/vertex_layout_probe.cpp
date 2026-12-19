// The probe for verify_vertex_layout.py: the reconstructions of vertex_layout_create (007e5860) and
// vertex_layout_destroy (007e58f0), in engine/gfx/device_context.cpp; a stand-in for the container
// allocator they call (000b0550 allocate, 000b0620 free: every call logged, the allocation failing by the
// case's seed) and for memcpy; the layout's source elements and strides at random.
#include <cstdint>
#include <cstring>

#include "engine/gfx/device_context.h"

using d1::engine::gfx::VertexLayout;

namespace {
uint64_t g_seed, g_log;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
void log(uint64_t v) { g_log = (g_log ^ v) * 0x100000001B3ull; }
alignas(16) uint8_t g_layout[0x120], g_elements[32 * 8];
uint32_t g_strides[4];
}  // namespace

D1_GAME_ABI void* probe_alloc(uint64_t container) { log(1), log(container); return next() % 5 ? g_layout : nullptr; }
D1_GAME_ABI void probe_free(uint64_t container, void* p) { log(2), log(container), log(uint64_t(p)); }
D1_GAME_ABI void* probe_memcpy(void* d, const void* s, size_t n) { log(3), log(n); return std::memcpy(d, s, n); }

extern "C" {
uint64_t probe_fn(int i) {
    const void* f[] = {(void*)&probe_alloc, (void*)&probe_free, (void*)&probe_memcpy};
    return uint64_t(f[i]);
}
uint64_t probe_layout() { return uint64_t(g_layout); }
uint64_t probe_elements() { return uint64_t(g_elements); }
uint64_t probe_strides() { return uint64_t(g_strides); }
uint64_t probe_log() { return g_log; }
void probe_case(uint64_t seed) {
    g_seed = seed, g_log = 0;
    for (auto& b : g_layout) b = uint8_t(next());
    for (auto& b : g_elements) b = uint8_t(next());
    for (auto& s : g_strides) s = uint32_t(next());
}
uint64_t recon_create(int32_t count) {
    return uint64_t(d1::engine::gfx::vertex_layout_create(reinterpret_cast<const VertexLayout::Element*>(g_elements), count, g_strides));
}
void recon_destroy(uint64_t p) { d1::engine::gfx::vertex_layout_destroy(reinterpret_cast<VertexLayout*>(p)); }
}
