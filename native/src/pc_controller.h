#pragma once
// The PC controller device (native_controller.cpp): the player's game controller in PC terms, under the
// engine's gamepad module (P0081, enhanced/.../engine/input/gamepad.cpp). Slot 0 is the player's and is
// always there: a game controller on the window (SDL's game-controller mapping) feeds it when one is plugged
// in, the test scripts (D1_AUTOPRESS, D1_STATE_PRESS) add their presses, and with neither it reads as a
// controller at rest (keyboard and mouse play: the engine's pad never disconnects under it). Other slots have
// no player. The keyboard and mouse never become controller input: they reach the engine's abstract buttons
// through the bindings (pc_frontend.h bound_input).
#include <cstdint>

namespace d1::controller {

// Buttons by position (SDL's names): South is the bottom face button (Cross, A), East the right (Circle, B),
// West the left (Square, X), North the top (Triangle, Y).
enum Button : uint32_t {
    kSouth = 1u << 0, kEast = 1u << 1, kWest = 1u << 2, kNorth = 1u << 3,
    kLeftShoulder = 1u << 4, kRightShoulder = 1u << 5, kLeftStick = 1u << 6, kRightStick = 1u << 7,
    kStart = 1u << 8, kBack = 1u << 9, kTouchpad = 1u << 10,
    kDpadUp = 1u << 11, kDpadDown = 1u << 12, kDpadLeft = 1u << 13, kDpadRight = 1u << 14,
};
// A finger on the controller's touch pad: an id kept while it stays down (new for each touch), where it is as
// a fraction of the pad from its top left.
struct Finger {
    uint8_t id;
    float x, y;
};
struct State {
    uint32_t buttons;                 // Button bits held
    float left_x, left_y;             // -1..1, +x right, +y down
    float right_x, right_y;
    float left_trigger, right_trigger;  // 0..1
    float gyro[3];                    // rad/s about the controller's x (pitch), y (yaw), z (roll)
    uint32_t fingers;                 // 0..2
    Finger finger[2];
};

constexpr int kSlots = 4;
// The slot's controller this moment: false when the slot has no player (slots other than 0).
bool read(int slot, State& out);
// Rumble: the large (low-frequency) and small (high-frequency) motors, 0..1, until changed.
void rumble(int slot, float large, float small);
// The controller's light, 0..1 per channel (controllers without one ignore it).
void light(int slot, float r, float g, float b);

}  // namespace d1::controller
