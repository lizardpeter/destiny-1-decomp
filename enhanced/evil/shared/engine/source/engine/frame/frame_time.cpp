// P0139: frames with several simulation ticks. The engine has them, one pass of the game's stages for each, but the shipped
// game never runs more than one, and nothing had shown what breaks: work that is shared out between even and odd frames
// goes by a counter that every pass moves on (*026c70d8), and some of it is done in a frame's first pass only (the network's,
// 00ae8060). With two passes in every frame that counter was always odd there, so what waits for an even one never came: the
// session's news of the player (00b25870), and so the start of a level. Here the counter counts frames.
#include "engine/frame/frame_time.h"

#include "omaha/main/tick_constants.h"

namespace d1::engine {

D1_GAME_ABI void frame_time_publish_enhanced(int32_t previous, int32_t next) {
    frame_time_publish(previous, next);
    omaha::authored_frame(frame_time_now().first_pass ? frame_time_now().elapsed : 0.0f);  // (P0140)
    omaha::frame_length(frame_time_now().seconds);
    // (the pass before is done by now; the one starting adds one)
    if (uint8_t* const slice = timeslice(); slice && !frame_time_now().first_pass) --*slice;
}
D1_ENHANCED(00591d40, frame_time_publish_enhanced);

}  // namespace d1::engine
