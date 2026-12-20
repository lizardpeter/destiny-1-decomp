// Resource moves (include/engine/gfx/resource_moves.h). The tag handles are resolved inline as everywhere in the
// engine (the tag table at *01a238a0); where the original resolves before a call, so does this.
#include "engine/gfx/resource_moves.h"

#include <cstring>

namespace d1::engine::gfx {

namespace {
struct Entry {
    uint64_t base, offset, adjust;  // the block's element base, the element's offset, mask & its header
};
Entry entry(uint32_t tag) {
    const int32_t hi = int32_t(tag) >> 13;
    const uint32_t pool = uint32_t(hi) & ((uint32_t(hi) >> 18) | 0x3FFu);
    const uint8_t* block = *image_global<const uint8_t* const*>(0x01a238a0) + uint64_t(pool) * 0x40;
    uint64_t base, header;
    uint32_t stride;
    int32_t mask;
    std::memcpy(&base, block + 0x10, 8), std::memcpy(&stride, block + 0x30, 4), std::memcpy(&mask, block + 0x34, 4);
    const uint64_t offset = uint32_t((tag & 0x1FFF) * stride);
    std::memcpy(&header, reinterpret_cast<const void*>(base + offset + 8), 8);
    return {base, offset, uint64_t(int64_t(mask)) & header};
}
using Query = D1_GAME_ABI uint64_t(uint32_t, uint32_t, uint32_t, uint32_t);
uint64_t query(uint32_t a, uint32_t b, uint32_t kind) { return image_global<Query*>(0x0254ee98)(a, b, kind, 1); }
template <class F> F* fn(uint64_t va) { return game_function<F>(va); }
using U32 = D1_GAME_ABI uint32_t(uint32_t);
using Container = D1_GAME_ABI uint8_t*(uint32_t);
using Done = D1_GAME_ABI void(const uint64_t*, const uint64_t*, uint64_t, uint64_t);
using Enqueue = D1_GAME_ABI bool(uint64_t, uint64_t, uint64_t, Done*, const uint64_t*, const uint64_t*, uint64_t);
}  // namespace

D1_GAME_ABI void gfx_resource_move_copy(uint32_t from, uint32_t to) {
    const uint64_t delta = query(from, to, 1);
    const Entry dst = entry(to);
    const uint32_t first = fn<U32>(0x000de720)(to), second = fn<U32>(0x000de660)(to);
    uint8_t* const c1 = fn<Container>(0x000de6f0)(first);
    uint8_t* const c2 = fn<Container>(0x000de6f0)(second);
    c1[0x16] |= 1;
    c2[0x16] |= 1;
    const Entry src = entry(from);
    const uint64_t bytes = query(from, to, 2);
    uint32_t temporary;
    uint8_t* const split = fn<D1_GAME_ABI uint8_t*(uint8_t*, uint32_t, uint32_t, uint32_t*)>(0x000deb60)(
        c2, second & 0xFFFF, (second >> 16) & 0xFF, &temporary);
    split[0x16] |= 1;
    fn<D1_GAME_ABI void(uint32_t)>(0x000de1d0)(from);
    const uint64_t a = second, b = temporary;
    fn<Enqueue>(0x007da960)(dst.base + dst.offset + (delta - dst.adjust), src.base + src.offset - src.adjust, bytes,
                            fn<Done>(0x007d3720), &a, &b, 0);
}
D1_FAITHFUL(007d3560, gfx_resource_move_copy);

D1_GAME_ABI void gfx_resource_move_copied(const uint64_t* a, const uint64_t* b, uint64_t, uint64_t) {
    const uint32_t temporary = uint32_t(*b), moved = uint32_t(*a);
    const uint32_t generation = fn<U32>(0x000de760)(moved), owner = fn<U32>(0x000de790)(moved);
    uint8_t* const c1 = fn<Container>(0x000de6f0)(fn<U32>(0x000de720)(owner));
    uint8_t* const c2 = fn<Container>(0x000de6f0)(moved);
    uint8_t* const c3 = fn<Container>(0x000de6f0)(temporary);
    fn<D1_GAME_ABI void(uint32_t, uint32_t, uint32_t)>(0x000e00d0)(owner, generation, owner);
    fn<D1_GAME_ABI void(uint8_t*)>(0x000ded70)(c1);
    fn<D1_GAME_ABI void(uint8_t*)>(0x000ded70)(c2);
    fn<D1_GAME_ABI void(uint8_t*)>(0x000ded80)(c3);
}
D1_FAITHFUL(007d3720, gfx_resource_move_copied);

D1_GAME_ABI void gfx_resource_move_commit(uint32_t a, uint32_t b) {
    uint32_t a_tag = a;
    if (a == 0xFFFFFFFF) return;
    const uint32_t second = fn<U32>(0x000de720)(b);
    // (the pools' occupancy, looked up and discarded)
    auto pool_of = [](uint32_t t) { return ((uint32_t(int32_t(t) >> 31) & 0x3C00u) | 0x3FFu) & (t >> 13); };
    fn<D1_GAME_ABI uint64_t(uint32_t)>(0x0006fb60)(pool_of(a));
    fn<D1_GAME_ABI uint64_t(uint32_t)>(0x0006fb60)(pool_of(b));
    const Entry e = entry(b);
    const uint64_t delta = query(a, b, 1);
    const uint64_t source = e.base + e.offset - e.adjust, destination = source + delta;
    const uint32_t first = fn<U32>(0x000de720)(a);
    const uint32_t bytes = fn<D1_GAME_ABI uint32_t(uint32_t*)>(0x0006dbd0)(&a_tag);
    auto set = fn<D1_GAME_ABI void(uint32_t, uint64_t, uint32_t)>(0x0006f5a0);
    set(a, destination, bytes | 0xC0000000u);
    set(b, source, uint32_t(delta) | 0xC0000000u);
    uint8_t* const c2 = fn<Container>(0x000de6f0)(second);
    uint8_t* const c1 = fn<Container>(0x000de6f0)(first);
    std::memcpy(c1, &destination, 8);
    fn<D1_GAME_ABI void(uint32_t, uint32_t)>(0x000de1e0)(first, second);
    c2[0x16] |= 1;
    c1[0x16] |= 1;
    const uint64_t va = first, vb = 0;
    fn<Enqueue>(0x007da960)(0, 0, 0, fn<Done>(0x007d3960), &va, &vb, 0);
}
D1_FAITHFUL(007d37b0, gfx_resource_move_commit);

D1_GAME_ABI void gfx_resource_move_committed(const uint64_t* a, const uint64_t*, uint64_t, uint64_t) {
    const uint32_t moved = uint32_t(*a);
    const uint32_t generation = fn<U32>(0x000de760)(moved), owner = fn<U32>(0x000de790)(moved);
    uint8_t* const c1 = fn<Container>(0x000de6f0)(fn<U32>(0x000de720)(owner));
    uint8_t* const c2 = fn<Container>(0x000de6f0)(moved);
    fn<D1_GAME_ABI void(uint32_t, uint32_t, uint32_t)>(0x000e00d0)(owner, generation, 0xFFFFFFFF);
    fn<D1_GAME_ABI void(uint8_t*)>(0x000ded70)(c1);
    fn<D1_GAME_ABI void(uint8_t*)>(0x000ded70)(c2);
}
D1_FAITHFUL(007d3960, gfx_resource_move_committed);

}  // namespace d1::engine::gfx
