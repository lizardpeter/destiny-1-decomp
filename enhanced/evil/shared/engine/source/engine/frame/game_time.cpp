// P0130: the world runs at its own speed whatever the frame rate. The shipped data (018dcaa4) gives every frame one whole
// tick, right on a console that draws exactly 30 frames a second; at 120 the world ran four times as fast. The
// engine's own count is used instead: a tick when the elapsed time amounts to one, none in most frames above 30 a
// second, the part left over carried on.
//
// As many ticks as are due, so the world keeps its speed at any frame rate (P0139 made frames with several work). The engine's
// limit, two in a frame when online, would tie it to the frame rate again below 15 frames a second, and below 60 with 120
// ticks. The limit is a time instead: a frame longer than a tenth of a second counts as a tenth, or the seconds a load took
// would be run through afterwards.
//
// ticks_behind() and ticks_run() (engine/frame/between_ticks.h) come from the same count.
#include "engine/frame/game_time.h"

#include <algorithm>

#include "engine/frame/between_ticks.h"

namespace d1::engine {

constexpr float kLongestFrame = 0.1f;  // seconds

D1_GAME_ABI void game_time_advance_enhanced(float elapsed, float* seconds, int32_t* ticks, float* real_seconds,
                                            int32_t* real_ticks) {
    game_time_advance_as(std::min(elapsed, kLongestFrame), seconds, ticks, real_seconds, real_ticks, false, false);
}
D1_ENHANCED(00591710, game_time_advance_enhanced);

float ticks_behind() { return std::clamp(1.0f - game_time_control()->remainder, 0.0f, 1.0f); }
uint32_t ticks_run() { return game_time()->ticks; }

}  // namespace d1::engine
