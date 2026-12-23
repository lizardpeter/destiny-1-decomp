// The observer: the last step between the cameras and the view. Once per frame, in the camera stage (0074d110 ->
// 004cca40 -> 008e3290), the director (008ed0f0 -> 008e3e60) lets its camera fill a command and hands it over with
// observer_set_command (008ef110). observer_update (008efab0) then blends towards the command, and leaves the
// position and axes the frame is drawn from at +0x46c. The first-person weapon is placed on those afterwards, in the
// same stage (006ea050 -> 005b81f0), so it goes wherever the view goes.
// On the PC (P0131) the command's position is moved between the last two ticks.
// Names and the file path are made up (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::omaha {

// What a camera asks for (0x1f0).
struct CameraCommand {
    uint32_t flags;             // +0x00 bit 0: valid; bit 3: start over (no velocities)
    float position[3];          // +0x04
    uint8_t unknown_10[0x2c];
    float forward[3];           // +0x3c
    float up[3];                // +0x48
    float velocity[3];          // +0x54 the unit's, in units a second (008f2730 blends with it over seconds)
    uint8_t unknown_60[0x50];
    float blend;                // +0xb0 seconds to blend over
    uint8_t unknown_b4[0x74];
    float blend_part[9];        // +0x128 the same for each part (position, offset, ..., axes)
    uint8_t unknown_14c[0xa4];
};
static_assert(offsetof(CameraCommand, forward) == 0x3c && offsetof(CameraCommand, velocity) == 0x54);
static_assert(offsetof(CameraCommand, blend) == 0xb0 && offsetof(CameraCommand, blend_part) == 0x128);
static_assert(sizeof(CameraCommand) == 0x1f0);

// One local player's observer (stride 0xa58, the first at +8 of the globals).
struct Observer {
    CameraCommand* command;     // +0x000 the director's (it keeps the command, not the observer)
    uint8_t unknown_008[0x414];
    uint8_t updated;            // +0x41c this command has been used
    uint8_t started;            // +0x41d there has been a command
    uint8_t unknown_41e[0x63a];
};
static_assert(offsetof(Observer, updated) == 0x41c && offsetof(Observer, started) == 0x41d);
static_assert(sizeof(Observer) == 0xa58);
struct ObserverGlobals {
    uint8_t unknown_00[8];
    Observer observer[1];       // (the game has one local player)
};
static_assert(offsetof(ObserverGlobals, observer) == 8);
constexpr uint64_t kObserverGlobals = 0x0273c3e0;

// A camera, inline in its director; the first virtual function gives its type (director_set_camera, 008e4ee0).
struct Camera {
    void* const* vtable;
};
enum CameraType : int32_t {
    kCameraFollow = 0,
    kCameraFirstPerson = 4,     // 008e6980
};
inline int32_t camera_type(const Camera* camera) {
    return reinterpret_cast<D1_GAME_ABI int32_t (*)(const Camera*)>(camera->vtable[0])(camera);
}
struct Director {               // (one per local player, stride 0x3d0: 008e2fd0)
    const void* vtable;
    uint8_t unknown_08[8];
    Camera camera;              // +0x10
};
static_assert(offsetof(Director, camera) == 0x10);
constexpr uint64_t kDirector = 0x0273c150;

D1_GAME_ABI void observer_set_command(int32_t slot, CameraCommand* command);

}  // namespace d1::omaha
