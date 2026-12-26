// 003197a0. Proposed names and path. tests/replay/verify_world_bones.py.
#include "omaha/animation/world_bones.h"
#include "bone_math.h"

namespace d1::omaha {

__attribute__((target("avx"))) D1_GAME_ABI bool world_bones(
        const WorldPose* pose, const BoneRange* range, uint32_t which, Transform* out) {
    if (!range->count) return true;
    const BoneMap map(pose->map);
    const Pose root = load(bone_root(*pose, which));
    for (int j = 0; j < range->count; ++j) {
        const int i = range->first + j;
        const int slot = map.slots[i];
        const Pose local = load(map.poses[slot == -1 ? 0 : slot]);
        Pose result;
        if (slot == -1 || map.sources[slot] == i) {
            result = compose<false>(root, local);
        } else {
            const Transform* bind = BoneMap::reference(pose->map.skeleton);
            const Pose relative = compose<true, true>(load(bind[map.sources[slot]]), inverse(load(bind[i])));
            const Pose world = compose<true>(root, local);
            result = compose<true, true, true>(world, relative);
        }
        std::memcpy(out + j, &result, sizeof result);
    }
    return true;
}
D1_FAITHFUL(003197a0, world_bones);

}  // namespace d1::omaha
