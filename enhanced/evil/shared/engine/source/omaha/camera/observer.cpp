// P0131: the view's position moves every frame. The unit moves once per simulation tick, so the eye (00bd31e0, read by the
// first-person camera each frame) stands still between ticks: at 144 frames a second, walking went in 30 steps a
// second under a look that turns every frame. Here the camera's command gets the eye's place between the last two ticks
// instead, the same time the world's objects are drawn at (engine/frame/between_ticks.h, P0137). It is at most one tick
// behind the simulated eye, never ahead of it; nothing the simulation reads changes. The follow camera, which looks at the unit
// from outside, is moved by as much as the unit's eye is.
//
// The game's own position is kept, bit for bit, while every frame has a tick, on the first tick after a change of unit
// (spawn, death), and after a jump no movement explains (a teleport).
#include "omaha/camera/observer.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "engine/frame/between_ticks.h"

namespace d1::omaha {
namespace {

struct Eye {
    uint32_t tick;
    float position[3];
    float speed;  // units a second
};
struct History {
    int32_t unit = -1;
    int count = 0;     // of eye[] (0..2)
    Eye eye[2];        // the last two ticks' (the older first)
    // The last change to a command. The director hands the same one over again when its camera gave none.
    CameraCommand* command = nullptr;
    float own[3], shown[3];
} g_history;

constexpr uint32_t kLongestGap = 4;        // ticks between two frames; beyond it the eye just goes there
// A tick's move is movement up to 30 units a second (steps, crouching: the eye moves without the unit) plus twice the
// speed the engine gives for the unit; anything further is a teleport.
constexpr float kFreeSpeed = 30.0f, kSpeedMargin = 2.0f;

float length(const float* v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }

// The local player's unit when the view follows it, else -1; and its eye.
int32_t viewed_unit(int32_t slot, const CameraCommand& command, float eye[3]) {
    if (slot != 0 || !(command.flags & 1)) return -1;
    const int32_t type = camera_type(&image_global<const Director*>(kDirector)->camera);
    if (type != kCameraFirstPerson && type != kCameraFollow) return -1;
    const int32_t unit = game_function<D1_GAME_ABI int32_t(int32_t)>(0x009236d0)(slot);
    if (unit == -1) return -1;
    if (type == kCameraFirstPerson) {
        std::memcpy(eye, command.position, sizeof command.position);  // (it is the eye)
    } else {
        alignas(16) float place[4];  // (written as one vector)
        game_function<D1_GAME_ABI void(int32_t, float*)>(0x00bd31e0)(unit, place);
        std::memcpy(eye, place, 3 * sizeof(float));
    }
    return unit;
}

bool moved_there(const Eye& from, const Eye& to) {
    float step[3];
    for (int i = 0; i < 3; ++i) step[i] = to.position[i] - from.position[i];
    // (the game-time globals: +8 seconds a tick)
    const float tick = *reinterpret_cast<const float*>(image_global<const uint8_t*>(0x026bc880) + 8);
    const float speed = kFreeSpeed + kSpeedMargin * std::max(from.speed, to.speed);
    return length(step) <= speed * tick * float(to.tick - from.tick);
}

// Takes this frame's eye; false when there is none of an earlier tick to come from.
bool follow(History& h, int32_t unit, const Eye& now) {
    const uint32_t ticks = h.count ? now.tick - h.eye[h.count - 1].tick : 0;
    if (unit != h.unit || ticks > kLongestGap) h.count = 0;
    h.unit = unit;
    if (h.count == 0) {
        h.eye[0] = now, h.count = 1;
        return false;
    }
    if (ticks == 0) {
        h.eye[h.count - 1] = now;
    } else {
        if (h.count == 2) h.eye[0] = h.eye[1];
        h.eye[1] = now, h.count = 2;
    }
    if (h.count == 2 && !moved_there(h.eye[0], h.eye[1])) h.eye[0] = h.eye[1], h.count = 1;
    return h.count == 2;
}

}  // namespace

D1_GAME_ABI void observer_set_command_enhanced(int32_t slot, CameraCommand* command) {
    History& h = g_history;
    if (command == h.command && std::memcmp(command->position, h.shown, sizeof h.shown) == 0)
        std::memcpy(command->position, h.own, sizeof h.own);
    if (slot == 0) h.command = nullptr;
    observer_set_command(slot, command);
    if (slot != 0) return;

    Eye now{engine::ticks_run(), {}, length(command->velocity)};
    const int32_t unit = viewed_unit(slot, *command, now.position);
    if (unit == -1) {
        h.unit = -1, h.count = 0;
        return;
    }
    if (!follow(h, unit, now)) return;

    // (the two eyes are more than one tick apart when a frame had several)
    const float behind = engine::ticks_behind() / float(h.eye[1].tick - h.eye[0].tick);
    if (!(behind > 0.0f)) return;
    std::memcpy(h.own, command->position, sizeof h.own);
    for (int i = 0; i < 3; ++i) command->position[i] -= (h.eye[1].position[i] - h.eye[0].position[i]) * behind;
    std::memcpy(h.shown, command->position, sizeof h.shown);
    h.command = command;
}
D1_ENHANCED(008ef110, observer_set_command_enhanced);

}  // namespace d1::omaha
