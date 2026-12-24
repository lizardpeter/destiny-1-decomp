// P0141: what moves in shaders (water, clouds, scrolling surfaces) is drawn at the frame's time. The shaders were given the
// current tick's, so it moved 30 times a second whatever the frame rate. The time is the one everything else is
// drawn at (engine/frame/between_ticks.h), at most a tick behind.
#include "engine/frame/shader_time.h"

#include "engine/frame/between_ticks.h"
#include "engine/frame/tick_stage.h"

namespace d1::engine {

D1_GAME_ABI void shader_time_enhanced(ShaderTime* time, int32_t frame) {
    shader_time(time, frame);
    if (!time->tick) return;  // (no game runs)
    const bool same = time->frame_seconds == time->seconds;
    const float behind = ticks_behind() * time->tick_seconds;
    // (just after a period begins the time is still the last one's end)
    const auto earlier = [behind](float t, uint64_t period) { return t >= behind ? t - behind : t - behind + image_global<float>(period); };
    time->seconds = earlier(time->seconds, 0x01663184);
    time->seconds_420 = earlier(time->seconds_420, 0x01663188);
    time->second = earlier(time->second, 0x0166318c);
    if (same) time->frame_seconds = time->seconds;
}
D1_ENHANCED(0082f460, shader_time_enhanced);

}  // namespace d1::engine
