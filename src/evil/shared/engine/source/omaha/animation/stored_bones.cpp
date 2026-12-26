// Contiguous component poses. See tests/replay/verify_stored_bones.py.
#include "omaha/animation/stored_bones.h"
#include "bone_math.h"

namespace d1::omaha {

__attribute__((target("avx"))) void apply_stored_root(
        const Transform& root, const Transform* input, Transform* out, int count) {
    const Pose origin = load(root);
    for (int i = 0; i < count; ++i) {
        const Pose result = compose<false>(origin, load(input[i]));
        std::memcpy(out + i, &result, sizeof result);
    }
}

D1_GAME_ABI bool stored_bones(const StoredPose* pose, const BoneRange* range, uint32_t which, Transform* out) {
    return place_stored<apply_stored_root>(pose, *range, uint8_t(which), out);
}
D1_FAITHFUL(0031d290, stored_bones);

D1_GAME_ABI bool linked_bones(const StoredPose* pose, const BoneRange* range, uint32_t which, Transform* out) {
    return place_linked<apply_stored_root>(pose, *range, uint8_t(which), out);
}
D1_FAITHFUL(0031cb10, linked_bones);

// 0031dad0. The local provider uses 0031df30 to obtain an attachment
// transform and copies unadjusted ranges directly.
D1_GAME_ABI bool linked_local_bones(
        const StoredPose* pose, const BoneRange* range, uint32_t which, Transform* out) {
    return place_linked<apply_stored_root, true>(pose, *range, uint8_t(which), out);
}
D1_FAITHFUL(0031dad0, linked_local_bones);

// 0031d520 and 0031d9a0 snapshot alternating stored and skeleton ranges.
// Only the low two flag bits are set by those loops. The callees consume
// the list, first bone and count, so unknown flag bits are left clear.
void fill_stored_pose(const StoredPose* pose, uint32_t which, Transform* out,
                      decltype(stored_bones)* provide, decltype(fill_bone_chain)* chain) {
    const int32_t total = int32_t(uint32_t(pose->count) + uint32_t(pose->other_count));
    const auto* stored = BoneMap::entries<StoredRange>(pose->ranges_at);
    const auto* other = BoneMap::entries<BoneRange>(pose->other_ranges_at);
    for (int start = 0; start < total;) {
        BoneRange ranges[5];
        const int n = total - start > 5 ? 5 : total - start;
        for (int j = 0; j < n; ++j) {
            const auto list = uint8_t(start + j);
            const int index = list >> 1;
            if (list & 1)
                ranges[j] = {list, other[index].first, other[index].count, 0};
            else
                ranges[j] = {list, uint8_t(stored[index].first), uint8_t(stored[index].count), 3};
        }
        for (int j = 0; j < n; ++j) {
            const BoneRange& r = ranges[j];
            if (!provide(pose, &r, uint8_t(which), out + r.first))
                chain(&pose->skeleton, &r, out);
        }
        start += n;
    }
}

D1_GAME_ABI void stored_world_job(const StoredPose* pose, uint32_t which, Transform* out) {
    fill_stored_pose(pose, which, out, game_function<decltype(linked_bones)>(0x0031cb10),
                     game_function<decltype(fill_bone_chain)>(0x0031d650));
}
D1_FAITHFUL(0031d520, stored_world_job);

D1_GAME_ABI void stored_local_job(const StoredPose* pose, uint32_t which, Transform* out) {
    fill_stored_pose(pose, which, out, game_function<decltype(linked_local_bones)>(0x0031dad0),
                     game_function<decltype(fill_bone_chain)>(0x0031d650));
}
D1_FAITHFUL(0031d9a0, stored_local_job);
}  // namespace d1::omaha
