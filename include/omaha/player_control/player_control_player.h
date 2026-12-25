// The sections of player_control_update_player (0091b500), shared by the faithful function (src/) and its
// enhanced override (enhanced/), which changes only how the keyboard and mouse look is treated.
#pragma once
#include <xmmintrin.h>

#include <cstdint>

#include "engine/input/input_abstraction.h"

namespace d1::omaha {

using engine::InputAbstractionPlayer;

D1_GAME_ABI void player_control_update_player(float dt, float f2, int32_t slot, uint32_t player,
                                              InputAbstractionPlayer* state, uint8_t* control, float* action);

namespace player_control {
template <class F>
F* fn(uint64_t va) { return game_function<F>(va); }

// The look state that crosses sections: the sticks as floats (section 1; B0007: in per-frame look mode
// section 1 doesn't run and the original reads o[2], o[3] from a local never written; here they are 0).
struct LookFrame {
    float o[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    float kick[2] = {0.0f, 0.0f};   // rbp-0x178: from 00900ad0, plus the weapon sway
    float recoil[2] = {0.0f, 0.0f}; // rbp-0x298
    uint8_t kick_block[8];          // rbp-0x230 (00900ad0's third output, passed on to 0091da30)
    bool kicked = false;            // rbp-0x321
};

int32_t& control_unit(uint8_t* control);
const uint8_t* object_datum(uint32_t handle);           // an object (handle & 0x1fff in the table at 026897f8)
int32_t def_i32(const uint8_t* def, int off);           // the 32 bits at an offset of one
float& control_float(uint8_t* control, int off);

// Section 1: stick look (stick mode only): the sticks, snap, response curves and the axes.
void stick_look(int32_t slot, uint32_t player, InputAbstractionPlayer& st, float* o);
// Section 2: the camera kick and the weapon sway.
void kick_and_sway(float f2, int32_t slot, InputAbstractionPlayer& st, uint8_t* control, LookFrame& f);
// Section 3: recoil growth and recovery; true when it recovered this update.
bool recoil(float f2, uint8_t* control, LookFrame& f);
// Section 4b: the look acceleration ramp's two factors (stick mode only).
void look_ramp(float dt, int32_t slot, uint32_t player, const LookFrame& f, float factors[2]);
// Section 5a: the curve record's rate limit (stick mode only).
void limit_rates(int32_t slot, uint32_t player, float rate[2]);
// Section 6a: the camera kick to the camera.
void apply_kick(float dt, int32_t slot, uint32_t player, LookFrame& f);
// Section 5b: the zoom slowdown.
void zoom_rates(uint8_t* pc, float rate[2]);
// Section 6b: the movement basis rotated by a moving platform.
__m128 platform_basis(__m128 basis, __m128 platform_q, const float* own_q);
// Section 7: aim friction (the console's aim assist slowdown).
void aim_friction(float dt, float f2, const uint8_t* tuning, float move[4], float rate[2], const float* action);
// Section 9: a moving platform's turn added to the look.
void platform_turn(uint8_t* pc, float* action);
// Section 10: the recoil bookkeeping.
void recoil_bookkeeping(uint8_t* control, const float* action);
}  // namespace player_control

}  // namespace d1::omaha
