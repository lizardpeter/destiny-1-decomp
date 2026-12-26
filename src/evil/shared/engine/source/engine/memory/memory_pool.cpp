// The two ends of the engine's reserved pools, and the memory manager's size queries.
// Proposed path and names; tests/replay/verify_memory_pool.py.
#include "memory_pool.h"

namespace d1::engine::cortex {
namespace {
int32_t pool_index(int32_t index) { return index == 6 ? 0 : index; }

uint64_t high_end(const Pool& p) { return p.base + (fixed_sizes() ? p.region.size : p.committed); }

bool commit(VirtualRegion& region, uint64_t bytes, bool top) {
    return game_function<decltype(region_commit)>(0x000b4630)(&region, bytes, top) != 0;
}

uint64_t growth(const VirtualRegion& region, uint64_t need) {
    const auto rounded = (need + 0xffff) & ~uint64_t(0xffff);
    const auto left = region.size - region.low_committed - region.high_committed;
    return signed_value(rounded) > signed_value(left) ? left : rounded;
}

bool make_room_low(Pool& p, uint64_t bytes) {
    auto& r = p.region;
    for (;;) {
        const auto end = p.low_used + bytes;
        if (signed_value(end) <= signed_value(r.low_committed)) return true;
        const auto need = end - r.low_committed;
        if (p.committed == r.size) {
            if (signed_value(end + p.high_used) > signed_value(p.committed)) return false;
            r.low_committed += need;
            r.high_committed -= need;
            return true;
        }
        const auto n = growth(r, need);
        if (!commit(r, n, false)) return false;
        p.committed += n;
    }
}

bool make_room_high(Pool& p, uint64_t bytes, int32_t index) {
    auto& r = p.region;
    for (;;) {
        const auto total = p.low_used + bytes + p.high_used;
        auto need = p.high_used - r.high_committed + bytes;
        if (index == 2 && signed_value(need) > 0) {
            // The remainder of this end goes to padding before requesting the next piece.
            p.high_padding += r.high_committed - p.high_used;
            p.high_used = r.high_committed;
            need = bytes;
        }
        if (signed_value(p.high_used + bytes) <= signed_value(r.high_committed)) return true;
        if (p.committed == r.size) {
            // B0303: the original checked the sum computed before charging pool 2's padding.
            if (signed_value(total) > signed_value(p.committed)) return false;
            r.high_committed += need;
            r.low_committed -= need;
            return true;
        }
        const auto n = growth(r, need);
        const auto before = r.high_committed;
        if (!commit(r, n, true)) return false;
        const auto advanced = r.high_committed - before;
        const auto extra = advanced - n;
        if (signed_value(extra) < 0) {
            p.high_padding -= extra;
        } else {
            p.committed += advanced;
            if (extra) {
                const auto pad = extra + bytes - need;
                p.high_padding += pad;
                p.high_used += pad;
            }
        }
    }
}
}  // namespace

D1_GAME_ABI uint8_t pool_extend(int32_t pool, uint64_t base, uint64_t size, uint64_t extra) {
    auto& p = memory_pool(pool_index(pool));
    uint64_t room = 0;
    if (base + size == p.base + p.low_used)
        room = p.region.size - p.region.low_committed - p.region.high_committed;
    if (signed_value(extra) > signed_value(room) || !commit(p.region, extra, false)) return 0;
    p.committed += extra;
    p.low_used += extra;
    return 1;
}
D1_FAITHFUL(000b2b00, pool_extend);

D1_GAME_ABI uint64_t pool_allocate(uint64_t bytes, uint32_t id, uint8_t top, int32_t pool) {
    const auto index = pool_index(pool);
    auto& p = memory_pool(index);
    if (fixed_sizes()) {
        if (!(top ? make_room_high(p, bytes, index) : make_room_low(p, bytes))) return 0;
    } else if (signed_value(p.low_used + bytes + p.high_used) > signed_value(p.committed)) {
        return 0;
    }
    uint64_t result;
    if (top) {
        result = high_end(p) - p.high_used - bytes;
        p.high_used += bytes;
        p.high_linear = 1;
    } else {
        result = p.base + p.low_used;
        p.low_used += bytes;
    }
    if (result) {
        if (index == 3 || index == 4)
            game_function<D1_GAME_ABI void*(uint64_t, int32_t, uint64_t)>(0x012aa980)(result, 0, bytes);
        pool_category_bytes(id) += bytes;
    }
    return result;
}
D1_FAITHFUL(000b2bd0, pool_allocate);

D1_GAME_ABI uint8_t pool_release(uint64_t address, uint64_t bytes, uint32_t id, uint8_t top, int32_t pool) {
    auto& p = memory_pool(pool_index(pool));
    if (!top) {
        if (image_global<uint8_t>(0x01afa150) != 1 && p.base + p.low_used - bytes != address) return 0;
        p.low_used -= bytes;
    } else if (p.high_linear) {
        if (high_end(p) - p.high_used == address) p.high_used -= bytes;
        else p.needs_tidy = 1;
    } else if (high_end(p) - p.high_used == address) {
        auto& t = block_table();
        auto first = p.high.head;
        if (first != 0xffff && uintptr_t(t.item<Block>(first)->base) == address) first = t.links()[first].next;
        p.high_used = first == 0xffff ? 0 : p.high_used + address - uintptr_t(t.item<Block>(first)->base);
    }
    pool_category_bytes(id) -= bytes;
    return 1;
}
D1_FAITHFUL(000b2f40, pool_release);

D1_GAME_ABI uint32_t pool_type(int32_t index) { return memory_pool(index).type; }
D1_FAITHFUL(000b3080, pool_type);

D1_GAME_ABI void memory_sizes_default(MemorySizes* out) {
    constexpr uint64_t sizes[] = {0xaf00000, 0, 0x20000000, 0xdc00000, 0xf00000, 0, 0xf00000, 0xd00000,
                                  0x200000, 0x200000, 0xf300000, 0x800000, 0x7b600000, 0x90000000, 0x2800000};
    out->fixed = 1;
    for (int i = 0; i < 15; ++i) out->sizes[i] = sizes[i];
}
D1_FAITHFUL(000b3bb0, memory_sizes_default);

D1_GAME_ABI uint8_t memory_sizes_fixed() { return image_global<MemorySizes>(kMemorySizes).fixed; }
D1_FAITHFUL(000b3e10, memory_sizes_fixed);

D1_GAME_ABI void memory_sizes_get(MemorySizes* out) {
    const auto& in = image_global<MemorySizes>(kMemorySizes);
    out->fixed = in.fixed;
    for (int i = 0; i < 15; ++i) out->sizes[i] = in.sizes[i];
}
D1_FAITHFUL(000b3e20, memory_sizes_get);

D1_GAME_ABI uint8_t memory_ready() { return image_global<uint8_t>(kMemoryReady); }
D1_FAITHFUL(000b3f00, memory_ready);

D1_GAME_ABI Block* pool_find_block(uint16_t index) {
    auto& t = block_table();
    return index == 0xffff || index >= t.capacity ? nullptr : t.item<Block>(index);
}
D1_FAITHFUL(000b4280, pool_find_block);

D1_GAME_ABI void pool_three_state(uint64_t* base, uint64_t* low, uint64_t* high, uint64_t* committed) {
    const auto& p = memory_pool(3);
    *base = p.base;
    *low = p.low_used;
    *high = p.high_used;
    *committed = p.committed;
}
D1_FAITHFUL(000b42b0, pool_three_state);

D1_GAME_ABI void memory_counters_reset() {
    image_global<uint64_t>(0x01afa528) = 0;
    image_global<uint32_t>(0x01afa6d0) = 0;
    image_global<uint64_t>(0x01afa6e0) = 0;
    image_global<uint32_t>(0x01afa888) = 2;
}
D1_FAITHFUL(000b4600, memory_counters_reset);

}  // namespace d1::engine::cortex
