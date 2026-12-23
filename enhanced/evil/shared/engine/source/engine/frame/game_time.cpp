// P0130: the world runs at its own speed whatever the frame rate. The shipped data (018dcaa4) gives every frame one whole
// tick, right on a console that draws exactly 30 frames a second; at 120 the world ran four times as fast. The
// engine's own count is used instead: a tick when the elapsed time amounts to one, none in most frames above 30 a
// second, the part left over carried on.
//
// Never more than one tick in a frame, which is all the shipped game ever ran: with two, levels don't load (seen in the
// game). What a longer frame has beyond that is carried on up to the next tick, so uneven frames lose nothing; below
// 30 frames a second the world slows down, as on the console.
//
// ticks_behind() and ticks_run() (engine/frame/between_ticks.h) come from the same count.
#include "engine/frame/game_time.h"

#include <algorithm>

#include "engine/frame/between_ticks.h"

namespace d1::engine {

static BetweenTicks g_between;

constexpr float kMostTicks = 1.999f;  // one, and as much of the next as can be carried

D1_GAME_ABI void game_time_advance_enhanced(float elapsed, float* seconds, int32_t* ticks, float* real_seconds,
                                            int32_t* real_ticks) {
    const GameTimeControl& control = *game_time_control();
    if (control.speed > 0.0f) {
        const float tick = game_function<D1_GAME_ABI float()>(0x00593890)() / control.speed;  // in real seconds
        elapsed = std::min(elapsed, (kMostTicks - control.remainder) * tick);
    }
    game_time_advance_as(elapsed, seconds, ticks, real_seconds, real_ticks, false);
    g_between.frame(uint32_t(*ticks), control.remainder);
}
D1_ENHANCED(00591710, game_time_advance_enhanced);

float ticks_behind() { return g_between.behind(); }
uint32_t ticks_run() { return game_time()->ticks; }

}  // namespace d1::engine
