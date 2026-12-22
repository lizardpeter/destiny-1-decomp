// P0081: the engine's gamepad module on the PC controller device (native/src/pc_controller.h). A pad slot is
// the device's slot: opening the module opens slot 0 (the player's) with no pad library or handle; each
// frame's poll reads the slot's PC state and the state update writes the engine gamepad state from it (the
// trigger values and thresholds, held counters, sticks, motion and touch tracking are the engine's, as on the
// console); rumble and the light bar are the device's calls with the engine's 0..1 values. The ScePadData,
// controller information, vibration and light bar parameter bytes, pad handles and the touch pad's resolution
// are gone. The boot-time check reads the same slot (South + d-pad up held: Cross + up).
#include "engine/input/gamepad.h"

#include <algorithm>
#include <cmath>

#include "pc_controller.h"

namespace d1::engine {
namespace {
template <class F>
F* stub(uint64_t va) { return game_function<F>(va); }
constexpr uint64_t kSysmoduleLoad = 0x012aa830, kAppContentInitialize = 0x012aadf0,
                   kDownloadDataAvailableSpaceKb = 0x012aae40, kUserGetInitialUser = 0x012aac40,
                   kUserInitialize = 0x012aac50;
constexpr int32_t kUserNotInitialized = int32_t(0x80960002u);

// The engine's buttons (kGamepadButtons order) on the PC controller.
constexpr uint32_t kButtons[kGamepadButtons] = {
    controller::kDpadUp, controller::kDpadDown, controller::kDpadLeft, controller::kDpadRight, controller::kStart,
    controller::kTouchpad | controller::kBack, controller::kLeftStick, controller::kRightStick, controller::kSouth,
    controller::kEast, controller::kWest, controller::kNorth, controller::kLeftShoulder, controller::kRightShoulder,
    controller::kTouchpad | controller::kBack};
uint8_t trigger_value(float v) { return uint8_t(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); }
int16_t axis(float v) { return int16_t(std::lround(std::clamp(v, -1.0f, 1.0f) * 32767.0f)); }
float unit(float v) { return v >= 0.0f ? std::min(v, 1.0f) : 0.0f; }  // (NaN: 0)
}  // namespace

D1_GAME_ABI void gamepad_open_enhanced() {
    GamepadModule& m = gamepad_module();
    __builtin_memset(&m, 0, sizeof m);
    // The player's user, as on the console: the engine's voice chat asks the module for it (000ad9f0).
    int32_t r = stub<D1_GAME_ABI int32_t(int32_t*)>(kUserGetInitialUser)(&m.user);
    if (r == kUserNotInitialized) {
        stub<D1_GAME_ABI int32_t(const void*)>(kUserInitialize)(nullptr);
        r = stub<D1_GAME_ABI int32_t(int32_t*)>(kUserGetInitialUser)(&m.user);
    }
    if (r != 0) m.user = 0;
    m.pad[0].opened = true;
    m.pad[0].connected = true;
    m.open = true;
}
D1_ENHANCED(000ada40, gamepad_open_enhanced);

D1_GAME_ABI void gamepad_close_enhanced() {
    GamepadModule& m = gamepad_module();
    m.open = false;
    if (m.pad[0].opened) {
        controller::rumble(0, 0.0f, 0.0f);
        m.pad[0].opened = false;
    }
}
D1_ENHANCED(000adbd0, gamepad_close_enhanced);

// (pad, the slot's PC state, ...): the poll's only call.
D1_GAME_ABI void gamepad_state_update_enhanced(uint32_t, const void* data, GamepadState* s, uint64_t, int32_t ms) {
    const controller::State& c = *static_cast<const controller::State*>(data);
    gamepad_trigger(s, 0, trigger_value(c.left_trigger), ms);
    gamepad_trigger(s, 1, trigger_value(c.right_trigger), ms);
    for (int i = 0; i < kGamepadButtons; ++i)
        gamepad_count(s->button_frames[i], s->button_ms[i], (c.buttons & kButtons[i]) != 0, ms);
    s->stick[0] = axis(c.left_x);
    s->stick[1] = axis(-c.left_y);
    s->stick[2] = axis(c.right_x);
    s->stick[3] = axis(-c.right_y);
    s->motion[1] = -c.gyro[0];
    s->motion[0] = -c.gyro[1];
    s->motion[2] = -c.gyro[2];
    GamepadContact t[2];
    const uint32_t n = std::min<uint32_t>(c.fingers, 2);
    for (uint32_t k = 0; k < n; ++k) t[k] = {c.finger[k].id, c.finger[k].x, c.finger[k].y};
    gamepad_touches(s, t, n);
}
D1_ENHANCED(000adc00, gamepad_state_update_enhanced);

D1_GAME_ABI bool gamepad_poll_enhanced(uint32_t pad, int32_t ms, GamepadState* s) {
    if (pad >= 4 || !gamepad_module().pad[pad].opened) return false;
    controller::State c;
    if (!controller::read(int(pad), c)) return false;
    gamepad_state_update_enhanced(pad, &c, s, 0, ms);
    return true;
}
D1_ENHANCED(000ae0c0, gamepad_poll_enhanced);

D1_GAME_ABI void gamepad_vibration_enhanced(bool stop, int32_t count, uint64_t, const GamepadMotors* motors) {
    const GamepadModule& m = gamepad_module();
    for (int32_t i = 0; i < std::min(count, 4); ++i) {
        if (!m.pad[i].opened) continue;
        if (stop) controller::rumble(i, 0.0f, 0.0f);
        else controller::rumble(i, unit(motors[i].large), unit(motors[i].small));
    }
}
D1_ENHANCED(000ae260, gamepad_vibration_enhanced);

D1_GAME_ABI void gamepad_light_bar_enhanced(int32_t count, const float (*colour)[3]) {
    constexpr float kLeast = 14.0f / 255.0f;
    const GamepadModule& m = gamepad_module();
    for (int32_t i = 0; i < std::min(count, 4); ++i) {
        if (!m.pad[i].opened) continue;
        float r = colour[i][0], g = colour[i][1], b = colour[i][2];
        if (kLeast > r && kLeast > g && kLeast > b) {  // the engine's: too dark is brightened to the least
            float most = r - g >= 0.0f ? r : g;
            most = most - b >= 0.0f ? most : b;
            if (most > 1e-4f) {
                const float k = kLeast / most;
                r *= k, g *= k, b *= k;
            } else {
                r = g = b = kLeast;
            }
        }
        controller::light(i, unit(r), unit(g), unit(b));
    }
}
D1_ENHANCED(000ae390, gamepad_light_bar_enhanced);

D1_GAME_ABI bool boot_button_check_enhanced(bool skip_check) {
    stub<D1_GAME_ABI int32_t(uint32_t)>(kSysmoduleLoad)(0xb4);  // app content
    alignas(32) uint8_t init[0x20] = {}, boot[0x28] = {};
    stub<D1_GAME_ABI int32_t(void*, void*)>(kAppContentInitialize)(init, boot);
    controller::State c;
    bool skip = skip_check;
    if (controller::read(0, c) && (c.buttons & (controller::kSouth | controller::kDpadUp)) == (controller::kSouth | controller::kDpadUp))
        skip = true;
    game_function<D1_GAME_ABI uint64_t(bool)>(0x0008a1a0)(skip);  // temp_storage_mount
    char* download = &image_global<char>(0x01ac6240);
    game_function<D1_GAME_ABI void(char*, const char*, int64_t)>(0x00065030)(download, &image_global<const char>(0x01610046), 0x10);
    uint64_t kib;
    stub<D1_GAME_ABI int32_t(const char*, uint64_t*)>(kDownloadDataAvailableSpaceKb)(download, &kib);
    return true;
}
D1_ENHANCED(0008a040, boot_button_check_enhanced);

}  // namespace d1::engine
