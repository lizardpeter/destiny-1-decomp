// camera_impulse_sample (00900ad0): this tick's weapon camera kick for a player slot. Each active impulse adds
// its curve's value at the impulse's current time, times its amplitude and the tick factor, to one of two sums:
// the total goes to the view, the secondary sum also to the kick output. B0001: the amounts are per tick (the
// tick factor is tick / nominal tick, 1 on the console), so the kick grows with the tick rate.
// The file path is a proposal (docs/source-tree.md); the names are made up (records/names.tsv).
#include "omaha/player_control/camera_impulse.h"

namespace d1::omaha {

// The impulses' sums for one tick: each active impulse's curve value at its time, times its amplitude, scale
// and the tick factor, along its direction, into a (secondary impulses) or b.
void camera_impulse_accumulate(float factor, float a[2], float b[2], bool& active) {
    CameraImpulses* imp = image_global<CameraImpulses*>(kCameraImpulsesPointer);
    for (int i = 0; i < 8; ++i) {
        const CameraImpulse& e = imp->slots[i];
        if (e.definition == -1) continue;
        const uint8_t* def = tag_data(e.definition);
        float t = imp->elapsed[i];
        const float duration = *reinterpret_cast<const float*>(def + kImpulseDefinitionDuration) * e.duration_scale;
        if (e.looping) t = game_function<D1_GAME_ABI float(float, float)>(0x012ab990)(t, duration);  // fmodf
        active = true;
        if (!(duration >= 0.0f) || !(duration >= t)) continue;
        float u = t / duration;
        if (!(u >= 0.0f)) u = 0.0f;
        const float x = u + -1.0f >= 0.0f ? 1.0f : u;
        float v = game_function<D1_GAME_ABI float(float, const void*)>(0x00239650)(x, def + kImpulseDefinitionCurve);
        v = v * e.amplitude;
        v = v * e.scale;
        v = factor * v;
        float* sum = e.secondary ? a : b;
        sum[0] = v * e.direction[0] + sum[0];
        sum[1] = v * e.direction[1] + sum[1];
    }
}

D1_GAME_ABI bool camera_impulse_sample(float tick, int32_t slot, float* total, float* kick, float* third) {
    float a[2] = {0.0f, 0.0f};  // secondary impulses (rbp-0x40)
    float b[2] = {0.0f, 0.0f};  // the others (rbp-0x38)
    bool active = false;
    float sum_a1 = 0.0f;  // rbp-0x48: the tick factor, then a[1]
    float a0 = 0.0f, b0 = 0.0f, b1 = 0.0f;
    if (!game_function<D1_GAME_ABI bool()>(0x00906f70)()) {
        const int32_t unit = game_function<D1_GAME_ABI int32_t(int32_t)>(0x00923110)(slot);
        float zoom = 1.0f;
        if (unit == -1) {
            zoom = 1.0f / zoom;
        } else {
            const int16_t level = game_function<D1_GAME_ABI int16_t(int32_t)>(0x00bd35b0)(unit);
            const float mag = game_function<D1_GAME_ABI float(int32_t, int32_t)>(0x00bd3740)(unit, level);
            zoom = mag > 0.0001f ? 1.0f / mag : 1.0f;
        }
        const float nominal = game_function<D1_GAME_ABI float()>(0x00591b80)();
        if (slot == 0) {
            const float factor = zoom * (tick / nominal);  // B0001
            camera_impulse_accumulate(factor, a, b, active);
            a0 = a[0], sum_a1 = a[1], b0 = b[0], b1 = b[1];
        }
    }
    game_function<D1_GAME_ABI void(float*, float, float)>(0x000ab3c0)(total, b0 + a0, b1 + sum_a1);
    game_function<D1_GAME_ABI void(float*, float, float)>(0x000ab3c0)(kick, a0, sum_a1);
    game_function<D1_GAME_ABI void(float, float, float*)>(0x000aa760)(0.0f, 0.0f, third);
    return active;
}
D1_FAITHFUL(00900ad0, camera_impulse_sample);

}  // namespace d1::omaha
