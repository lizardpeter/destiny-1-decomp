// The brightness setting at the display (include/engine/gfx/display_gamma.h). Verified by
// tests/replay/verify_display_gamma.py. The names are made up (records/names.tsv).
#include "engine/gfx/display_gamma.h"

namespace d1::engine::gfx {

D1_GAME_ABI float display_gamma(const DisplaySettings* settings) {
    float g = 1.0f / (&image_global<float>(0x018dcc10))[settings->brightness];
    if (!(g + -0.1f >= 0.0f)) g = 0.1f;
    if (g + -2.0f >= 0.0f) g = 2.0f;
    return g;
}
D1_FAITHFUL(007da6f0, display_gamma);

D1_GAME_ABI void display_gamma_apply(GfxDevice* device, const DisplaySettings* settings) {
    const float gamma = game_function<D1_GAME_ABI float(const DisplaySettings*)>(0x007da6f0)(settings);
    alignas(8) uint8_t color[0x10];  // (SceVideoOutColorSettings)
    if (game_function<D1_GAME_ABI int32_t(void*, float, uint32_t)>(0x012aba70)(color, gamma, sizeof color) == 0)
        game_function<D1_GAME_ABI int32_t(int32_t, const void*, uint32_t)>(0x012aba80)(device->globals->video_out, color, sizeof color);
}
D1_FAITHFUL(007e0d70, display_gamma_apply);

}  // namespace d1::engine::gfx
