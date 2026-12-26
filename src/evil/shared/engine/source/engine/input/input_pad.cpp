// Input pad queries and feedback writes, 000ad2f0 through 000ae550.
// Proposed path and names (docs/source-tree.md, records/names.tsv).
#include <cstring>

#include "engine/input/gamepad.h"
#include "engine/input/input_globals.h"

namespace d1::engine {
namespace {
constexpr uint64_t kBlockedPadVa = 0x01ad4e00;
static_assert(offsetof(InputPadBuffer, unknown_000) == 0);
static_assert(sizeof(InputPadBuffer::pads[0]) == sizeof(GamepadState));
static_assert(offsetof(GamepadState, trigger_frames) == 4 && offsetof(GamepadState, button_frames) == 6);
static_assert(offsetof(InputPadBuffer, unknown_310) == 0x310 && sizeof(GamepadMotors) == 16);
static_assert(offsetof(InputPadBuffer, unknown_350) == 0x350 && sizeof(float[3]) == 12);
static_assert(offsetof(InputGlobals, unknown_002) == 2);
static_assert(offsetof(GamepadRecord, opened) == 0x10 && offsetof(GamepadRecord, remote_play) == 0x15);

InputPadBuffer& current_buffer() {
    auto& g = input_globals();
    return g.buffers[g.buffer_index];
}

// 000ae1e0 stores each gamepad_poll result at the start of the buffer.
uint8_t connected(const InputPadBuffer& buffer, int32_t slot) {
    return buffer.unknown_000[slot];
}
uint8_t* blocked_pad() { return &image_global<uint8_t>(kBlockedPadVa); }
}  // namespace

// input_update ORs this byte with the input block when it sends the vibration request.
D1_GAME_ABI void input_set_vibration_suppressed(uint8_t suppressed) {
    input_globals().unknown_002 = suppressed;
}
D1_FAITHFUL(000ad2f0, input_set_vibration_suppressed);

D1_GAME_ABI uint8_t input_pad_connected(int32_t slot) {
    return connected(current_buffer(), slot);
}
D1_FAITHFUL(000ad470, input_pad_connected);

D1_GAME_ABI uint8_t* gamepad_state_get(int32_t slot) {
    auto& b = current_buffer();
    if (!connected(b, slot)) return nullptr;
    return input_globals().blocked ? blocked_pad() : b.pads[slot];
}
D1_FAITHFUL(000ad490, gamepad_state_get);

// All four floats are stored. gamepad_vibration consumes the first two.
D1_GAME_ABI void input_pad_set_vibration(int32_t slot, float large, float small, float third, float fourth) {
    const float values[] = {large, small, third, fourth};
    std::memcpy(current_buffer().unknown_310 + slot * sizeof(GamepadMotors), values, sizeof(values));
}
D1_FAITHFUL(000ad5a0, input_pad_set_vibration);

D1_GAME_ABI void input_pad_set_light_bar(int32_t slot, const float* rgb) {
    auto* dest = current_buffer().unknown_350 + slot * sizeof(float[3]);
    // Blue is copied before the red/green pair, also when the two ranges overlap.
    std::memmove(dest + 2 * sizeof(float), rgb + 2, sizeof(float));
    std::memmove(dest, rgb, 2 * sizeof(float));
}
D1_FAITHFUL(000ad610, input_pad_set_light_bar);

// Frame counters run from the two triggers straight into the fifteen buttons.
D1_GAME_ABI bool input_any_pad_button_down(uint32_t button) {
    const auto& b = current_buffer();
    const bool blocked = input_globals().blocked != 0;
    for (int slot = 0; slot < 4; ++slot) {
        if (!connected(b, slot)) continue;
        const auto* state = blocked ? blocked_pad() : b.pads[slot];
        if (state[offsetof(GamepadState, trigger_frames) + button]) return true;
    }
    return false;
}
D1_FAITHFUL(000ad6f0, input_any_pad_button_down);

D1_GAME_ABI int32_t gamepad_user() {
    return gamepad_module().user;
}
D1_FAITHFUL(000ad9f0, gamepad_user);

D1_GAME_ABI bool gamepad_remote_play(int32_t slot) {
    const auto& pad = gamepad_module().pad[slot];
    return pad.opened && pad.remote_play;
}
D1_FAITHFUL(000ae550, gamepad_remote_play);

}  // namespace d1::engine
