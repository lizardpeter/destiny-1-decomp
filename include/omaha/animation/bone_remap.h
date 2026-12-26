// 00319f90. Proposed names. The two signed maps connect a full skeleton
// to a smaller set of transforms, with the first transform as default.
#pragma once
#include "omaha/animation/bone_chain.h"

namespace d1::omaha {

struct MappedPose {
    SkeletonRef skeleton;
    uint8_t unknown_10[0x1c];
    int32_t object;
    uint8_t unknown_30[0x10];
    int64_t slots_at;
    uint8_t unknown_48[8];
    int64_t sources_at;
    uint8_t unknown_58[8];
    int64_t poses_at;
};
static_assert(offsetof(MappedPose, object) == 0x2c);
static_assert(offsetof(MappedPose, slots_at) == 0x40 && offsetof(MappedPose, sources_at) == 0x50);
static_assert(offsetof(MappedPose, poses_at) == 0x60);

struct BoneMap {
    const int32_t* slots;
    const int32_t* sources;
    const Transform* poses;

    template<class T>
    static const T* entries(const int64_t& offset) {
        return reinterpret_cast<const T*>(uintptr_t(&offset) + offset + 0x10);
    }
    explicit BoneMap(const MappedPose& m)
        : slots(entries<int32_t>(m.slots_at)), sources(entries<int32_t>(m.sources_at)),
          poses(entries<Transform>(m.poses_at)) {}
    static const Transform* reference(const SkeletonRef& ref) {
        const auto* skeleton = reinterpret_cast<const Skeleton*>(tag_data(ref.tag) + ref.offset);
        return entries<Transform>(skeleton->reference_at);
    }
};

// Unlike fill_bone_chain, out points to the first requested bone.
D1_GAME_ABI bool remap_bones(const MappedPose* pose, const BoneRange* range, uint32_t which, Transform* out);

}  // namespace d1::omaha
