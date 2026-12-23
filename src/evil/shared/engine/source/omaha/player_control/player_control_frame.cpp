// include/omaha/player_control/player_control_frame.h. Verified by tests/replay/verify_player_control_frame.py. The file path is
// a proposal (docs/source-tree.md); the names are made up (records/names.tsv).
#include "omaha/player_control/player_control_frame.h"

#include "engine/frame/game_time.h"

namespace d1::omaha {
namespace {

// Whether one of the local player's views has a camera that moves with the simulation (008e37b0).
bool camera_on_ticks() {
    // (set to 0 by a frame with a tick, 0074be60; where it grows was not looked for)
    if (image_global<float>(0x02741080) > 0.071428575f) return false;
    const int32_t player = game_function<D1_GAME_ABI int32_t(int32_t)>(0x009230f0)(0);
    if (player == -1) return false;
    for (int32_t view = game_function<D1_GAME_ABI int32_t(int32_t)>(0x009236f0)(player); view != -1;
         view = game_function<D1_GAME_ABI int32_t(int32_t, int32_t)>(0x00923720)(player, view))
        if (game_function<D1_GAME_ABI bool(int32_t)>(0x008e37b0)(view)) return true;
    return false;
}

}  // namespace

void player_control_frame_with(float elapsed, float seconds, int32_t ticks, void (*update)(float*, float*)) {
    if (camera_on_ticks()) {
        if (ticks > 0) {
            seconds = float(ticks) * game_function<D1_GAME_ABI float()>(0x00591b80)();
            float speed = game_function<D1_GAME_ABI float()>(0x00591b60)();
            if (!(speed + -0.01f >= 0.0f)) speed = 0.01f;
            elapsed = seconds / speed;
        } else {
            elapsed = seconds = 0.0f;
        }
    }
    if (elapsed > 0.2f) elapsed = 0.2f;
    update(&elapsed, &seconds);
}

D1_GAME_ABI void player_control_frame(float elapsed, float seconds, int32_t ticks) {
    player_control_frame_with(elapsed, seconds, ticks, [](float* e, float* s) {
        game_function<D1_GAME_ABI void(float*, float*)>(0x0091ee90)(e, s);
    });
}
D1_FAITHFUL(00929ef0, player_control_frame);

D1_GAME_ABI float tick_length() { return engine::game_time()->tick_seconds; }
D1_FAITHFUL(00591b80, tick_length);

}  // namespace d1::omaha
