// 003197a0. Rooted counterpart to the local mapped pose at 00319f90.
#pragma once
#include "omaha/animation/bone_remap.h"

namespace d1::omaha {

struct WorldPose {
    MappedPose map;
    uint8_t unknown_68[0x18];
    Transform root;
};
static_assert(offsetof(WorldPose, root) == 0x80);

inline const Transform& bone_root(const WorldPose& pose, uint32_t which) {
    if (!(which & 8)) return pose.root;
    const uint8_t* base = image_global<const uint8_t*>(0x02692228);
    const uint32_t stride = image_global<uint32_t>(0x02692230);
    const uint32_t offset = (pose.map.object & 0x1fff) * stride;
    return *reinterpret_cast<const Transform*>(base + offset + 0xd0);
}

D1_GAME_ABI bool world_bones(const WorldPose* pose, const BoneRange* range, uint32_t which, Transform* out);

}  // namespace d1::omaha
