// Reconstruction side of verify_input_lifecycle.py.
#include "engine/input/gamepad.h"

namespace d1::engine {
D1_GAME_ABI bool input_globals_init();
D1_GAME_ABI void input_globals_dispose();
D1_GAME_ABI void input_keyboard_buffer_link(uint64_t);
D1_GAME_ABI uint32_t input_take_update();
D1_GAME_ABI uint64_t input_release_update();
D1_GAME_ABI bool input_update_owned();
D1_GAME_ABI void input_clear_vibration();
D1_GAME_ABI void gamepad_poll_all(int32_t, int32_t, uint8_t*, GamepadState*);
}  // namespace d1::engine

extern "C" {
bool recon_init() { return d1::engine::input_globals_init(); }
void recon_dispose() { d1::engine::input_globals_dispose(); }
void recon_link(uint64_t handle) { d1::engine::input_keyboard_buffer_link(handle); }
uint32_t recon_take() { return d1::engine::input_take_update(); }
uint64_t recon_release() { return d1::engine::input_release_update(); }
bool recon_owned() { return d1::engine::input_update_owned(); }
void recon_clear() { d1::engine::input_clear_vibration(); }
void recon_poll(int32_t ms, int32_t count, uint8_t* connected, d1::engine::GamepadState* states) {
    d1::engine::gamepad_poll_all(ms, count, connected, states);
}
}
