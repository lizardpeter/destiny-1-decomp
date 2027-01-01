// P0083: the camera takes the newest mouse motion. The input is read at the start of a frame; the world's ticks run
// between that and the camera, so by the time the view is built more motion has come in. view_facing adds it, in
// radians and scaled as the frame's own look was, without taking it: the next frame's input counts the same motion
// into the facing, so nothing is lost, doubled or smoothed. An axis is left alone when the frame's look didn't
// come out as asked (a limit on the facing, a platform, a scripted turn), and all of it when nothing let the
// mouse look (menus, cinematics, the controller).
#include "omaha/player_control/view_facing.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <mutex>

#include "late_look.h"
#include "pc_frontend.h"

namespace d1::omaha {
namespace late_look {
namespace {
std::mutex g_mutex;  // (the look and the camera are stages of their own)
Look g_look;
Shown g_shown;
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

void set_shown(const Shown& shown) {
    std::lock_guard lock(g_mutex);
    g_shown = shown;
}
Shown shown() {
    std::lock_guard lock(g_mutex);
    return g_shown;
}
void shown_had(const float turn[2], int64_t until) {
    std::lock_guard lock(g_mutex);
    for (int i = 0; i < 2; ++i) g_shown.turn[i] = until < g_shown.at ? g_shown.turn[i] - turn[i] : 0.0f;
}

namespace {
Latch g_latch;  // the last camera's
}  // namespace
void set_latch(const Latch& latch) {
    std::lock_guard lock(g_mutex);
    g_latch = latch;
}
// The engine has one camera (026f1360), which the renderer takes before the next is made, so the last one's latch is the
// one. (It was looked for among the last four by its direction: a camera that shakes, sprinting, could match an older
// one's, and was turned by a frame too much or too little: B0395.)
Latch latch_for(const float* forward) {
    std::lock_guard lock(g_mutex);
    constexpr float kShaken = 0.978f;  // (12 degrees: further off it is another camera)
    const Latch& l = g_latch;
    return l.forward[0] * forward[0] + l.forward[1] * forward[1] + l.forward[2] * forward[2] > kShaken ? l : Latch{};
}
float latch_most() {
    std::lock_guard lock(g_mutex);
    return g_latch.most;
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
    late_look::Shown shown;
    if (look.live && look.slot == slot) {
        constexpr float kTurn = 6.2831853f, kAsAsked = 1e-3f, kSteepest = 1.55f;
        int32_t before[2];
        shown.at = render::input_now();
        do {  // (the counts that aren't in the facing yet, and the totals they lead up to)
            render::mouse_totals(before[0], before[1]);
            if (!render::pending_mouse_look(late[0], late[1])) late[0] = late[1] = 0.0f;
            render::mouse_totals(latch.counts[0], latch.counts[1]);
        } while (before[0] != latch.counts[0] || before[1] != latch.counts[1]);
        for (int i = 0; i < 2; ++i) late[i] += look.owed[i];  // (P0238: not in the facing yet either)
        float turn[2];
        render::mouse_turn(turn[0], turn[1]);
        latch.live = first_person && render::late_latch() == render::LateLatch::Gpu;
        // How far it may turn yet: what the mouse does, at its rate now, in twice the usual time to the GPU, and a degree. The
        // scene is culled as much wider, which costs time in every frame, so no more than needed; in steps, so that the
        // early culling, made for the last camera's, holds for this one.
        const float begun = std::max(std::fabs(late[0] * look.scale[0]), std::fabs(late[1] * look.scale[1]));
        const float need = 0.0175f + 2.0f * render::latch_wait() * look.rate + begun;
        latch.most = 0.026f;
        while (latch.most < need && latch.most < 0.2f) latch.most *= 2.0f;
        for (int i = 0; i < 2; ++i) {
            const float off = std::remainder(facing[i] - look.before[i] - look.turn[i], kTurn);
            if (!(std::fabs(off) < kAsAsked)) continue;
            latch.turn[i] = turn[i] * look.scale[i], latch.low[i] = -latch.most, latch.high[i] = latch.most;
            const float turned = facing[i] + late[i] * look.scale[i];
            if (i == 1 && !(std::fabs(turned) < kSteepest)) continue;
            facing[i] = turned, shown.turn[i] = late[i], shown.scale[i] = look.scale[i];
        }
        latch.low[1] = std::min(0.0f, std::max(latch.low[1], -kSteepest - facing[1]));
        latch.high[1] = std::max(0.0f, std::min(latch.high[1], kSteepest - facing[1]));
    }
    game_function<D1_GAME_ABI void(float, float, int32_t, float*)>(0x00914460)(facing[1], facing[0], player, direction);
    late_look::set_shown(shown);
    if (!first_person) return;
    std::copy(direction, direction + 3, latch.forward);
    latch.made = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    set_latch(latch);
}
D1_GAME_ABI void view_facing_enhanced(int32_t slot, float* direction) {
    // The first-person camera (008e6980) looks from the eye along this direction, so it can still be turned later.
    const uint64_t asks = uint64_t(__builtin_return_address(0)) - kImageBase;
    late_look::facing(slot, direction, asks >= 0x008e6980 && asks < 0x008e77e0);
}
D1_ENHANCED(00920240, view_facing_enhanced);

}  // namespace d1::omaha
