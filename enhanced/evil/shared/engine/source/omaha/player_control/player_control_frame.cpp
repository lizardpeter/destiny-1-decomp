// P0138: player control's limits by the frame's length. It runs once per frame, but works out how far the view may turn in
// the frame, how fast it is pulled back and how the look's strength fades (0091ee90, 00920b90) with the length of a tick
// (00591b80), the same thing on the console: at 120 frames a second a turn limited to so many degrees a second could go four
// times as far. While player control runs, that length is what it is run for: the frame's, or the pass's.
// P0240: player control runs in every pass of a frame (tick_stage.cpp), so for every tick of the world, each time with the pass's
// time and what the keyboard and mouse did in it (control_steps.h). It ran in the first pass alone. At 50 frames and 120 ticks a
// second less than half of the time reached it, in uneven parts (B0405; P0237 gave it the frame's), and the ticks after the
// first had no input of their own: a key let go and pressed again within a frame was never seen (B0408).
#include "../../engine/input/control_steps.h"
#include "omaha/player_control/player_control_frame.h"

#include "engine/frame/game_time.h"
#include "engine/frame/tick_stage.h"

namespace d1::omaha {
namespace {
thread_local const float* t_seconds;  // of the frame player control is run for, on its thread
}

D1_GAME_ABI void player_control_frame_enhanced(float elapsed, float seconds, int32_t ticks) {
    // (`seconds` is the pass's; `elapsed` and `ticks` are the frame's: this pass's share, and its one tick)
    static int number, count;
    const engine::FrameTime& time = engine::frame_time_now();
    if (time.first_pass) number = 0, count = ticks > 1 ? ticks : 1;
    if (time.seconds > 0.0f) elapsed *= seconds / time.seconds;
    ticks = ticks > 0;
    const engine::control_steps::Step step(number++, count, ticks || !(seconds > 0.0f));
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
