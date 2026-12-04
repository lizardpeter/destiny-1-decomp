// Camera impulses (weapon camera kick): the eight active impulses of the local player, sampled each tick by
// camera_impulse_sample (00900ad0). Names made up (records/names.tsv); fields not yet understood are padding.
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::omaha {

struct CameraImpulse {
    int32_t definition;       // +0x00 tag handle of the impulse definition (-1: slot free)
    uint8_t unknown_04[8];
    float direction[2];       // +0x0c yaw and pitch weights
    float amplitude;          // +0x14
    float duration_scale;     // +0x18 times the definition's duration
    uint8_t unknown_1c[0x2c];
    float scale;              // +0x48
    uint8_t secondary;        // +0x4c added to the kick output (not only to the total)
    uint8_t unknown_4d[4];
    uint8_t looping;          // +0x51 the time wraps at the duration
    uint8_t unknown_52[2];
};
static_assert(sizeof(CameraImpulse) == 0x54);
static_assert(offsetof(CameraImpulse, direction) == 0x0c);
static_assert(offsetof(CameraImpulse, scale) == 0x48);
static_assert(offsetof(CameraImpulse, looping) == 0x51);

struct CameraImpulses {
    CameraImpulse slots[8];
    float elapsed[8];  // +0x2a0 seconds since each impulse started
};
static_assert(offsetof(CameraImpulses, elapsed) == 0x2a0);

// The impulses (pointer at 0273da50).
constexpr uint64_t kCameraImpulsesPointer = 0x0273da50;

// An impulse definition (tag data): +0x08 duration in seconds, +0x18 the curve sampled over it.
constexpr int kImpulseDefinitionDuration = 0x08;
constexpr int kImpulseDefinitionCurve = 0x18;

// Tag data for a tag handle, through the tag table (*01a238a0: 0x40-byte pools, +0x10 base, +0x30 stride,
// +0x34 header mask), as the engine resolves it inline.
inline const uint8_t* tag_data(int32_t handle) {
    const int32_t hi = handle >> 13;
    const uint32_t pool = uint32_t(hi) & ((uint32_t(hi) >> 18) | 0x3ffu);
    const uint8_t* table = *image_global<const uint8_t**>(0x01a238a0);
    const uint8_t* rec = table + uint64_t(pool) * 0x40;
    const uint8_t* base = *reinterpret_cast<const uint8_t* const*>(rec + 0x10);
    const uint64_t mask = uint64_t(int64_t(*reinterpret_cast<const int32_t*>(rec + 0x34)));
    const uint32_t off = uint32_t(handle & 0x1fff) * *reinterpret_cast<const uint32_t*>(rec + 0x30);
    const uint64_t header = *reinterpret_cast<const uint64_t*>(base + off + 8);
    return base + off - (mask & header);
}

// The sums of the active impulses for one tick (shared by the faithful 00900ad0 and its enhanced override).
void camera_impulse_accumulate(float factor, float a[2], float b[2], bool& active);
// 00900ad0: this tick's camera kick for a player slot.
D1_GAME_ABI bool camera_impulse_sample(float tick, int32_t slot, float* total, float* kick, float* third);

}  // namespace d1::omaha
