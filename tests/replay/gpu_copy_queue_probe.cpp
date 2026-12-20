// The probe for verify_gpu_copy_queue.py: the reconstruction (engine/gfx/gpu_copy_queue.cpp) and its enhanced
// override (P0074), a copy ring and copy buffers in probe memory, a recorder for the GPU allocator (000b49b0).
#include <cstdint>
#include <cstring>

#include "engine/gfx/gpu_copy_queue.h"

namespace d1::engine::gfx {
D1_GAME_ABI bool gpu_copy_queue_reserve_entry_enhanced(uint64_t, uint64_t, uint32_t, CopyDone*, const uint64_t*,
                                                       const uint64_t*, uint8_t*);
D1_GAME_ABI void gpu_copy_queue_label_init_enhanced();
}  // namespace d1::engine::gfx

namespace {
alignas(64) uint8_t g_mem[0x28040 + 0x4000];
uint8_t* const g_ring = g_mem;  // 0xa00 records and the cursor at +0x28000; then the buffers copies use
uint32_t g_label_memory;
uint64_t g_seed, g_alloc_args[2];
uint64_t mix(uint64_t a, uint64_t b = 0) {
    uint64_t z = g_seed ^ (a * 0x9E3779B97F4A7C15ull) ^ (b * 0xC2B2AE3D27D4EB4Full);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
D1_GAME_ABI uint32_t* ralloc(uint32_t a, uint32_t b) { g_alloc_args[0] = a, g_alloc_args[1] = b; return &g_label_memory; }
}  // namespace

extern "C" {
uint64_t probe_alloc() { return uint64_t(&ralloc); }
uint64_t probe_mem() { return uint64_t(g_mem); }
uint64_t probe_mem_size() { return sizeof g_mem; }
uint64_t probe_label() { return uint64_t(&g_label_memory); }
uint64_t probe_alloc_args() { return g_alloc_args[0] << 32 | g_alloc_args[1]; }
// A case: random records and buffers, the cursor (sometimes full, sometimes wrapping at 0x9ff)
void probe_case(uint64_t seed) {
    g_seed = seed;
    for (size_t i = 0; i < sizeof g_mem; i += 8) { const uint64_t v = mix(1, i); std::memcpy(g_mem + i, &v, 8); }
    uint32_t head = uint32_t(mix(2) % 0xa00), tail = uint32_t(mix(3) % 0xa00);
    if (mix(4) % 6 == 0) tail = head == 0 ? 0x9ff : head - 1;  // (full)
    if (mix(5) % 6 == 0) tail = 0x9ff;
    const uint64_t cursor = uint64_t(tail) << 32 | head;
    std::memcpy(g_ring + 0x28000, &cursor, 8);
    g_label_memory = uint32_t(mix(6));
}
bool recon(uint32_t enhanced, uint64_t dst, uint64_t src, uint32_t n, uint64_t done, const uint64_t* a, const uint64_t* b, uint8_t* r) {
    using namespace d1::engine::gfx;
    auto* cb = reinterpret_cast<CopyDone*>(done);
    return enhanced ? gpu_copy_queue_reserve_entry_enhanced(dst, src, n, cb, a, b, r) : gpu_copy_queue_reserve_entry(dst, src, n, cb, a, b, r);
}
void recon_label(uint32_t enhanced) {
    if (enhanced) d1::engine::gfx::gpu_copy_queue_label_init_enhanced();
    else d1::engine::gfx::gpu_copy_queue_label_init();
}
}
