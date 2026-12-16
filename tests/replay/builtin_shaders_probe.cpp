// The probe for verify_builtin_shaders.py: the reconstruction (engine/gfx/builtin_shaders.cpp, with the fetch shader
// generator it calls); the engine and GPU allocators (bump arenas that can fail), memset and memcpy, for both sides.
#include <cstdint>
#include <cstring>

#include "engine/gfx/builtin_shaders.h"

using namespace d1::engine::gfx;
namespace {
alignas(256) uint8_t arena[2][1 << 20];
uint64_t used[2];
int fail_at = -1, calls = 0;
uint64_t log_[64];
int logged = 0;
uint8_t* take(int which, uint64_t bytes, uint32_t tag) {
    log_[logged++ & 63] = bytes << 8 | tag | uint64_t(which) << 62;
    if (calls++ == fail_at) return nullptr;
    uint8_t* p = arena[which] + used[which];
    used[which] = (used[which] + bytes + 255) & ~255ull;
    return p;
}
D1_GAME_ABI uint8_t* engine_alloc(uint64_t bytes, uint32_t tag) { return take(0, bytes, tag); }
D1_GAME_ABI uint8_t* gpu_alloc(uint64_t bytes, uint32_t tag) { return take(1, bytes, tag); }
D1_GAME_ABI void* p_memset(void* d, int c, uint64_t n) { return std::memset(d, c, n); }
D1_GAME_ABI void* p_memcpy(void* d, const void* s, uint64_t n) { return std::memcpy(d, s, n); }
}  // namespace

extern "C" {
uint64_t probe_hook(int i) {
    const void* f[] = {reinterpret_cast<const void*>(&engine_alloc), reinterpret_cast<const void*>(&gpu_alloc),
                       reinterpret_cast<const void*>(&p_memset), reinterpret_cast<const void*>(&p_memcpy)};
    return reinterpret_cast<uint64_t>(f[i]);
}
void probe_reset(int fail) {
    std::memset(arena, 0xCD, sizeof arena);
    used[0] = used[1] = 0, fail_at = fail, calls = 0, logged = 0;
}
uint64_t probe_arena(int i) { return reinterpret_cast<uint64_t>(arena[i]); }
uint64_t probe_used(int i) { return used[i]; }
uint64_t probe_log(int i) { return i < logged ? log_[i] : 0; }
int probe_logged() { return logged; }
void* recon_vs(const uint8_t* blob) { return builtin_vertex_shader(blob); }
void* recon_ps(const uint8_t* blob) { return builtin_pixel_shader(blob); }
void recon_fullscreen(void* device) { builtin_fullscreen_shaders(static_cast<GfxDevice*>(device)); }
}
