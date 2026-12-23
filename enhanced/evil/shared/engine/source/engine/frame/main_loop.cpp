// Enhanced main_loop (00594460), P0021: frames paced apart from the simulation tick.
//
// On the console the next frame is due one tick period after the last one started, so the frame rate is the
// tick rate (30). The engine itself keeps them apart everywhere else: the frame-time code (00591710) turns
// each frame's real elapsed time into however many ticks are due (zero included, the remainder carried), the
// game stage runs player control once per frame and the due ticks after it, and the camera is a stage of its
// own that runs every frame. Here the next frame is due at the PC's frame pacing (render::frame_period_us: 0,
// the default, for as fast as the renderer and display allow, or 1 / fps), while the time control's period
// stays the tick period. Look and camera then follow the latest input every frame; the world ticks at its
// fixed rate. P0087: nor is a frame started before the GPU can take it: started earlier it would wait in line,
// up to three frames long, and its input with it (native/src/frame_pace.h). Everything else is the faithful loop
// (include/engine/frame/frame_scheduler.h).
#include <algorithm>

#include "engine/frame/frame_scheduler.h"
#include "frame_latency.h"
#include "pc_frontend.h"

namespace d1::engine {

D1_GAME_ABI void main_loop_enhanced() {
    main_loop_paced([](int64_t now) {
        // (the loop asks again after each frame it starts)
        static int64_t last = 0;
        static bool passes = false;
        const int64_t start = frame_scheduler()->frame_start_us;
        // The input of a frame is read in its first pass; the passes after it, one for each further tick, belong to it.
        if (start != last && !passes) frame_latency::started(now - start);
        last = start, passes = passes_left() != 0;
        const int64_t due = next_frame_time(now, render::frame_period_us());  // P0021
        if (passes) return due;  // (at once: they draw nothing but the last, so there is no GPU to wait for)
        const int64_t paced = frame_latency::next_start(start);                 // P0087
        if (paced <= due) return due;
        // (waited in pieces of 4 ms, asked again after each: the GPU may run out of work sooner than expected)
        return std::min(paced, std::max(due, now + 4000));
    });
}
D1_ENHANCED(00594460, main_loop_enhanced);

}  // namespace d1::engine
