// Contiguous animation ranges. Proposed names for 0031d290, 0031cb10 and 0031dad0.
#pragma once
#include "omaha/animation/world_bones.h"
#include <cstring>

namespace d1::omaha {

struct StoredRange {
    int64_t count;
    int64_t transforms_at;
    int32_t first;
    uint8_t unknown_14[4];
};
static_assert(sizeof(StoredRange) == 0x18 && offsetof(StoredRange, transforms_at) == 8);
static_assert(offsetof(StoredRange, first) == 0x10);

struct StoredPose {
    SkeletonRef skeleton;
    uint8_t unknown_10[0x1c];
    int32_t object;
    int64_t count;
    int64_t ranges_at;
    int64_t other_count;
    int64_t other_ranges_at;
    uint8_t unknown_50[0x48];
    SkeletonRef linked;
    uint8_t unknown_a8[8];
    uint32_t offset_a, offset_b;
    int32_t list_offset;
    uint8_t unknown_bc[4];
    Transform root;
    Transform first_person;
    uint8_t flags;
};
static_assert(offsetof(StoredPose, object) == 0x2c && offsetof(StoredPose, count) == 0x30);
static_assert(offsetof(StoredPose, ranges_at) == 0x38 && offsetof(StoredPose, linked) == 0x98);
static_assert(offsetof(StoredPose, other_count) == 0x40 && offsetof(StoredPose, other_ranges_at) == 0x48);
static_assert(offsetof(StoredPose, offset_a) == 0xb0 && offsetof(StoredPose, offset_b) == 0xb4);
static_assert(offsetof(StoredPose, list_offset) == 0xb8 && offsetof(StoredPose, root) == 0xc0);
static_assert(offsetof(StoredPose, first_person) == 0xe0 && offsetof(StoredPose, flags) == 0x100);

inline const Transform* stored_range(const StoredPose& pose, const BoneRange& range) {
    if (range.list & 1) return nullptr;
    const auto& list = BoneMap::entries<StoredRange>(pose.ranges_at)[range.list >> 1];
    const auto* base = list.transforms_at ? BoneMap::entries<Transform>(list.transforms_at) : nullptr;
    // The executable checks the address after adding a sign-extended 32-bit difference.
    const int32_t delta = static_cast<int32_t>(range.first - uint32_t(list.first));
    return reinterpret_cast<const Transform*>(uintptr_t(base) + uintptr_t(delta) * sizeof(Transform));
}

template<auto Apply>
inline bool place_stored(const StoredPose* pose, const BoneRange& range, uint8_t which, Transform* out) {
    const Transform* input = stored_range(*pose, range);
    if (!input) return false;
    if (!range.count) return true;
    const Transform& root = (which & kInFirstPerson)
        ? ((which & 2) ? *image_global<const Transform*>(0x02689940) : pose->first_person)
        : ((which & 8) ? object_bone_root(pose->object) : pose->root);
    Apply(root, input, out, range.count);
    return true;
}

inline void copy_stored(Transform* out, const Transform* input, int count) {
    if (count) std::memcpy(out, input, count * sizeof(Transform));
}

// The linked range path adds list and bone offsets modulo 256 before
// repeating the lookup. A linked root instead moves this component's bones.
template<auto Apply, bool Local = false, auto Copy = copy_stored>
inline bool place_linked(const StoredPose* pose, BoneRange range, uint8_t which, Transform* out) {
    while ((which & kInFirstPerson) && pose->linked.tag != -1 && pose->list_offset != -1) {
        const auto* linked = reinterpret_cast<const StoredPose*>(tag_data(pose->linked.tag) + pose->linked.offset);
        if (pose->flags & 2) {
            const Transform* input = stored_range(*pose, range);
            if (!input) return false;
            using LinkRoot = D1_GAME_ABI void(const StoredPose*, const StoredPose*, const uint8_t*, Transform*);
            Transform root;
            game_function<LinkRoot>(Local ? 0x0031df30 : 0x0031ce30)(pose, linked, &which, &root);
            if (range.count) Apply(root, input, out, range.count);
            return true;
        }
        range.list = uint8_t(range.list + uint32_t(pose->list_offset));
        range.first = uint8_t(range.first + pose->offset_a + pose->offset_b);
        pose = linked;
    }
    if constexpr (Local) {
        const Transform* input = stored_range(*pose, range);
        if (!input) return false;
        Copy(out, input, range.count);
        return true;
    } else {
        return place_stored<Apply>(pose, range, which, out);
    }
}

void apply_stored_root(const Transform& root, const Transform* input, Transform* out, int count);
D1_GAME_ABI bool stored_bones(const StoredPose*, const BoneRange*, uint32_t, Transform*);
D1_GAME_ABI bool linked_bones(const StoredPose*, const BoneRange*, uint32_t, Transform*);
D1_GAME_ABI bool linked_local_bones(const StoredPose*, const BoneRange*, uint32_t, Transform*);

void fill_stored_pose(const StoredPose* pose, uint32_t which, Transform* out,
                      decltype(stored_bones)* provide, decltype(fill_bone_chain)* chain);
D1_GAME_ABI void stored_world_job(const StoredPose*, uint32_t, Transform*);
D1_GAME_ABI void stored_local_job(const StoredPose*, uint32_t, Transform*);
}  // namespace d1::omaha
