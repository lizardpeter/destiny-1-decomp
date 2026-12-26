// 003197a0. Rooted counterpart to the local mapped pose at 00319f90.
#pragma once
#include "omaha/animation/bone_remap.h"

namespace d1::omaha {

struct WorldPose {
    MappedPose map;
    uint8_t unknown_68[8];
    int64_t ranges_at;
    int32_t range_count;
    uint32_t unknown_7c;
    Transform root;
};
static_assert(offsetof(WorldPose, ranges_at) == 0x70 && offsetof(WorldPose, range_count) == 0x78);
static_assert(offsetof(WorldPose, root) == 0x80);

inline const Transform& object_bone_root(int32_t object) {
    const uint8_t* base = image_global<const uint8_t*>(0x02692228);
    const uint32_t stride = image_global<uint32_t>(0x02692230);
    const uint32_t offset = (object & 0x1fff) * stride;
    return *reinterpret_cast<const Transform*>(base + offset + 0xd0);
}

inline const Transform& bone_root(const WorldPose& pose, uint32_t which) {
    return (which & 8) ? object_bone_root(pose.map.object) : pose.root;
}

D1_GAME_ABI bool world_bones(const WorldPose* pose, const BoneRange* range, uint32_t which, Transform* out);

}  // namespace d1::omaha
