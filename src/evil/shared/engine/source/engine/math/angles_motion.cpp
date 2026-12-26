// Radian reductions and time steps. Names and source path are proposals.
#include <cmath>
#include <xmmintrin.h>

#include "d1/image.h"

namespace d1 {
namespace {

constexpr float kPi = 3.1415927f;
constexpr float kTau = 6.2831855f;

// These two calls read initialized globals. The range reductions below use literal data.
D1_GAME_ABI float angle_separation(float from, float to) {
    const float turn = image_global<float>(0x0295a874);
    const float half = image_global<float>(0x0295a880);
    float d = to - from;
    if (!(d >= 0.0f)) d += turn;
    const float excess = d - turn;
    if (!(excess <= 0.0f)) d = excess;
    return d - half >= 0.0f ? turn - d : d;
}
D1_FAITHFUL(000913d0, angle_separation);

D1_GAME_ABI float signed_angle_delta(float from, float to) {
    const float half = image_global<float>(0x0295a880);
    float d = to - from;
    if (d - half >= 0.0f) d -= image_global<float>(0x0295a874);
    if (d + half <= 0.0f) d += image_global<float>(0x0295a874);
    return d;
}
D1_FAITHFUL(00091420, signed_angle_delta);

D1_GAME_ABI float wrap_angle_positive(float angle) {
    if (angle < 0.0f) {
        angle += kTau;
        if (angle < 0.0f) angle += std::ceil(-angle / kTau) * kTau;
        if (angle >= kTau) angle = 0.0f;
    } else if (angle >= kTau) {
        angle -= kTau;
        if (angle >= kTau) angle -= std::floor(angle / kTau) * kTau;
        if (angle < 0.0f) angle = 0.0f;
    }
    return angle;
}
D1_FAITHFUL(00091470, wrap_angle_positive);

D1_GAME_ABI float wrap_angle_signed(float angle) {
    if (angle < -kPi) {
        angle += kTau;
        if (angle < -kPi) angle += std::ceil(-(angle + kPi) / kTau) * kTau;
    } else if (angle > kPi) {
        angle -= kTau;
        if (angle >= kPi) angle -= std::floor((angle + kPi) / kTau) * kTau;
    }
    return angle;
}
D1_FAITHFUL(00091500, wrap_angle_signed);

D1_GAME_ABI float wrap_angle_truncated(float angle) {
    const float shifted = angle + kPi;
    // B0302: the quotient conversion is signed 32-bit, including the indefinite result on overflow.
    const int turns = _mm_cvtt_ss2si(_mm_set_ss(shifted / kTau));
    float remainder = shifted - float(turns) * kTau;
    if (remainder < 0.0f) remainder += kTau;
    return remainder - kPi;
}
D1_FAITHFUL(000a99c0, wrap_angle_truncated);

D1_GAME_ABI bool approach_with_speed_limit(float goal, float dt, float acceleration, float speed_limit,
                                           float low, float high, float* position, float* velocity,
                                           uint8_t wrap) {
    const float origin = *position;
    const float speed = *velocity;
    float distance = goal - origin;
    if (wrap) {
        const float half = (high - low) * 0.5f;
        if (distance > half) distance += half * -2.0f;
        else if (distance < -half) distance = (half + half) + distance;
    }
    const float step = dt * acceleration * dt;
    const float cap = dt * speed_limit;
    const float tolerance = step - cap >= 0.0f ? cap : step;
    const bool reached = tolerance >= std::fabs(distance - speed * dt);
    float next = goal, next_speed = 0.0f;
    if (!reached) {
        const float stop_sq = (acceleration + acceleration) * std::fabs(distance);
        float desired = speed_limit;
        if (!(stop_sq >= speed_limit * speed_limit))
            desired = _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(stop_sq)));
        if (distance < 0.0f) desired = -desired;
        float change = (desired - speed) / dt;
        if (!(change + acceleration >= 0.0f)) change = -acceleration;
        if (change - acceleration >= 0.0f) change = acceleration;
        next_speed = speed + change * dt;
        // B0301: displacement uses the updated velocity plus another half step.
        next = origin + (next_speed + change * 0.5f * dt) * dt;
        if (wrap) {
            if (next < low) next = (high - low) + next;
            else if (next > high) next -= high - low;
        }
    }
    if (next < low) next = low;
    else if (next > high) next = high;
    *velocity = next_speed;
    *position = next;
    return reached;
}
D1_FAITHFUL(000aa7e0, approach_with_speed_limit);

D1_GAME_ABI void spring_step_xyz(float stiffness, float damping, float dt, float position[3], float velocity[3],
                                 const float target[3]) {
    for (int i = 0; i < 3; ++i) {
        const float force = (target[i] - position[i]) * stiffness - velocity[i] * damping;
        position[i] = (position[i] + velocity[i] * dt) + force * 0.5f * dt * dt;
        velocity[i] = force * dt + velocity[i];
    }
}
D1_FAITHFUL(000aa980, spring_step_xyz);

}  // namespace
}  // namespace d1
