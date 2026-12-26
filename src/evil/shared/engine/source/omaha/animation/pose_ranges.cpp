// Complete mapped poses. See tests/replay/verify_pose_ranges.py.
#include "omaha/animation/pose_ranges.h"

namespace d1::omaha {
D1_GAME_ABI void map_world_pose(const WorldPose* pose, uint32_t which, WorldBones* out) {
    out->count = skeleton_count(*pose);
    visit_ranges<false>(*pose, [&](const BoneRange& range) {
        world_bones(pose, &range, which, out->bones + range.first);
    });
}
D1_FAITHFUL(0031a410, map_world_pose);

D1_GAME_ABI void map_local_pose(const WorldPose* pose, uint32_t which, Transform* out, void* extra) {
    game_function<D1_GAME_ABI void(void*)>(0x001d3770)(extra);
    visit_ranges<false>(*pose, [&](const BoneRange& range) {
        remap_bones(&pose->map, &range, which, out + range.first);
    });
}
D1_FAITHFUL(0031aca0, map_local_pose);
}  // namespace d1::omaha
