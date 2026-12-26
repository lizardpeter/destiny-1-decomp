// A pose filled from the skeleton when the animated component does not supply
// a range. Proposed names and path (records/names.tsv). The two transform
// arrays behave as a reference pose and its inverse.
#pragma once

#include "engine/tag/tag_handle.h"
#include "omaha/objects/object_draw.h"

namespace d1::omaha {

struct SkeletonRef {
    int32_t tag;
    uint32_t unknown_04;
    int64_t offset;
};
static_assert(offsetof(SkeletonRef, offset) == 8 && sizeof(SkeletonRef) == 16);

struct BoneLink {
    uint32_t unknown_00;
    int32_t parent;
    uint8_t unknown_08[8];
};
static_assert(offsetof(BoneLink, parent) == 4 && sizeof(BoneLink) == 16);

struct Skeleton {
    uint8_t unknown_00[0x88];
    int32_t bone_count;
    uint32_t unknown_8c;
    int64_t links_at;
    uint8_t unknown_98[8];
    int64_t reference_at;
    uint8_t unknown_a8[8];
    int64_t inverse_at;
};
static_assert(offsetof(Skeleton, bone_count) == 0x88);
static_assert(offsetof(Skeleton, links_at) == 0x90 && offsetof(Skeleton, reference_at) == 0xa0);
static_assert(offsetof(Skeleton, inverse_at) == 0xb0);

struct BoneChain {
    const BoneLink* links;
    const Transform* reference;
    const Transform* inverse;

    template<class T>
    static const T* data(const int64_t& offset) {
        return offset ? reinterpret_cast<const T*>(uintptr_t(&offset) + offset + 0x10) : nullptr;
    }
    explicit BoneChain(const SkeletonRef& ref) {
        const auto* sk = reinterpret_cast<const Skeleton*>(tag_data(ref.tag) + ref.offset);
        links = data<BoneLink>(sk->links_at);
        reference = data<Transform>(sk->reference_at);
        inverse = data<Transform>(sk->inverse_at);
    }
};

// 0031d650. out points to the entire pose, including any earlier parents.
D1_GAME_ABI void fill_bone_chain(const SkeletonRef* ref, const BoneRange* range, Transform* out);

}  // namespace d1::omaha
