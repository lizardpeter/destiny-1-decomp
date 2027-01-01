// P0138: player control's limits by the frame's length. It runs once per frame, but works out how far the view may turn in
// the frame, how fast it is pulled back and how the look's strength fades (0091ee90, 00920b90) with the length of a tick
// (00591b80), the same thing on the console: at 120 frames a second a turn limited to so many degrees a second could go four
// times as far. While player control runs, that length is the frame's.
// P0237: and it is given the game's time in the whole frame. The engine hands it its first pass's (FrameTime::step), the same
// where a frame has one tick. A frame of several ticks goes through the stages once for each, player control in the first
// alone: at 50 frames and 120 ticks a second less than half of the time reached it, in uneven parts (10 ms, 10 ms, 1 ms), and
// the camera's kick, its way back and everything else above went by that (B0405).
#include "omaha/player_control/player_control_frame.h"

#include "engine/frame/game_time.h"
#include "engine/frame/tick_stage.h"

namespace d1::omaha {
namespace {
thread_local const float* t_seconds;  // of the frame player control is run for, on its thread
}

D1_GAME_ABI void player_control_frame_enhanced(float elapsed, float seconds, int32_t ticks) {
    seconds = engine::frame_time_now().seconds;  // P0237
    player_control_frame_with(elapsed, seconds, ticks, [](float* e, float* s) {
        t_seconds = s;
        game_function<D1_GAME_ABI void(float*, float*)>(0x0091ee90)(e, s);
        t_seconds = nullptr;
    });
}
D1_ENHANCED(00929ef0, player_control_frame_enhanced);

D1_GAME_ABI float tick_length_enhanced() { return t_seconds ? *t_seconds : tick_length(); }
D1_ENHANCED(00591b80, tick_length_enhanced);

}  // namespace d1::omaha
