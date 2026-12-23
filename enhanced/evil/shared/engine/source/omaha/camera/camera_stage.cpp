// Enhanced cameras_update (004cca40), P0135: the cameras advance by the frame's length (B0270).
//
// The camera stage runs once a frame and passes the frame's length in game time, but the original takes the length
// of a tick instead; on the console the two are the same. With frames paced apart from the tick (P0021, P0130)
// every blend between views, every zoom and every camera's own time would run as fast as frames are drawn: 4.8
// times too fast at 144 frames a second and 30 ticks, half as fast at 60 frames and 120 ticks.
//
// While the game's time stands still the frame has no length; the original goes on by a tick, and here the cameras
// go on by the tick too. A frame is taken for at most 1/15 s, the limit the directors have themselves (008e3290):
// the original never gave the observers' springs more than a tick.
#include "omaha/camera/camera_stage.h"

namespace d1::omaha {

D1_GAME_ABI void cameras_update_enhanced(float frame_seconds) {
    float seconds = frame_seconds;
    if (!(seconds > 0.0f)) seconds = game_function<D1_GAME_ABI float()>(0x00591b80)();
    constexpr float kLongest = 1.0f / 15.0f;
    cameras_advance(seconds < kLongest ? seconds : kLongest);
}
D1_ENHANCED(004cca40, cameras_update_enhanced);

}  // namespace d1::omaha
