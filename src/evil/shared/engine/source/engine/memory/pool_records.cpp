// Common fields of container records, their retained copies and high-end relocation.
// Proposed path and names. See tests/replay/verify_pool_records.py.
#include <cstring>

#include "memory_pool.h"
#include "slot_array.h"

namespace d1::engine::cortex {
namespace {
struct Attachment {
    uint8_t* base;
    Block::Moved* moved;
    Block::Relocated* relocated;
    uint64_t unknown;
};
static_assert(sizeof(Attachment) == 0x20 && offsetof(Attachment, relocated) == 0x10);

struct TrackedSlots {
    SlotArray* slots;
    uint64_t unknown08;
    uint32_t stride, unknown14;
    int32_t peak;
};
static_assert(offsetof(TrackedSlots, stride) == 0x10 && offsetof(TrackedSlots, peak) == 0x18);

TrackedSlots& tracked(uint16_t owner) {
    return *game_function<D1_GAME_ABI TrackedSlots*(uint16_t)>(0x00070c30)(owner);
}

void attach(Block* b, Attachment a) {
    b->unknown_48 = a.unknown;
    b->relocated = a.relocated;
    b->moved = a.moved;
    b->base = a.base;
}

constexpr uint64_t kRecordBytes = 0x140;
constexpr int kRecordCount = 0x91;

uint8_t* retained() {
    // Start at record 0x140 using the dynamic stride. Subsequent copies step by a fixed 0x140.
    return block_table().item<uint8_t>(0x140);
}

uint64_t high_end(const Pool& p) {
    return p.base + (fixed_sizes() ? p.region.size : p.committed);
}
}  // namespace

D1_GAME_ABI void pool_record_destroy(Block*) {}
D1_FAITHFUL(000af380, pool_record_destroy);

D1_GAME_ABI char* pool_record_init(Block* b, uint32_t kind, uint32_t access, uint8_t* base, uint64_t size,
                                  uint32_t category, uint16_t owner, const char* name) {
    b->kind = kind;
    attach(b, {});
    b->peak = b->used = 0;
    b->ready = owner != kNoNode;
    b->access = access;
    b->base = base;
    b->bytes = size;
    b->category = category;
    b->owner = owner;
    return game_function<D1_GAME_ABI char*(char*, const char*, uint64_t)>(0x00065030)(b->name, name, sizeof(b->name));
}
D1_FAITHFUL(000af390, pool_record_init);

D1_GAME_ABI uint32_t pool_record_category(const Block* b) { return b->category; }
D1_FAITHFUL(000af410, pool_record_category);

D1_GAME_ABI const char* pool_record_category_name(const Block* b) {
    return game_function<D1_GAME_ABI const char*(uint32_t)>(0x000b5640)(b->category);
}
D1_FAITHFUL(000af420, pool_record_category_name);

D1_GAME_ABI bool pool_record_move(Block* b, uint8_t* dest) {
    auto* old = b->base;
    if (old != dest) {
        game_function<D1_GAME_ABI void*(void*, const void*, uint64_t)>(0x012aaab0)(dest, old, b->bytes);
        b->base = dest;
        if (b->relocated) b->relocated(dest, old, b->owner);
    }
    return true;
}
D1_FAITHFUL(000af430, pool_record_move);

D1_GAME_ABI uint64_t pool_record_set_used(Block* b, uint64_t used) {
    b->used = used;
    if (signed_value(b->peak) < signed_value(used)) b->peak = used;
    b->ready = 1;
    return b->peak;
}
D1_FAITHFUL(000af4b0, pool_record_set_used);

D1_GAME_ABI uint64_t pool_record_used(const Block* b) {
    if (b->owner == kNoNode) return b->used;
    const auto& owner = tracked(b->owner);
    const auto& slots = *owner.slots;
    const uint64_t count = uint64_t(slots.capacity) - slots.available;
    return slots.occupied->bytes + 0x38 + owner.stride * count;
}
D1_FAITHFUL(000af4d0, pool_record_used);

D1_GAME_ABI uint64_t pool_record_peak(const Block* b) {
    if (b->owner == kNoNode) return b->peak;
    const auto& owner = tracked(b->owner);
    return owner.slots->occupied->bytes + 0x38 + uint64_t(owner.peak) * owner.stride;
}
D1_FAITHFUL(000af510, pool_record_peak);

D1_GAME_ABI uint8_t* pool_record_attach(Block* b, const Attachment* source) {
    attach(b, *source);
    return b->base;
}
D1_FAITHFUL(000af560, pool_record_attach);

D1_GAME_ABI void pool_record_detach(Block* b) { attach(b, {}); }
D1_FAITHFUL(000af580, pool_record_detach);

D1_GAME_ABI bool pool_record_matches(const Block* a, const Block* b) {
    if (a->bytes != b->bytes || a->category != b->category || a->access != b->access || a->owner != b->owner) return false;
    return game_function<D1_GAME_ABI int32_t(const char*, const char*, uint64_t)>(0x00064ef0)(
        a->name, b->name, sizeof(a->name)) == 0;
}
D1_FAITHFUL(000af5b0, pool_record_matches);

D1_GAME_ABI void pool_snapshot_save(uint8_t* out) {
    game_function<D1_GAME_ABI void*(void*, const void*, uint64_t)>(0x012aa7c0)(
        out, retained(), kRecordCount * kRecordBytes);
    for (int i = 0; i < kRecordCount; ++i, out += kRecordBytes) {
        game_function<D1_GAME_ABI void(Block*)>(0x000b0200)(reinterpret_cast<Block*>(out));
    }
}
D1_FAITHFUL(000b3660, pool_snapshot_save);

D1_GAME_ABI void pool_snapshot_restore(const uint8_t* in) {
    auto* p = retained();
    for (int i = 0; i < kRecordCount; ++i, p += kRecordBytes, in += kRecordBytes) {
        auto* b = reinterpret_cast<Block*>(p);
        if (!b->access) continue;
        Attachment keep{b->base, b->moved, b->relocated, b->unknown_48};
        game_function<D1_GAME_ABI void*(void*, const void*, uint64_t)>(0x012aa7c0)(p, in, kRecordBytes);
        game_function<D1_GAME_ABI void(Block*, Attachment*)>(0x000b01b0)(b, &keep);
    }
}
D1_FAITHFUL(000b36c0, pool_snapshot_restore);

D1_GAME_ABI bool pool_snapshot_matches(const uint8_t* in) {
    auto* p = retained();
    for (int i = 0; i < kRecordCount; ++i, p += kRecordBytes, in += kRecordBytes) {
        const auto* a = reinterpret_cast<Block*>(p);
        const auto* b = reinterpret_cast<const Block*>(in);
        if (a->access) {
            if (!game_function<D1_GAME_ABI bool(const Block*, const Block*)>(0x000b0250)(a, b)) return false;
        } else if (b->access) return false;
    }
    return true;
}
D1_FAITHFUL(000b3790, pool_snapshot_matches);

D1_GAME_ABI void pool_sort_chain(IndexChain* chain) {
    auto& t = block_table();
    IndexChain sorted{kNoNode, kNoNode, 0};
    while (chain->tail != kNoNode) {
        const auto id = chain->tail;
        auto before = sorted.head;
        while (before != kNoNode && uintptr_t(t.item<Block>(before)->base) <= uintptr_t(t.item<Block>(id)->base)) {
            before = t.links()[before].next;
        }
        if (before == kNoNode) {
            game_function<D1_GAME_ABI void(IndexListPool*, IndexChain*, IndexChain*, uint16_t)>(0x00077410)(
                &t, chain, &sorted, id);
        } else {
            game_function<D1_GAME_ABI void(IndexListPool*, IndexChain*, IndexChain*, uint16_t, uint16_t)>(0x00077490)(
                &t, chain, &sorted, id, before);
        }
    }
    *chain = sorted;
}
D1_FAITHFUL(000b3f20, pool_sort_chain);

D1_GAME_ABI uint8_t pool_tidy_high(int32_t index) {
    auto& p = memory_pool(index);
    if (!p.committed) return 1;
    game_function<decltype(pool_sort_chain)>(0x000b3f20)(&p.high);
    auto& t = block_table();
    for (auto id = p.high.tail; id != kNoNode; id = t.links()[id].previous) {
        auto* b = t.item<Block>(id);
        const auto next = t.links()[id].next;
        const auto limit = next == kNoNode ? high_end(p) : uintptr_t(t.item<Block>(next)->base);
        auto* dest = reinterpret_cast<uint8_t*>(limit - b->bytes);
        if (dest != b->base) {
            // B0336: the move result is discarded, even on a rejected block type.
            game_function<D1_GAME_ABI bool(Block*, uint8_t*)>(0x000b0070)(b, dest);
        }
    }
    p.high_used = p.high.tail == kNoNode ? 0 : high_end(p) - uintptr_t(t.item<Block>(p.high.head)->base);
    game_function<D1_GAME_ABI void()>(0x0006f820)();
    return 1;
}
D1_FAITHFUL(000b4030, pool_tidy_high);

}  // namespace d1::engine::cortex
