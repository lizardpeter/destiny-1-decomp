// Enhanced main_loop (00594460), P0021: frames paced apart from the simulation tick.
//
// On the console the next frame is due one tick period after the last one started, so the frame rate is the
// tick rate (30). The engine itself keeps them apart everywhere else: the frame-time code (00591710) turns
// each frame's real elapsed time into however many ticks are due (zero included, the remainder carried), the
// game stage runs player control once per frame and the due ticks after it, and the camera is a stage of its
// own that runs every frame. Here the next frame is due at the PC's frame pacing (render::frame_period_us: 0,
// the default, for as fast as the renderer and display allow, or 1 / fps), while the time control's period
// stays the tick period. Look and camera then follow the latest input every frame; the world ticks at its
// fixed rate. Everything else is the faithful loop (include/engine/frame/frame_scheduler.h).
#include "engine/frame/frame_scheduler.h"
#include "pc_frontend.h"

namespace d1::engine {

D1_GAME_ABI void main_loop_enhanced() {
    main_loop_paced([](int64_t now) { return next_frame_time(now, render::frame_period_us()); });  // P0021
}
D1_ENHANCED(00594460, main_loop_enhanced);

}  // namespace d1::engine
