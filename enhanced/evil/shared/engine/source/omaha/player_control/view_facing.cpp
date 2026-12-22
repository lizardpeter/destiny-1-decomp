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
}  // namespace late_look

D1_GAME_ABI void view_facing_enhanced(int32_t slot, float* direction) {
    const int32_t player = game_function<D1_GAME_ABI int32_t(int32_t)>(0x009236b0)(slot);
    const uint8_t* snapshot = image_global<const uint8_t*>(0x0273eb28) + 0x1d8 + int64_t(slot) * 0xc0;
    float facing[2];  // yaw, pitch
    __builtin_memcpy(facing, snapshot, sizeof facing);
    const late_look::Look look = late_look::get();
    float late[2] = {0.0f, 0.0f};
    if (look.live && look.slot == slot && render::pending_mouse_look(late[0], late[1])) {
        constexpr float kTurn = 6.2831853f, kAsAsked = 1e-3f, kSteepest = 1.55f;
        for (int i = 0; i < 2; ++i) {
            const float off = std::remainder(facing[i] - look.before[i] - look.turn[i], kTurn);
            if (!(std::fabs(off) < kAsAsked)) continue;
            const float turned = facing[i] + late[i] * look.scale[i];
            if (i == 0) facing[0] = turned;
            else if (std::fabs(turned) < kSteepest) facing[1] = turned;
        }
    }
    game_function<D1_GAME_ABI void(float, float, int32_t, float*)>(0x00914460)(facing[1], facing[0], player, direction);
}
D1_ENHANCED(00920240, view_facing_enhanced);

}  // namespace d1::omaha
