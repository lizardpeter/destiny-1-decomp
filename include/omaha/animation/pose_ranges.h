// Complete mapped poses at 0031a410 and 0031aca0. Names are proposals.
#pragma once

#include "omaha/animation/world_bones.h"

namespace d1::omaha {

struct WorldBones {
    Transform bones[108];
    int32_t count;
};
static_assert(offsetof(WorldBones, count) == 0xd80);

// Both callbacks snapshot the range descriptors before writing bones.
// The original has five four-byte slots between rbp-0x44 and the guard.
// Copy in blocks so a longer list cannot overrun that local array.
template<bool Merge, class Visit>
inline void visit_ranges(const WorldPose& pose, Visit visit) {
    const BoneRange* ranges = BoneMap::entries<BoneRange>(pose.ranges_at);
    for (int remaining = pose.range_count; remaining > 0;) {
        BoneRange block[5];
        const int n = remaining > 5 ? 5 : remaining;
        for (int i = 0; i < n; ++i) block[i] = ranges[i];
        for (int i = 0; i < n; ++i) {
            BoneRange r = block[i];
            if (!r.count) continue;
            if constexpr (Merge) {
                while (i + 1 < n && r.first + r.count == block[i + 1].first &&
                       r.count + block[i + 1].count <= 255) {
                    r.count += block[++i].count;
                }
            }
            visit(r);
        }
        remaining -= n;
        ranges += n;
    }
}

inline int32_t skeleton_count(const WorldPose& pose) {
    const auto& ref = pose.map.skeleton;
    return reinterpret_cast<const Skeleton*>(tag_data(ref.tag) + ref.offset)->bone_count;
}

D1_GAME_ABI void map_world_pose(const WorldPose*, uint32_t, WorldBones*);
D1_GAME_ABI void map_local_pose(const WorldPose*, uint32_t, Transform*, void*);

}  // namespace d1::omaha
