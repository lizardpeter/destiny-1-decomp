// The camera of a dead player (c_dead_camera, the class name from RTTI): it follows the body and turns to what
// killed the player. Field names made up; fields not yet understood are padding.
#pragma once
#include <immintrin.h>

#include <cstddef>
#include <cstdint>

#include "d1/image.h"
#include "engine/tag/tag_handle.h"

namespace d1::omaha {

// An object reference that notices when its object is gone: 00071f60 gives the object or -1, 00072050 makes one.
struct ObjectReference {
    int32_t identifier;
    int32_t object;
};

struct DeadCamera {
    void* const* functions;        // virtual: +0x18 the player's unit, +0x20 the body (object handles, -1: none)
    uint8_t unknown_08[0xc];
    int32_t view;                  // +0x14 index of the view whose camera it follows on from (008f2610)
    uint8_t unknown_18[0x48];
    __m128 position;               // +0x60 what the camera circles
    uint8_t has_position;          // +0x70
    uint8_t unknown_71[0xf];
    __m128 target;                 // +0x80 what it looks at
    uint8_t has_target;            // +0x90
    uint8_t unknown_91[0xf];
    float angles[2];               // +0xa0 yaw and pitch of the look
    uint32_t distance;             // +0xa8 (copied as bits)
    float unknown_ac;
    float seconds;                 // +0xb0 since the camera began
    uint8_t unknown_b4[4];
    ObjectReference killer;        // +0xb8
    uint8_t fixed;                 // +0xc0 no body to follow: stays where the view was
};
static_assert(offsetof(DeadCamera, view) == 0x14);
static_assert(offsetof(DeadCamera, position) == 0x60);
static_assert(offsetof(DeadCamera, has_position) == 0x70);
static_assert(offsetof(DeadCamera, target) == 0x80);
static_assert(offsetof(DeadCamera, has_target) == 0x90);
static_assert(offsetof(DeadCamera, angles) == 0xa0);
static_assert(offsetof(DeadCamera, seconds) == 0xb0);
static_assert(offsetof(DeadCamera, killer) == 0xb8);
static_assert(offsetof(DeadCamera, fixed) == 0xc0);

// What a camera asks of the view for a frame, as far as this camera writes it.
struct CameraResult {
    uint8_t flags;                 // +0x000
    uint8_t unknown_001[3];
    float position[3];             // +0x004
    float offset[3];               // +0x010
    uint8_t unknown_01c[0x10];
    uint32_t distance;             // +0x02c
    float unknown_030;
    uint8_t unknown_034[8];
    float forward[3];              // +0x03c
    float up[3];                   // +0x048
    float unknown_054[3];
    uint8_t unknown_060[0x50];
    float blend_seconds;           // +0x0b0
    ObjectReference body;          // +0x0b4
    uint8_t unknown_0bc[8];
    uint32_t unknown_0c4;
    uint8_t unknown_0c8[0x54];
    uint8_t unknown_11c[0x9d];     // (blend kinds and an effect's values: written by offset below)
};
static_assert(offsetof(CameraResult, distance) == 0x2c);
static_assert(offsetof(CameraResult, forward) == 0x3c);
static_assert(offsetof(CameraResult, blend_seconds) == 0xb0);
static_assert(offsetof(CameraResult, body) == 0xb4);
static_assert(offsetof(CameraResult, unknown_0c4) == 0xc4);
static_assert(offsetof(CameraResult, unknown_11c) == 0x11c);

// The camera settings tag (00526f80), as far as this camera reads it.
struct CameraSettings {
    uint8_t unknown_00[0x40];
    float dead_blend_seconds;      // +0x40
    uint8_t unknown_44[4];
    uint32_t dead_distance;        // +0x48
    uint8_t unknown_4c[4];
    float dead_height;             // +0x50 above the body's own point
    float dead_pitch_least;        // +0x54 (its negative)
    uint8_t unknown_58[0x14];
    uint32_t dead_effect[6];       // +0x6c
};
static_assert(offsetof(CameraSettings, dead_blend_seconds) == 0x40);
static_assert(offsetof(CameraSettings, dead_height) == 0x50);
static_assert(offsetof(CameraSettings, dead_effect) == 0x6c);

// The camera's update with the share of the way it moves its position and target to the body's and the killer's.
void dead_camera_follow(float seconds, DeadCamera* camera, CameraResult* result, float share);
// 008e1330: the camera's update, once a frame. (The third argument is not used.)
D1_GAME_ABI void dead_camera_update(float seconds, DeadCamera* camera, void* unused, CameraResult* result);

}  // namespace d1::omaha
