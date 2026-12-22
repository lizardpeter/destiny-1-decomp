// The probe for verify_tag_object.py: the reconstruction of tag_object_free (000cd9e0, in
// engine/tag/tag_object.cpp), and a stand-in for the allocator calls it makes (000b0620 container free,
// 000b1fd0 heap block, 000b1b00 block size, 000b1950 block free): every call logged, the answers from the
// case's seed.
#include <cstdint>

#include "engine/tag/tag_object.h"

namespace {
uint64_t g_seed, g_log;
uint64_t next() { return g_seed = g_seed * 6364136223846793005ull + 1442695040888963407ull, g_seed >> 11; }
void log(uint64_t v) { g_log = (g_log ^ v) * 0x100000001B3ull; }
}  // namespace

D1_GAME_ABI void k_container_free(uint64_t c, uint64_t p) { log(1), log(c), log(p); }
D1_GAME_ABI uint64_t k_block(uint64_t heap, uint64_t p) { log(2), log(heap), log(p); return next(); }
D1_GAME_ABI uint64_t k_block_size(uint64_t heap, uint64_t b) { log(3), log(heap), log(b); return next() & 0xFFFFF; }
D1_GAME_ABI void k_block_free(uint64_t c, uint64_t b) { log(4), log(c), log(b); }

namespace d1 {  // the enhanced function's native calls (P0065, P0086)
void native_buffer_free(uint32_t buffer, uint64_t object) { log(5), log(buffer), log(object); }
void native_engine_texture_freed(const void* object) { log(6), log(uint64_t(object)); }
namespace engine {
D1_GAME_ABI void tag_object_free_enhanced(uint64_t object, uint32_t header);
}
}  // namespace d1

extern "C" {
uint64_t probe_fn(int i) {
    const void* f[] = {(void*)&k_container_free, (void*)&k_block, (void*)&k_block_size, (void*)&k_block_free};
    return uint64_t(f[i]);
}
uint64_t probe_log() { return g_log; }
void probe_case(uint64_t seed) { g_seed = seed, g_log = 0; }
void recon(uint64_t object, uint32_t header) { d1::engine::tag_object_free(object, header); }
void recon_enhanced(uint64_t object, uint32_t header) { d1::engine::tag_object_free_enhanced(object, header); }
// The faithful function, after the native call the enhanced one makes for a texture's object.
void recon_expected(uint64_t object, uint32_t header) {
    if (header >> 24 == 1) log(6), log(object);
    d1::engine::tag_object_free(object, header);
}
}
