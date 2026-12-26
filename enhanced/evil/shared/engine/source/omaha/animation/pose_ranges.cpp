// P0189. Adjacent ranges share the map, reference skeleton and root.
// Merge them before the AVX2 pass so odd ends can pair across boundaries.
#include "omaha/animation/pose_ranges.h"

namespace d1::omaha {
extern decltype(world_bones) world_bones_enhanced;
extern decltype(remap_bones) remap_bones_enhanced;

D1_GAME_ABI void map_world_pose_enhanced(const WorldPose* pose, uint32_t which, WorldBones* out) {
    out->count = skeleton_count(*pose);
    visit_ranges<true>(*pose, [&](const BoneRange& range) {
        world_bones_enhanced(pose, &range, which, out->bones + range.first);
    });
}
D1_ENHANCED(0031a410, map_world_pose_enhanced);

D1_GAME_ABI void map_local_pose_enhanced(const WorldPose* pose, uint32_t which, Transform* out, void* extra) {
    game_function<D1_GAME_ABI void(void*)>(0x001d3770)(extra);
    visit_ranges<true>(*pose, [&](const BoneRange& range) {
        remap_bones_enhanced(&pose->map, &range, which, out + range.first);
    });
}
D1_ENHANCED(0031aca0, map_local_pose_enhanced);
}  // namespace d1::omaha
