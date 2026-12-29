// P0083: the camera takes the newest mouse motion. The input is read at the start of a frame; the world's ticks run
// between that and the camera, so by the time the view is built more motion has come in. view_facing adds it, in
// radians and scaled as the frame's own look was, without taking it: the next frame's input counts the same motion
// into the facing, so nothing is lost, doubled or smoothed. An axis is left alone when the frame's look didn't
// come out as asked (a limit on the facing, a platform, a scripted turn), and all of it when nothing let the
// mouse look (menus, cinematics, the controller).
#include "omaha/player_control/view_facing.h"

#include <algorithm>
#include <cmath>
#include <mutex>

#include "late_look.h"
#include "pc_frontend.h"

namespace d1::omaha {
namespace late_look {
namespace {
std::mutex g_mutex;  // (the look and the camera are stages of their own)
Look g_look;
}  // namespace
void set(const Look& look) {
    std::lock_guard lock(g_mutex);
    g_look = look;
}
void clear() { set({}); }
Look get() {
    std::lock_guard lock(g_mutex);
    return g_look;
}

namespace {
Latch g_latches[4];  // (a frame's camera is made while the ones before it are still being drawn)
uint32_t g_made = 0;
}  // namespace
void set_latch(const Latch& latch) {
    std::lock_guard lock(g_mutex);
    g_latches[g_made++ % 4] = latch;
}
Latch latch_for(const float* forward) {
    std::lock_guard lock(g_mutex);
    // Its own camera's, to the bit or nearly; else the newest, for a camera that shakes or is kicked after it has its
    // direction: a frame's scene is made before the next frame's camera.
    constexpr float kSame = 1.0f - 1e-6f, kShaken = 0.978f;  // (12 degrees)
    for (uint32_t i = 1; i <= 4 && i <= g_made; ++i) {
        const Latch& l = g_latches[(g_made - i) % 4];
        if (l.forward[0] * forward[0] + l.forward[1] * forward[1] + l.forward[2] * forward[2] > kSame) return l;
    }
    if (!g_made) return {};
    const Latch& l = g_latches[(g_made - 1) % 4];
    return l.forward[0] * forward[0] + l.forward[1] * forward[1] + l.forward[2] * forward[2] > kShaken ? l : Latch{};
}
float latch_most() {
    std::lock_guard lock(g_mutex);
    return g_made ? g_latches[(g_made - 1) % 4].most : 0.0f;
}
}  // namespace late_look

void late_look::facing(int32_t slot, float* direction, bool first_person) {
    const int32_t player = game_function<D1_GAME_ABI int32_t(int32_t)>(0x009236b0)(slot);
    const uint8_t* snapshot = image_global<const uint8_t*>(0x0273eb28) + 0x1d8 + int64_t(slot) * 0xc0;
    float facing[2];  // yaw, pitch
    __builtin_memcpy(facing, snapshot, sizeof facing);
    const late_look::Look look = late_look::get();
    float late[2] = {0.0f, 0.0f};
    Latch latch;
    if (look.live && look.slot == slot) {
        constexpr float kTurn = 6.2831853f, kAsAsked = 1e-3f, kSteepest = 1.55f;
        int32_t before[2];
        do {  // (the counts that aren't in the facing yet, and the totals they lead up to)
            render::mouse_totals(before[0], before[1]);
            if (!render::pending_mouse_look(late[0], late[1])) late[0] = late[1] = 0.0f;
            render::mouse_totals(latch.counts[0], latch.counts[1]);
        } while (before[0] != latch.counts[0] || before[1] != latch.counts[1]);
        float turn[2];
        render::mouse_turn(turn[0], turn[1]);
        latch.live = first_person && render::late_latch() == render::LateLatch::Gpu;
        // It may turn two degrees and what the mouse does in 60 ms, longer than a frame's way to the GPU, at most 12 degrees. (By
        // the time, not by what this frame turned: a frame that came soon after the last has turned little, and the
        // motion after it would be cut off. A flick that has only begun shows in the motion since the input.)
        const float begun = std::max(std::fabs(late[0] * look.scale[0]), std::fabs(late[1] * look.scale[1]));
        latch.most = std::min(0.035f + 0.06f * look.rate + 2.0f * begun, 0.21f);
        for (int i = 0; i < 2; ++i) {
            const float off = std::remainder(facing[i] - look.before[i] - look.turn[i], kTurn);
            if (!(std::fabs(off) < kAsAsked)) continue;
            latch.turn[i] = turn[i] * look.scale[i], latch.low[i] = -latch.most, latch.high[i] = latch.most;
            const float turned = facing[i] + late[i] * look.scale[i];
            if (i == 0) facing[0] = turned;
            else if (std::fabs(turned) < kSteepest) facing[1] = turned;
        }
        latch.low[1] = std::min(0.0f, std::max(latch.low[1], -kSteepest - facing[1]));
        latch.high[1] = std::max(0.0f, std::min(latch.high[1], kSteepest - facing[1]));
    }
    game_function<D1_GAME_ABI void(float, float, int32_t, float*)>(0x00914460)(facing[1], facing[0], player, direction);
    if (!first_person) return;
    std::copy(direction, direction + 3, latch.forward);
    set_latch(latch);
}
D1_GAME_ABI void view_facing_enhanced(int32_t slot, float* direction) {
    // The first-person camera (008e6980) looks from the eye along this direction, so it can still be turned later.
    const uint64_t asks = uint64_t(__builtin_return_address(0)) - kImageBase;
    late_look::facing(slot, direction, asks >= 0x008e6980 && asks < 0x008e77e0);
}
D1_ENHANCED(00920240, view_facing_enhanced);

}  // namespace d1::omaha
