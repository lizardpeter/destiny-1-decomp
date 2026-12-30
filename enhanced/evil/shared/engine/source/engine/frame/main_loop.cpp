// Enhanced main_loop (00594460), P0021: frames paced apart from the simulation tick.
//
// On the console the next frame is due one tick period after the last one started, so the frame rate is the
// tick rate (30). The engine itself keeps them apart everywhere else: the frame-time code (00591710) turns
// each frame's real elapsed time into however many ticks are due (zero included, the remainder carried), the
// game stage runs player control once per frame and the due ticks after it, and the camera is a stage of its
// own that runs every frame. Here the next frame is due at the PC's frame pacing (render::frame_period_us: 0,
// the default, for as fast as the renderer and display allow, or 1 / fps), while the time control's period
// stays the tick period. Look and camera then follow the latest input every frame; the world ticks at its
// fixed rate. P0087: a frame starts so that it is ready when the GPU gets free for it: started
// earlier it would wait in line, up to three frames long, and its input with it (native/src/frame_line.h). P0146: or NVIDIA Reflex or AMD
// Anti-Lag 2 holds it back (native/gfx/backend/low_latency.h). Everything else is the faithful loop
// (include/engine/frame/frame_scheduler.h).
#include <algorithm>

#include "engine/frame/frame_scheduler.h"
#include "frame_latency.h"
#include "pc_frontend.h"

namespace d1::engine {

namespace {
// The last frame started is through the engine's three stages: the last job of its GPU stage is done (or never was).
bool stages_empty() {
    const JobHandle& last = frame_scheduler()->job_38;
    return !job_valid(last) || game_function<D1_GAME_ABI bool(uint64_t)>(0x000fba50)(job_bits(last));
}
}  // namespace

D1_GAME_ABI void main_loop_enhanced() {
    main_loop_paced(
        [](int64_t now) {
            const int64_t due = next_frame_time(now, render::frame_period_us());  // P0021
            // A frame that owes several ticks runs in passes; those after the first read no input and draw nothing but the
            // last, so there is no GPU to wait for.
            if (passes_left() != 0) return due;
            // (the loop wakes this much before a frame is due and starts it then: B0398)
            if (due > now + kStartsEarly) return due;
            const int64_t paced = frame_latency::next_start(now, stages_empty);  // P0087
            if (paced <= now) return std::min(due, now);
            // (waited in pieces of 4 ms, asked again after each: the GPU may run out of work sooner than expected)
            return std::min(paced, now + 4000);
        },
        // (a further pass takes the time of its frame's first)
        [] { return passes_left() == 0 ? frame_latency::start() : int64_t(0); });  // P0146, P0231
}
D1_ENHANCED(00594460, main_loop_enhanced);

}  // namespace d1::engine
