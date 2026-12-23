// The camera of a player who waits to respawn (c_respawning_camera, the class name from RTTI): behind a living
// team mate's own view, or around a unit. Field names made up; fields not yet understood are padding.
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"
#include "omaha/camera/dead_camera.h"

namespace d1::omaha {

struct RespawningCamera {
    void* const* functions;        // virtual: +0x18 the unit it watches (-1: none)
    uint8_t unknown_08[0x50];
    float offset[3];               // +0x58 from the unit's own view
    int32_t target;                // +0x64 the unit whose view it was last frame
    uint8_t unknown_68[4];
    uint8_t restart;               // +0x6c take the offset over at once
    uint8_t unknown_6d[3];
    int32_t seat;                  // +0x70
    float angles[2];               // +0x74 yaw and pitch
    float distance;                // +0x7c
    float turn[2];                 // +0x80 added to the angles each frame, and doubled (0 in practice)
};
static_assert(offsetof(RespawningCamera, offset) == 0x58 && offsetof(RespawningCamera, restart) == 0x6c);
static_assert(offsetof(RespawningCamera, angles) == 0x74 && offsetof(RespawningCamera, turn) == 0x80);

// How far a frame takes the camera: the share of the way (as the console's 1) its angles go to the unit's, and the
// seconds its offset may move for.
struct RespawningCameraStep {
    float turn;
    float follow_seconds;
};
void respawning_camera_step(float seconds, RespawningCamera* camera, int32_t view, CameraResult* result,
                            const RespawningCameraStep* step);
// 008f7730: the camera's update, once a frame.
D1_GAME_ABI void respawning_camera_update(float seconds, RespawningCamera* camera, int32_t view, CameraResult* result);

}  // namespace d1::omaha
