// A reference stored as an offset from a tag, optionally followed by a target tag.
// Proposed path and names. See tests/replay/verify_tag_reference.py.
#include <cstddef>
#include <cstring>

#include "engine/tag/tag_handle.h"

namespace d1::engine::tag {
namespace {
constexpr uint32_t kNone = UINT32_MAX;

struct Reference {
    uint32_t owner, reserved;
    uint64_t offset;
};
struct Tagged {
    Reference ref;
    uint32_t target;
};
static_assert(offsetof(Reference, offset) == 8 && offsetof(Tagged, target) == 0x10);

struct Visitor {
    struct Methods {
        void* unknown[5];
        using Report = D1_GAME_ABI void(Visitor*, uint32_t, uint64_t);
        Report* report;
    };
    Methods* methods;
};

uint64_t base(uint32_t id) { return uintptr_t(tag_data(int32_t(id))); }
uint32_t identity(const uint8_t* data) {
    uint32_t id;
    std::memcpy(&id, data + 8, sizeof(id));
    return id;
}
}  // namespace

D1_GAME_ABI bool tag_reference_compare(const Reference* ref, uint32_t candidate, uint32_t target) {
    if (ref->owner == kNone) return false;
    return game_function<D1_GAME_ABI bool(uint64_t, uint64_t)>(0x000e8020)(base(target), base(candidate));
}
D1_FAITHFUL(00073b50, tag_reference_compare);

D1_GAME_ABI Tagged* tag_reference_with_target(Tagged* out, const Reference* source, uint32_t target) {
    const auto owner = source->owner;
    out->ref = {owner, 0, owner == kNone ? 0 : source->offset};
    out->target = owner == kNone ? kNone : target;
    return out;
}
D1_FAITHFUL(00073c10, tag_reference_with_target);

D1_GAME_ABI void tag_reference_relocate(Reference* ref, uint64_t from, uint64_t end, uint64_t to,
                                        uint64_t new_end, Visitor* visitor) {
    if (ref->owner == kNone) return;
    // The owner may already be in the new range. Undo that move before
    // resolving the old reference, then translate its target separately.
    const auto owner = base(ref->owner);
    const auto old = owner >= to && owner < new_end ? from + (owner - to) : owner;
    auto p = old + ref->offset;
    if (p >= from && p < end) {
        p = to + (p - from);
        if (p < new_end) ref->offset = p - owner;
        else {
            ref->owner = kNone;
            ref->reserved = 0;
            ref->offset = 0;
            p = 0;
        }
    }
    visitor->methods->report(visitor, ref->owner, p);
}
D1_FAITHFUL(00073c60, tag_reference_relocate);

D1_GAME_ABI void tag_reference_set_offset(Reference* ref, uint64_t offset) { ref->offset = offset; }
D1_FAITHFUL(00073d50, tag_reference_set_offset);

D1_GAME_ABI bool tag_reference_matches(const Tagged* ref, uint32_t candidate) {
    const auto target = ref->ref.owner == kNone ? kNone : ref->target;
    return game_function<decltype(tag_reference_compare)>(0x00073b50)(&ref->ref, candidate, target);
}
D1_FAITHFUL(00073d70, tag_reference_matches);

D1_GAME_ABI bool tag_reference_equal(const Tagged* a, const Tagged* b) {
    if (a->ref.owner != b->ref.owner || a->ref.offset != b->ref.offset) return false;
    if (a->ref.owner == kNone) return true;
    const auto* x = tag_data(int32_t(a->target));
    const auto* y = tag_data(int32_t(b->target));
    return x == y || identity(x) == identity(y);
}
D1_FAITHFUL(00073d90, tag_reference_equal);

D1_GAME_ABI void tag_reference_from_address(Tagged* out, uint32_t owner, uint64_t p, uint32_t target) {
    const auto offset = p - base(owner);
    out->target = target;
    out->ref = {owner, 0, offset};
}
D1_FAITHFUL(00073e50, tag_reference_from_address);

D1_GAME_ABI void tag_reference_from_offset(Tagged* out, uint32_t owner, uint64_t offset, uint32_t target) {
    out->target = target;
    out->ref = {owner, 0, offset};
}
D1_FAITHFUL(00073ed0, tag_reference_from_offset);

}  // namespace d1::engine::tag
