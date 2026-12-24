// shader_time (0082f460), include/engine/frame/shader_time.h. Verified by tests/replay/verify_shader_time.py.
#include "engine/frame/shader_time.h"

#include "engine/frame/game_time.h"
#include "engine/frame/tick_stage.h"

namespace d1::engine {

D1_GAME_ABI void shader_time(ShaderTime* time, int32_t frame) {
    const bool by_frames = image_global<uint8_t>(0x02709848) != 0;
    time->frame = frame;
    if (!(game_function<D1_GAME_ABI uint64_t()>(0x002411b0)() & 0xff)) {  // no game runs
        time->tick = 0;
        time->tick_seconds = 0x1.111112p-5f;
        time->seconds = time->seconds_420 = time->second = 0.0f;
        time->frame_seconds = by_frames ? float(frame) * image_global<float>(0x01663180) : 0.0f;
        time->unknown_1c = 0.0f;
        time->unknown_20 = 0;
        return;
    }
    const auto ticks = game_function<D1_GAME_ABI int32_t(float)>(0x00591c80);  // (seconds)
    const auto seconds = game_function<D1_GAME_ABI float(float)>(0x005916e0);  // (ticks)
    const int32_t most = ticks(image_global<float>(0x01663184)), middle = ticks(image_global<float>(0x01663188)),
                  least = ticks(image_global<float>(0x0166318c));
    const int32_t tick = int32_t(game_time()->ticks);
    time->tick = uint32_t(tick);
    time->tick_seconds = game_function<D1_GAME_ABI float()>(0x0023fd10)();  // (the renderer's way to 00591b80)
    time->seconds = seconds(float(tick % most));
    time->seconds_420 = seconds(float(tick % middle));
    time->second = seconds(float(tick % least));
    time->frame_seconds = by_frames ? time->tick_seconds * float(frame % most) : time->seconds;
    // (a function's static: an object of the class at 01949650)
    uint8_t* const guard = &image_global<uint8_t>(0x0295b330);
    uint64_t* const object = &image_global<uint64_t>(0x0295b320);
    if (!*guard && game_function<D1_GAME_ABI int32_t(uint8_t*)>(0x012aa7d0)(guard)) {
        object[0] = kImageBase + 0x01949660;
        object[1] = 0;
        game_function<D1_GAME_ABI void(uint8_t*)>(0x012aa7e0)(guard);
    }
    time->unknown_1c = game_function<D1_GAME_ABI float(uint64_t*)>(0x008b64d0)(object);
    time->unknown_20 = image_global<uint64_t>(0x026c6ff8 + uint64_t(int64_t(image_global<int32_t>(0x026c7048)) * 0x38));
}
D1_FAITHFUL(0082f460, shader_time);

}  // namespace d1::engine
