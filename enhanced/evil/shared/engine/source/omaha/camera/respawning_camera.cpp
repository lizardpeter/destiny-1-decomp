// Enhanced c_respawning_camera update (008f7730), P0136: behind a team mate's view the camera turns with it, and
// follows its movement, as fast as on the console at any frame rate (B0271).
//
// The original turns 3.75% of the way (0.75 x 0.1 x 0.5) every frame, and lets its offset move for the length of a
// tick every frame. Cameras are updated once a frame, so at 144 frames a second and 30 ticks both are 4.8 times too
// fast. Here both go by the frame's length (P0135).
#include "omaha/camera/respawning_camera.h"
#include "omaha/main/tick_rate.h"

namespace d1::omaha {

D1_GAME_ABI void respawning_camera_update_enhanced(float seconds, RespawningCamera* camera, int32_t view, CameraResult* result) {
    constexpr float kShare = 0.75f * 0.1f * 0.5f;
    const RespawningCameraStep step{share_per_authored_tick(kShare, seconds) / kShare, seconds};
    respawning_camera_step(seconds, camera, view, result, &step);
}
D1_ENHANCED(008f7730, respawning_camera_update_enhanced);

}  // namespace d1::omaha
