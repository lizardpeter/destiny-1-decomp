// Enhanced camera_impulse_sample (00900ad0), P0003: the camera kick the same at any tick rate (B0001).
//
// Impulse amounts were authored per 30 Hz tick: the original scales them by tick / nominal tick, which is 1 at
// any fixed rate, so at 144 ticks a second the kick lands 144 times a second (measured: about 5x the recoil).
// Here the factor is the tick's length in 30 Hz ticks (tick x 30): the same total kick at any rate, and the
// console's amounts at 30. Everything else is the faithful code (include/omaha/player_control/camera_impulse.h).
#include "omaha/player_control/camera_impulse.h"

namespace d1::omaha {

namespace {
constexpr float kAuthoredTickRate = 30.0f;  // the console's tick rate, the rate the impulses were tuned at
}

D1_GAME_ABI bool camera_impulse_sample_enhanced(float tick, int32_t slot, float* total, float* kick, float* third) {
    float a[2] = {0.0f, 0.0f};
    float b[2] = {0.0f, 0.0f};
    bool active = false;
    if (!game_function<D1_GAME_ABI bool()>(0x00906f70)()) {
        const int32_t unit = game_function<D1_GAME_ABI int32_t(int32_t)>(0x00923110)(slot);
        float zoom = 1.0f;
        if (unit != -1) {
            const int16_t level = game_function<D1_GAME_ABI int16_t(int32_t)>(0x00bd35b0)(unit);
            const float mag = game_function<D1_GAME_ABI float(int32_t, int32_t)>(0x00bd3740)(unit, level);
            zoom = mag > 0.0001f ? 1.0f / mag : 1.0f;
        }
        if (slot == 0) camera_impulse_accumulate(zoom * (tick * kAuthoredTickRate), a, b, active);  // P0003
    }
    game_function<D1_GAME_ABI void(float*, float, float)>(0x000ab3c0)(total, b[0] + a[0], b[1] + a[1]);
    game_function<D1_GAME_ABI void(float*, float, float)>(0x000ab3c0)(kick, a[0], a[1]);
    game_function<D1_GAME_ABI void(float, float, float*)>(0x000aa760)(0.0f, 0.0f, third);
    return active;
}
D1_ENHANCED(00900ad0, camera_impulse_sample_enhanced);

}  // namespace d1::omaha
