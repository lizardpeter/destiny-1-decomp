// 00319f90. Proposed names and path. tests/replay/verify_bone_remap.py.
#include "omaha/animation/bone_remap.h"
#include "bone_math.h"

namespace d1::omaha {

__attribute__((target("avx"))) D1_GAME_ABI bool remap_bones(
        const MappedPose* pose, const BoneRange* range, uint32_t, Transform* out) {
    if (!range->count) return true;
    const BoneMap map(*pose);
    for (int j = 0; j < range->count; ++j) {
        const int i = range->first + j;
        const int slot = map.slots[i];
        if (slot == -1) {
            out[j] = map.poses[0];
        } else if (const int source = map.sources[slot]; source == i) {
            out[j] = map.poses[slot];
        } else {
            const Transform* bind = BoneMap::reference(pose->skeleton);
            const Pose relative = compose<true, true>(load(bind[source]), inverse(load(bind[i])));
            const Pose result = compose<true>(load(map.poses[slot]), relative);
            std::memcpy(out + j, &result, sizeof result);
        }
    }
    return true;
}
D1_FAITHFUL(00319f90, remap_bones);

}  // namespace d1::omaha
