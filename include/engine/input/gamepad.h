// The engine's gamepad module (000ada40 open, 000adbd0 close, 000ae0c0 poll, 000adc00 state update, 000ae260
// vibration, 000ae390 light bar) and the boot-time button check (0008a040). The module keeps one record per pad
// slot (four; only slot 0 is ever opened) at 0x01ad4ed8, and the input update (000acf80) gives each slot an
// engine gamepad state (0xC0) every frame: trigger values with a press threshold, how long each button and
// trigger has been held (frames and ms), the sticks as signed 16-bit (up positive), the motion sensor and two
// tracked touches.
// On the console a slot is a libScePad handle: the state is converted from a ScePadData read each frame and
// rumble and light go out as ScePadVibrationParam / ScePadLightBarParam bytes. On the PC (P0081) slot 0 is the
// player's controller on the PC controller device (native/src/pc_controller.h): the state is written from its
// PC state, rumble and light are its calls.
// Names, layouts and the file path are made up (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine {

// One pad slot (0x18).
struct GamepadRecord {
    int32_t handle;            // +0x00 the console's pad handle
    uint32_t connected_count;  // +0x04 the controller information last read for this connection count
    float touch_width;         // +0x08 the touch pad's resolution (console), to normalize touches
    float touch_height;        // +0x0c
    bool opened;               // +0x10
    bool connected;            // +0x11 (written, never read)
    uint8_t unknown_12[3];
    bool remote_play;          // +0x15 connected through remote play (connection type 1), read by 000ae550
    uint8_t unknown_16[2];
};
static_assert(sizeof(GamepadRecord) == 0x18);
struct GamepadModule {
    bool open;                 // +0x00
    uint8_t unknown_01[3];
    GamepadRecord pad[4];      // +0x04
    int32_t user;              // +0x64 the initial user (the pad's owner), read by the voice chat (000ad9f0)
};
static_assert(offsetof(GamepadModule, pad) == 4 && offsetof(GamepadModule, user) == 0x64 && sizeof(GamepadModule) == 0x68);
constexpr uint64_t kGamepadModule = 0x01ad4ed8;
inline GamepadModule& gamepad_module() { return image_global<GamepadModule>(kGamepadModule); }

// A tracked touch (0x30): where it started and where it is, as fractions of the touch pad (x, y, 0, 1).
struct GamepadTouch {
    alignas(16) float start[4];
    alignas(16) float position[4];
    uint8_t id;
    uint8_t frames;  // frames held (0: free)
    uint8_t unknown_22[14];
};
static_assert(sizeof(GamepadTouch) == 0x30);
// The engine gamepad state (0xC0).
struct alignas(16) GamepadState {
    uint8_t trigger[2];            // +0x00 L2, R2 (0..255)
    uint8_t trigger_threshold[2];  // +0x02 pressed above this; follows the value (0x20 below while held, 0x40 above while not)
    uint8_t trigger_frames[2];     // +0x04 frames held (saturating)
    uint8_t button_frames[15];     // +0x06 frames held, per engine button (kGamepadButtons)
    uint8_t unknown_15[5];
    uint16_t trigger_ms[2];        // +0x1a ms held (saturating)
    uint16_t button_ms[15];        // +0x1e
    uint8_t unknown_3c[8];
    int16_t stick[4];              // +0x44 left x, left y (up +), right x, right y (up +)
    uint8_t unknown_4c[4];
    GamepadTouch touch[2];         // +0x50
    float motion[3];               // +0xb0 the angular velocity, negated: y, x, z
    uint8_t unknown_bc[4];
};
static_assert(offsetof(GamepadState, trigger_ms) == 0x1a && offsetof(GamepadState, button_ms) == 0x1e);
static_assert(offsetof(GamepadState, stick) == 0x44 && offsetof(GamepadState, touch) == 0x50);
static_assert(offsetof(GamepadState, motion) == 0xb0 && sizeof(GamepadState) == 0xc0);

// The engine's buttons, in state order: d-pad up, down, left, right, Options, touch pad, L3, R3, Cross,
// Circle, Square, Triangle, L1, R1, touch pad again. On the console the table at 015b5ab0 gives each its
// ScePadData button bit.
constexpr int kGamepadButtons = 15;

// The engine's held counters, the same on both sides. A button held this frame: its frames go up (to 255) and
// its ms by the frame's ms (to 0xffff; a sum below zero is kept as it is); released: both 0.
inline void gamepad_count(uint8_t& frames, uint16_t& ms, bool held, int32_t dt) {
    if (!held) {
        frames = 0, ms = 0;
        return;
    }
    const int32_t f = int32_t(frames) + 1;
    frames = f > 0xff ? 0xff : uint8_t(f);
    const int32_t t = int32_t(ms) + dt;
    ms = uint16_t(t < 0 ? t : t > 0xffff ? 0xffff : t);
}
// A trigger: pressed above its threshold, which follows the value.
inline void gamepad_trigger(GamepadState* s, int k, uint8_t value, int32_t dt) {
    s->trigger[k] = value;
    uint8_t& threshold = s->trigger_threshold[k];
    if (value > threshold) {
        gamepad_count(s->trigger_frames[k], s->trigger_ms[k], true, dt);
        const uint8_t t = value >= 0x20 ? uint8_t(value - 0x20) : 0;
        if (t > threshold) threshold = t;
    } else {
        s->trigger_frames[k] = 0, s->trigger_ms[k] = 0;
        const uint8_t t = value <= 0xbf ? uint8_t(value + 0x40) : 0xff;
        if (t < threshold) threshold = t;
    }
}
// The touches this frame (up to two: id and position as fractions), tracked in the two slots: a slot whose
// id is touching again counts another frame and moves; else it is freed. Then a new touch takes the last free
// slot, starting where it is (both slots tracked: nothing new is looked at).
struct GamepadContact {
    uint8_t id;
    float x, y;
};
inline void gamepad_touches(GamepadState* s, const GamepadContact* c, uint32_t n) {
    const auto place = [](float* v, float x, float y) { v[0] = x, v[1] = y, v[2] = 0.0f, v[3] = 1.0f; };
    bool both = true;
    for (GamepadTouch& t : s->touch) {
        uint32_t k = 0;
        while (k < n && c[k].id != t.id) ++k;
        if (k < n) {
            ++t.frames;
            place(t.position, c[k].x, c[k].y);
        } else {
            t.frames = 0;
            both = false;
        }
    }
    if (both) return;
    for (uint32_t k = 0; k < n; ++k) {
        int free = -1;
        bool tracked = false;
        for (int j = 0; j < 2; ++j) {
            GamepadTouch& t = s->touch[j];
            if (t.frames == 0) free = j;
            else if (t.id == c[k].id) { tracked = true; break; }
        }
        if (tracked || free < 0) continue;
        GamepadTouch& t = s->touch[free];
        t.id = c[k].id;
        t.frames = 1;
        place(t.start, c[k].x, c[k].y);
        place(t.position, c[k].x, c[k].y);
    }
}

D1_GAME_ABI void gamepad_open();
D1_GAME_ABI void gamepad_close();
// (pad, the console's ScePadData, its state, -, the frame's ms)
D1_GAME_ABI void gamepad_state_update(uint32_t pad, const void* data, GamepadState* s, uint64_t, int32_t ms);
// true when the pad is connected (its state updated)
D1_GAME_ABI bool gamepad_poll(uint32_t pad, int32_t ms, GamepadState* s);
// Rumble for count slots: off (stop), or each slot's motors (large, small; 0..1, a stride of 16 bytes).
struct GamepadMotors {
    float large, small;
    uint8_t unknown_08[8];
};
D1_GAME_ABI void gamepad_vibration(bool stop, int32_t count, uint64_t, const GamepadMotors* motors);
// The light bar's colour for count slots (r, g, b; 0..1); never darker than 14/255 on its brightest channel.
D1_GAME_ABI void gamepad_light_bar(int32_t count, const float (*colour)[3]);
// Startup: Cross + d-pad up held skips the temporary storage's check (else skip_check); mounts it and names
// /download0. True.
D1_GAME_ABI bool boot_button_check(bool skip_check);

}  // namespace d1::engine
