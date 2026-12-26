// Reconstruction entry points for verify_input_pad.py.
#include "d1/image.h"

namespace d1::engine {
D1_GAME_ABI void input_set_vibration_suppressed(uint8_t);
D1_GAME_ABI uint8_t input_pad_connected(int32_t);
D1_GAME_ABI uint8_t* gamepad_state_get(int32_t);
D1_GAME_ABI void input_pad_set_vibration(int32_t, float, float, float, float);
D1_GAME_ABI void input_pad_set_light_bar(int32_t, const float*);
D1_GAME_ABI bool input_any_pad_button_down(uint32_t);
D1_GAME_ABI int32_t gamepad_user();
D1_GAME_ABI bool gamepad_remote_play(int32_t);
}  // namespace d1::engine

extern "C" {
void recon_suppress(uint8_t v) { d1::engine::input_set_vibration_suppressed(v); }
uint8_t recon_connected(int32_t slot) { return d1::engine::input_pad_connected(slot); }
uint8_t* recon_state(int32_t slot) { return d1::engine::gamepad_state_get(slot); }
void recon_vibration(int32_t slot, float a, float b, float c, float d) {
    d1::engine::input_pad_set_vibration(slot, a, b, c, d);
}
void recon_light(int32_t slot, const float* rgb) { d1::engine::input_pad_set_light_bar(slot, rgb); }
bool recon_down(uint32_t button) { return d1::engine::input_any_pad_button_down(button); }
int32_t recon_user() { return d1::engine::gamepad_user(); }
bool recon_remote_play(int32_t slot) { return d1::engine::gamepad_remote_play(slot); }
}
