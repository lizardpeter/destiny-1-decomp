// The probe for verify_display_gamma.py: engine/gfx/display_gamma.cpp (display_gamma 007da6f0, display_gamma_apply
// 007e0d70) and the enhanced override (P0088), with libSceVideoOut's two calls logged.
#include <cstdint>
#include <cstring>

#include "engine/gfx/display_gamma.h"
#include "native_submission.h"

using namespace d1::engine::gfx;
namespace d1::engine::gfx {
D1_GAME_ABI void display_gamma_apply_enhanced(GfxDevice*, const DisplaySettings*);
}

struct Log {
    uint32_t gamma, set_size, set_result, applied, port, apply_size, same, bytes;
};
static Log g_log;
static int32_t g_result;
static D1_GAME_ABI int32_t set_gamma(uint8_t* color, float gamma, uint32_t size) {
    std::memcpy(&g_log.gamma, &gamma, 4);
    g_log.set_size = size, g_log.set_result = uint32_t(g_result);
    std::memset(color, 0x5c, size <= 0x10 ? size : 0);
    return g_result;
}
static D1_GAME_ABI int32_t adjust(int32_t port, const uint8_t* color, uint32_t size) {
    ++g_log.applied, g_log.port = uint32_t(port), g_log.apply_size = size;
    for (uint32_t i = 0; i < 0x10; ++i) g_log.bytes += color[i];
    return -1;
}
namespace d1 {
void native_display_gamma(float gamma) { std::memcpy(&g_log.gamma, &gamma, 4), ++g_log.applied; }
}

extern "C" {
uint64_t probe_fn(int i) { return i ? reinterpret_cast<uint64_t>(&adjust) : reinterpret_cast<uint64_t>(&set_gamma); }
// side: 0 the original, 1 the reconstruction, 2 the enhanced override
void probe_apply(int side, uint64_t original, uint32_t level, uint32_t port, int32_t result, Log* out) {
    alignas(16) static uint8_t globals[0x4000], device[0x4000];
    auto* d = reinterpret_cast<GfxDevice*>(device);
    d->globals = reinterpret_cast<GfxGlobals*>(globals);
    d->globals->video_out = int32_t(port);
    DisplaySettings s{};
    s.brightness = level;
    g_log = {}, g_result = result;
    if (side == 0) reinterpret_cast<D1_GAME_ABI void (*)(GfxDevice*, const DisplaySettings*)>(original)(d, &s);
    else if (side == 1) display_gamma_apply(d, &s);
    else display_gamma_apply_enhanced(d, &s);
    *out = g_log;
}
uint32_t probe_gamma(uint64_t original, uint32_t level) {
    DisplaySettings s{};
    s.brightness = level;
    const float g = original ? reinterpret_cast<D1_GAME_ABI float (*)(const DisplaySettings*)>(original)(&s) : display_gamma(&s);
    uint32_t bits;
    std::memcpy(&bits, &g, 4);
    return bits;
}
}
