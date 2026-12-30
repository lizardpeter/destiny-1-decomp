// flare_depth_scale (007faf90) against the original: the same float for random views, places and distances.
#include "engine/gfx/light_flare.h"

#include <bit>
#include <cstring>
#include <random>

using namespace d1::engine::gfx;

// 0: all the same; else 1 + the case. `kinds` counts what was met: 1 as it is, nearer, farther, otherwise.
extern "C" uint64_t probe_flares(uint64_t original, uint64_t cases, uint64_t* kinds) {
    alignas(16) static RenderView view;
    std::mt19937 random(2024);
    const auto real = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(random); };
    // (the game sets these when it starts)
    d1::image_global<__m128>(0x01ac6320) = _mm_set1_ps(0.0001f), d1::image_global<__m128>(0x01ac6380) = _mm_set1_ps(-1);
    auto* const fn = reinterpret_cast<FlareDepthScale*>(original);
    for (uint64_t c = 0; c < cases; ++c) {
        std::memset(static_cast<void*>(&view), 0, sizeof view);
        for (auto& row : view.matrices.world_to_camera)
            for (float& v : row) v = real(-1, 1);
        for (int k = 0; k < 3; ++k) view.matrices.world_to_camera[3][k] = real(-90, 90);
        for (int i = 0; i < 4; ++i) view.matrices.world_to_camera[i][3] = float(i == 3);
        Matrix& p = view.matrices.camera_to_clip;
        p[0][0] = real(.5f, 3), p[1][1] = real(.5f, 3), p[2][3] = -1, p[3][2] = real(.05f, .3f), p[2][2] = c % 3 ? 0 : real(-1, 1);
        if (c % 11 == 0) p[2][3] = 0;  // (no depth at all)
        FlareDefinition d{};
        d.keeps_size = c % 16 != 0;
        d.nearest = real(-2, 60), d.farthest = d.nearest + real(-4, 60);
        alignas(16) float at[4] = {real(-60, 60), real(-60, 60), real(-60, 60), real(-1, 1)};
        const auto* const point = reinterpret_cast<const __m128*>(at);
        const int32_t kind = int32_t(random() % 5) - 1;
        const float a = fn(&view, &d, point, kind), b = flare_depth_scale(&view, &d, point, kind);
        if (std::bit_cast<uint32_t>(a) != std::bit_cast<uint32_t>(b) && !(a != a && b != b)) return 1 + c;
        ++kinds[a == 1 ? 0 : a > 0 && a < 1 ? 1 : a > 1 ? 2 : 3];
    }
    return 0;
}
