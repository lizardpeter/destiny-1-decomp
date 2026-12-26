// Container-type dispatch and the grouped storage behind type 6.
// Proposed names and path. See tests/replay/verify_pool_dispatch.py.
#include <cstring>

#include "memory_pool.h"

namespace d1::engine::cortex {
namespace {
struct Groups {
    uint64_t unknown00;
    uint8_t* data;
    uint8_t* marks;
    uint64_t heads[6];
    uint64_t cursor, count, stride;
};
static_assert(offsetof(Groups, marks) == 0x10 && offsetof(Groups, heads) == 0x18);
static_assert(offsetof(Groups, cursor) == 0x48 && offsetof(Groups, stride) == 0x58);

struct GroupBlock {
    Block block;
    Groups groups;
};
static_assert(offsetof(GroupBlock, groups) == 0x80);

void bind(Groups* groups, uint8_t* data) {
    groups->data = data;
    groups->marks = data ? data + groups->count * groups->stride : nullptr;
}

void store_link(uint8_t* p, uint64_t value) { std::memcpy(p, &value, sizeof(value)); }
}  // namespace

D1_GAME_ABI void grouped_storage_bind(Groups* groups, uint8_t* data) { bind(groups, data); }
D1_FAITHFUL(00073850, grouped_storage_bind);

D1_GAME_ABI void grouped_storage_reset(Groups* g) {
    bind(g, g->data);
    game_function<D1_GAME_ABI void*(void*, int32_t, uint64_t)>(0x012aa980)(g->marks, 0x86, g->count);
    for (uint64_t i = 0; signed_value(i) < signed_value(g->count); i += 64) {
        const auto offset = i * g->stride;
        store_link(g->data + (offset | 8), i + 64);
        store_link(g->data + offset, i - 64);
    }
    store_link(g->data, UINT64_MAX);
    // B0344: the final link is based on count - 64, even for a partial group.
    store_link(g->data + (g->count - 64) * g->stride + 8, UINT64_MAX);
    for (auto& head : g->heads) head = UINT64_MAX;
    g->cursor = 0;
}
D1_FAITHFUL(00073880, grouped_storage_reset);

D1_GAME_ABI uint64_t pool_record_size(const Block* b) { return b->bytes; }
D1_FAITHFUL(000af120, pool_record_size);

D1_GAME_ABI uint64_t pool_record_direct_used(const Block* b) { return b->used; }
D1_FAITHFUL(000af130, pool_record_direct_used);

D1_GAME_ABI void pool_groups_attach(GroupBlock* b, uint8_t* const* desc) {
    game_function<D1_GAME_ABI uint8_t*(Block*, uint8_t* const*)>(0x000af560)(&b->block, desc);
    game_function<decltype(grouped_storage_bind)>(0x00073850)(&b->groups, *desc);
}
D1_FAITHFUL(000af170, pool_groups_attach);

D1_GAME_ABI void pool_groups_detach(GroupBlock* b) {
    game_function<D1_GAME_ABI void(Block*)>(0x000af580)(&b->block);
    game_function<decltype(grouped_storage_bind)>(0x00073850)(&b->groups, nullptr);
}
D1_FAITHFUL(000af1a0, pool_groups_detach);

D1_GAME_ABI void pool_groups_reset(GroupBlock* b) {
    game_function<decltype(grouped_storage_reset)>(0x00073880)(&b->groups);
}
D1_FAITHFUL(000af1e0, pool_groups_reset);

D1_GAME_ABI void pool_container_reset(Block* b) {
    uint64_t fn;
    switch (b->kind) {
        case 0: case 5: fn = 0x000abe00; break;
        case 1: case 4: fn = 0x000b06b0; break;
        case 2: fn = 0x000b0a30; break;
        case 3: fn = 0x000b1850; break;
        case 6: fn = 0x000af1e0; break;
        default: return;
    }
    game_function<D1_GAME_ABI void(Block*)>(fn)(b);
}
D1_FAITHFUL(000affc0, pool_container_reset);

D1_GAME_ABI uint64_t pool_container_used(const Block* b) {
    if (b->kind > 6) return b->kind;
    const auto fn = b->kind == 2 || b->kind == 6 ? 0x000af130 : 0x000af4d0;
    return game_function<D1_GAME_ABI uint64_t(const Block*)>(fn)(b);
}
D1_FAITHFUL(000b0020, pool_container_used);

D1_GAME_ABI bool pool_container_move(Block* b, uint8_t* dest) {
    if (b->kind > 6) return false;
    return game_function<D1_GAME_ABI bool(Block*, uint8_t*)>(0x000af430)(b, dest);
}
D1_FAITHFUL(000b0070, pool_container_move);

D1_GAME_ABI uint64_t pool_container_compact(Block* b) {
    if (b->kind > 6) return b->kind;
    return game_function<D1_GAME_ABI uint64_t(Block*)>(b->kind == 3 ? 0x000b1bb0 : 0x000af120)(b);
}
D1_FAITHFUL(000b00c0, pool_container_compact);

D1_GAME_ABI void pool_container_dump(Block* b, uint8_t mode, void* output) {
    if (b->kind > 6) return;
    const auto fn = b->kind == 3 ? 0x000b1e00 : b->kind == 6 ? 0x000abe00 : 0x000af380;
    game_function<D1_GAME_ABI void(Block*, uint8_t, void*)>(fn)(b, mode, output);
}
D1_FAITHFUL(000b0130, pool_container_dump);

D1_GAME_ABI void pool_container_attach(Block* b, uint8_t* const* desc) {
    if (b->kind > 6) return;
    const auto fn = b->kind == 4 ? 0x000b26b0 : b->kind == 6 ? 0x000af170 : 0x000af560;
    game_function<D1_GAME_ABI void(Block*, uint8_t* const*)>(fn)(b, desc);
}
D1_FAITHFUL(000b01b0, pool_container_attach);

D1_GAME_ABI void pool_container_detach(Block* b) {
    if (b->kind > 6) return;
    const auto fn = b->kind == 4 ? 0x000b26e0 : b->kind == 6 ? 0x000af1a0 : 0x000af580;
    game_function<D1_GAME_ABI void(Block*)>(fn)(b);
}
D1_FAITHFUL(000b0200, pool_container_detach);

D1_GAME_ABI bool pool_container_matches(const Block* a, const Block* b) {
    if (a->kind != b->kind || a->kind > 6) return false;
    return game_function<D1_GAME_ABI bool(const Block*, const Block*)>(0x000af5b0)(a, b);
}
D1_FAITHFUL(000b0250, pool_container_matches);

D1_GAME_ABI void pool_access_location(uint32_t access, int32_t* pool, uint8_t* high) {
    switch (access) {
        case 1: case 3: case 8: case 9: *pool = 0; *high = 0; break;
        case 2: *pool = 1; *high = 0; break;
        case 4: *pool = 3; *high = 0; break;
        case 5: *pool = 3; *high = 1; break;
        case 6: *pool = 4; *high = 1; break;
        case 7: *pool = 2; *high = 1; break;
        case 10: *pool = 1; *high = 1; break;
        default: *pool = 0; *high = 1; break;
    }
}
D1_FAITHFUL(000b2a70, pool_access_location);

}  // namespace d1::engine::cortex
