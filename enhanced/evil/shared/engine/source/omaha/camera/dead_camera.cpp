// Enhanced c_dead_camera update (008e1330), P0133: the camera of a dead player follows the body, and turns to what
// killed the player, as fast as on the console at any frame rate (B0268).
//
// The original goes a tenth of the way every frame. Cameras are updated once a frame, so at 144 frames a second it
// catches up 4.8 times as fast as on the console and shows each jolt of the body. Here the share depends on the
// frame's length; at 30 frames a second it is the original's tenth.
#include "omaha/camera/dead_camera.h"
#include "omaha/main/tick_rate.h"

namespace d1::omaha {

D1_GAME_ABI void dead_camera_update_enhanced(float seconds, DeadCamera* camera, void*, CameraResult* result) {
    dead_camera_follow(seconds, camera, result, share_per_authored_tick(0.1f, seconds));
}
D1_ENHANCED(008e1330, dead_camera_update_enhanced);

}  // namespace d1::omaha
