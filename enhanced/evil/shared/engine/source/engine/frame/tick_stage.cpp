// P0130: the effects that go with a tick (particles, decals and the like: 007ce920, 007d8c30, 00873f50, 008819c0) advance
// by a tick's length. They were given the frame's, the same thing while every frame is a tick long; with four frames
// to a tick they would run at a quarter of their speed.
// P0227: the 3D objects in menus (your Guardian at the character screen and in the inventory) are gone through once a
// frame. The menus ask for theirs once a frame, in its last pass (0074d110 -> 00980590), and 00accd40 answers each
// request once: the next tick of the same frame found none and took the object out again, so it was missing whenever
// a frame had several ticks. The rest is the faithful stage (include/engine/frame/tick_stage.h).
// P0240: the player is controlled in every pass of a frame, so for every tick of the world, not in the first alone: each tick has the
// input of its own time (control_steps.h), whatever the frame rate.
#include "engine/frame/tick_stage.h"

#include "engine/frame/game_time.h"

namespace d1::engine {

D1_GAME_ABI void tick_begin_stage_enhanced() {
    tick_begin_stage_with([] {
        if (!game_function<D1_GAME_ABI bool()>(0x00b9ff20)()) return;
        const FrameTime& time = frame_time_now();
        game_function<D1_GAME_ABI void()>(0x000ad120)();
        game_function<D1_GAME_ABI void(float, float, int32_t)>(0x00929ef0)(time.elapsed, time.step, time.ticks);
        game_function<D1_GAME_ABI void()>(0x000ad140)();
    });
}
D1_ENHANCED(0074bb00, tick_begin_stage_enhanced);

D1_GAME_ABI void tick_end_stage_enhanced() {
    tick_end_stage_with(game_time()->tick_seconds, frame_time_now().last_pass);
}
D1_ENHANCED(0074ce50, tick_end_stage_enhanced);

}  // namespace d1::engine
