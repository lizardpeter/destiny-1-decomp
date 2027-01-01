// sun_cascades_to_frame (0088ca60) against the original, and where the enhanced one puts a cascade's first plane.
#include "engine/gfx/sun_cascades.h"

#include <cmath>
#include <cstring>
#include <random>

using namespace d1::engine::gfx;

namespace {
struct Allocation {
    uint8_t* base;
    uint32_t size, used;
};
alignas(16) uint8_t memory[0x1000];
uint32_t room, used;
D1_GAME_ABI void allocate(Allocation* a, void*, uint64_t, uint32_t, uint32_t, uint32_t, uint64_t) { *a = {memory, room, used}; }

alignas(16) uint8_t renderer[2][0x19000];

float lane(const __m128& v, int i) { return reinterpret_cast<const float*>(&v)[i]; }
}  // namespace

// What the test puts at the addresses the original calls.
extern "C" void* frame_memory() { return reinterpret_cast<void*>(&allocate); }
extern "C" void* copy() {
    return reinterpret_cast<void*>(+[](void* to, const void* from, uint64_t n) D1_GAME_ABI { return std::memcpy(to, from, n); });
}

// 0: the same memory in both; else 1 + the case.
extern "C" uint32_t check_copy(uint64_t original, uint32_t cases) {
    std::mt19937 random(7);
    auto* const from = &d1::image_global<uint8_t>(0x0271c2f0);
    auto& count = d1::image_global<int32_t>(0x0271d0f0);
    for (uint32_t c = 0; c < cases; ++c) {
        count = int32_t(random() % 5), used = random() % 64;
        room = count || c % 2 ? sizeof memory : 0;  // (without room and with cascades the original writes to null)
        for (size_t i = 0; i < 4 * sizeof(SunCascade); ++i) from[i] = uint8_t(random());
        static uint8_t first[sizeof memory];
        std::memset(memory, 0xcc, sizeof memory), std::memset(renderer, 0, sizeof renderer);
        reinterpret_cast<decltype(&sun_cascades_to_frame)>(original)(renderer[0], nullptr);
        std::memcpy(first, memory, sizeof memory), std::memset(memory, 0xcc, sizeof memory);
        sun_cascades_to_frame(renderer[1], nullptr);
        if (std::memcmp(first, memory, sizeof memory) || std::memcmp(renderer[0], renderer[1], sizeof renderer[0])) return 1 + c;
    }
    return 0;
}

// Cascades of a camera anywhere, their near plane put as far behind it as they begin before it (as 008926b0 does): after
// the enhanced one nothing of their part of the view may be cut off, and the plane must be where that begins.
extern "C" uint32_t check_plane(uint32_t cases, float* most) {
    std::mt19937 random(8);
    const auto real = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(random); };
    auto* const from = reinterpret_cast<SunCascade*>(&d1::image_global<uint8_t>(0x0271c2f0));
    d1::image_global<int32_t>(0x0271d0f0) = 4, used = 0, room = sizeof memory;
    *most = 0;
    for (uint32_t c = 0; c < cases; ++c) {
        const double yaw = real(-3.2, 3.2), pitch = real(-1.5, 1.5), eye[3] = {real(-3000, 3000), real(-3000, 3000), real(-300, 300)};
        const double f[3] = {std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw), std::sin(pitch)};
        const double r[3] = {std::sin(yaw), -std::cos(yaw), 0};
        const double u[3] = {r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]};
        const double tx = real(.3, 2), ty = real(.3, 1.5), d0 = -(f[0] * eye[0] + f[1] * eye[1] + f[2] * eye[2]);
        double begins[4], ends[4];
        std::memset(static_cast<void*>(from), 0, 4 * sizeof(SunCascade));
        double at = .15;
        for (int k = 0; k < 4; ++k) {
            begins[k] = at, ends[k] = at * real(1.5, 5), at = ends[k] * real(.85, 1);
            // the cube to the view's part from n to f: depth = 1 / (a z + b), the corners spread with it
            const double a = (1 / ends[k] - 1 / begins[k]) / 2, b = (1 / ends[k] + 1 / begins[k]) / 2;
            SunCascade& s = from[k];
            for (int i = 0; i < 3; ++i)
                s.box[0][i] = float(r[i] * tx), s.box[1][i] = float(u[i] * ty), s.box[2][i] = float(eye[i] * a), s.box[3][i] = float(f[i] + eye[i] * b);
            s.box[2][3] = float(a), s.box[3][3] = float(b);
            auto& g = s.casters.planes.groups[1];
            g.x[2] = float(f[0]), g.y[2] = float(f[1]), g.z[2] = float(f[2]), g.offset[2] = float(d0 + begins[k]);
        }
        sun_cascades_to_frame_enhanced(renderer[1], nullptr);
        const auto* const made = *reinterpret_cast<SunCascade**>(renderer[1] + 0x18930);
        if (std::memcmp(&made[0], &from[0], sizeof(SunCascade))) return 1 + c;  // (the first as it was)
        for (int k = 1; k < 4; ++k) {
            SunCascade was = from[k];
            const double kept = d0 - double(lane(made[k].casters.planes.groups[1].offset, 2));  // (the depth casting begins at)
            if (kept > begins[k]) return 1 + c;
            *most = std::max(*most, float((begins[k] - kept) / (ends[k] - begins[k] + 1)));
            was.casters.planes.groups[1].offset[2] = made[k].casters.planes.groups[1].offset[2];
            if (std::memcmp(&was, &made[k], sizeof was)) return 1 + c;  // (nothing else changed)
        }
    }
    return 0;
}
