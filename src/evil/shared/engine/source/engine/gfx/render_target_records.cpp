// Render-target records (include/engine/gfx/render_target_records.h): filling a record's target and T#
// when the engine creates or re-creates the target, and releasing it. The file path is a proposal
// (docs/source-tree.md); the names are made up (records/names.tsv).
#include "engine/gfx/render_target_records.h"

#include <cstring>

namespace d1::engine::gfx {

// 00819f20: the record's colour (or depth) target, built by the Gnm initialiser for its kind.
D1_GAME_ABI void render_target_fill(RenderTargetRecord* rec, const RenderTargetFormat* format) {
    if ((rec->flags & 0x100000) == 0)
        game_function<D1_GAME_ABI void(uint16_t, uint16_t, uint16_t, uint32_t, uint32_t*, uint64_t, uint32_t)>(0x0081a0e0)(
            rec->width, rec->height, rec->slices, format->code, rec->color_target, rec->address, rec->flags & 0xFFFF);
    else
        game_function<D1_GAME_ABI void(uint16_t, uint16_t, uint32_t, uint32_t*, uint64_t)>(0x00819f80)(
            rec->width, rec->height, format->code, rec->depth_target, rec->address);
    reinterpret_cast<uint8_t*>(rec)[2] |= 1;
}
D1_FAITHFUL(00819f20, render_target_fill);

// 0081a330: the T# the record's users sample, from the depth target's surface (format kind 1), from the
// depth target with its stencil, from the colour target, or built from the record's size and format.
D1_GAME_ABI void render_target_fill_tsharp(RenderTargetRecord* rec, const RenderTargetFormat* format) {
    uint32_t* t = rec->tsharp;
    if (format->kind == 1) {
        const uint32_t code = format->code;
        const uint16_t h = rec->height, w = rec->width;
        const uint32_t surface = game_function<D1_GAME_ABI uint32_t(uint32_t*)>(0x00f7e4b0)(rec->depth_target);
        game_function<D1_GAME_ABI void(uint32_t*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t)>(
            0x00f83530)(t, w, h, 1, 1, code, surface, 0, 0);
        const uint32_t base = game_function<D1_GAME_ABI uint32_t(uint32_t*)>(0x00079280)(rec->depth_target);
        game_function<D1_GAME_ABI void(uint32_t*, uint64_t)>(0x00f841b0)(t, base);
    } else {
        uint32_t flags = rec->flags;
        bool built = false;
        if (flags & 0x100000) {
            if (rec->depth_stencil != 0) {
                game_function<D1_GAME_ABI void(uint32_t*, uint32_t*, uint32_t)>(0x00f84200)(t, rec->depth_target, 0);
                game_function<D1_GAME_ABI void(uint32_t*, uint64_t)>(0x00f841b0)(t, rec->address >> 8);
                built = true;
            }
        } else if (game_function<D1_GAME_ABI int32_t(uint32_t*)>(0x00263ef0)(rec->color_target) != 0) {
            game_function<D1_GAME_ABI void(uint32_t*, uint32_t*, uint32_t)>(0x00f83e80)(t, rec->color_target, 0);
            game_function<D1_GAME_ABI void(uint32_t*, uint64_t)>(0x00f841b0)(t, rec->address >> 8);
            if (rec->slices >= 2) game_function<D1_GAME_ABI void(uint32_t*, uint32_t)>(0x00f839e0)(t, 10);
            built = true;
        } else {
            flags = rec->flags;
        }
        if (!built)
            game_function<D1_GAME_ABI void(uint16_t, uint16_t, uint16_t, uint32_t, uint32_t*, uint64_t, uint32_t)>(0x0081a480)(
                rec->width, rec->height, rec->slices, format->code, t, rec->address, flags & 0xFFFF);
    }
    reinterpret_cast<uint8_t*>(rec)[2] |= 2;
}
D1_FAITHFUL(0081a330, render_target_fill_tsharp);

D1_GAME_ABI void render_target_select_slice(RenderTargetRecord* rec, uint32_t slice) {
    game_function<D1_GAME_ABI void(uint32_t*, uint32_t, uint32_t)>(0x00f82410)(rec->color_target, slice, slice);
}
D1_FAITHFUL(0081a2a0, render_target_select_slice);

namespace {
// 008183e0 and 00818620 differ only in how the table takes the id back (0081b830 / 0081bba0).
inline void release_record(uint32_t id) {
    RenderTargetRecord* rec = render_target_record(id);
    uint32_t flags = rec->flags;
    if (flags & 0x10000) {
        if (rec->region_handle != -1)
            game_function<D1_GAME_ABI void(void*, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t)>(0x0081c5a0)(
                &image_global<uint8_t>(kRenderTargetTable), 0, 0, 0, 0, 0);
        game_function<D1_GAME_ABI void(RenderTargetRecord*)>(0x0081a2b0)(rec);
        flags = rec->flags;
    }
    if (flags & 0x20000) {
        game_function<D1_GAME_ABI void(uint64_t, uint32_t*)>(0x007e1510)(
            image_global<uint64_t>(kRenderTargetTable + 0x5420), rec->tsharp);
        game_function<D1_GAME_ABI void(RenderTargetRecord*)>(0x0081a5a0)(rec);
    }
}
}  // namespace

D1_GAME_ABI uint64_t render_target_release(uint32_t id) {
    release_record(id);
    game_function<D1_GAME_ABI void(void*, uint32_t)>(0x0081b830)(&image_global<uint8_t>(kRenderTargetTable), id);
    return 0;
}
D1_FAITHFUL(008183e0, render_target_release);

D1_GAME_ABI uint64_t render_target_release_b(uint32_t id) {
    release_record(id);
    game_function<D1_GAME_ABI void(void*, uint32_t)>(0x0081bba0)(&image_global<uint8_t>(kRenderTargetTable), id);
    return 0;
}
D1_FAITHFUL(00818620, render_target_release_b);

// 00818890: releases record id, its id given back through 0081bfe0 (the release after a failed
// allocation; see render_target_allocate).
D1_GAME_ABI void render_target_release_c(uint32_t id) {
    release_record(id);
    game_function<D1_GAME_ABI void(void*, uint32_t)>(0x0081bfe0)(&image_global<uint8_t>(kRenderTargetTable), id);
}
D1_FAITHFUL(00818890, render_target_release_c);

// 008187e0: allocates a record for a descriptor (0081be00) and fills it: its target unless the
// descriptor's flag 0x10 says it is a T# alone, then its T#. Returns the record id (0: none).
D1_GAME_ABI uint32_t render_target_allocate(uint32_t key, const RenderTargetDescriptor* desc) {
    const uint32_t id = game_function<D1_GAME_ABI uint32_t(void*, uint32_t, const RenderTargetDescriptor*)>(0x0081be00)(
        &image_global<uint8_t>(kRenderTargetTable), key, desc);
    if (id == 0) return 0;
    RenderTargetRecord* rec = render_target_record(id);
    const bool tsharp_only = (desc->flags & 0x10) != 0;
    uint32_t filled = 0;
    if (!tsharp_only) {
        game_function<D1_GAME_ABI void(RenderTargetRecord*, const RenderTargetFormat*)>(0x00819f20)(rec, desc->target_format());
        filled = id;
    }
    game_function<D1_GAME_ABI void(RenderTargetRecord*, const RenderTargetFormat*)>(0x0081a330)(rec, desc->tsharp_format());
    if (tsharp_only || filled == id) return id;
    game_function<D1_GAME_ABI void(uint32_t)>(0x00818890)(id);
    return 0;
}
D1_FAITHFUL(008187e0, render_target_allocate);

// 0081b130: the target set for the records given. A colour record fills its slot's block, T#, id and
// enabled word; the depth record the depth block, its T#, id and enabled word; slots not given are left
// as they are. The set takes its size from the last record given (the depth record when there is one).
D1_GAME_ABI void render_target_set_from_records(uint8_t* table, RenderTargetSet* set, uint32_t depth, uint32_t c0,
                                                uint32_t c1, uint32_t c2, uint32_t c3) {
    auto rec = [&](uint32_t id) { return reinterpret_cast<const RenderTargetRecord*>(table + 0x18 + uint64_t(id) * sizeof(RenderTargetRecord)); };
    const uint32_t colour[4] = {c0, c1, c2, c3};
    uint32_t last = 0;
    for (int i = 0; i < 4; ++i) {
        if (colour[i] == 0) continue;
        const RenderTargetRecord* r = rec(colour[i]);
        std::memcpy(&set->targets[i], r->color_target, sizeof set->targets[i]);
        set->enabled[i] = 1;
        set->target_flags[i] = colour[i];
        std::memcpy(set->tsharps[i], r->tsharp, sizeof set->tsharps[i]);
        last = colour[i];
    }
    if (depth != 0) {
        const RenderTargetRecord* r = rec(depth);
        std::memcpy(&set->depth, r->depth_target, 12 * 4);
        std::memcpy(reinterpret_cast<uint8_t*>(&set->depth) + 12 * 4, reinterpret_cast<const uint8_t*>(r) + 0x84, 4);
        set->depth_enabled = 1;
        set->depth_record = depth;
        std::memcpy(set->tsharps[4], r->tsharp, sizeof set->tsharps[4]);
        last = depth;
    }
    if (last != 0) {
        set->width = rec(last)->width;
        set->height = rec(last)->height;
        return;
    }
    *reinterpret_cast<uint32_t*>(&set->width) = 0;
    game_function<D1_GAME_ABI void(RenderTargetSet*)>(0x008199c0)(set);
}
D1_FAITHFUL(0081b130, render_target_set_from_records);

// 00818930: allocates a record through 0081b920 and fills its target and its T#.
D1_GAME_ABI uint32_t render_target_allocate_b(uint32_t a, uint32_t b, const RenderTargetDescriptor* desc) {
    const uint32_t id = game_function<D1_GAME_ABI uint32_t(void*, uint32_t, uint32_t, const RenderTargetDescriptor*)>(0x0081b920)(
        &image_global<uint8_t>(kRenderTargetTable), a, b, desc);
    if (id != 0) {
        RenderTargetRecord* rec = render_target_record(id);
        game_function<D1_GAME_ABI void(RenderTargetRecord*, const RenderTargetFormat*)>(0x00819f20)(rec, desc->target_format());
        game_function<D1_GAME_ABI void(RenderTargetRecord*, const RenderTargetFormat*)>(0x0081a330)(rec, desc->tsharp_format());
    }
    return id;
}
D1_FAITHFUL(00818930, render_target_allocate_b);

// 00819d20: the memory a target takes (bytes | alignment << 32) and its bytes per row, for a target of one of the
// engine's 13 kinds, whose format codes are a table made at the first call. Kinds 7 and 8 are depth targets.
D1_GAME_ABI uint64_t render_target_memory(uint16_t w, uint16_t h, uint16_t slices, uint32_t kind, uint16_t flags, uint32_t* pitch) {
    uint32_t* codes = &image_global<uint32_t>(0x02707d10);
    uint8_t* made = &image_global<uint8_t>(0x02707d48);  // (the table's guard: made once)
    if (*made == 0 && game_function<D1_GAME_ABI int32_t(void*)>(0x012aa7d0)(made) != 0) {
        for (int i = 0; i < 13; ++i) codes[i] = kRenderTargetFormats[i];
        game_function<D1_GAME_ABI void(void*)>(0x012aa7e0)(made);
    }
    const uint32_t code = codes[kind];
    alignas(8) uint32_t target[14];
    uint64_t size;
    uint32_t texels, bytes;
    if (kind - 7 < 2) {
        size = game_function<D1_GAME_ABI uint64_t(uint16_t, uint16_t, uint32_t, uint32_t*, uint64_t)>(0x00819f80)(w, h, code, target, 0);
        if (!pitch) return size;
        texels = game_function<D1_GAME_ABI uint32_t(const uint32_t*)>(0x00f7e540)(target) * 8 + 8;
        bytes = game_function<D1_GAME_ABI uint32_t(const uint32_t*)>(0x00f7d730)(&code);
    } else {
        size = game_function<D1_GAME_ABI uint64_t(uint16_t, uint16_t, uint16_t, uint32_t, uint32_t*, uint64_t, uint32_t)>(0x0081a0e0)(
            w, h, slices, code, target, 0, flags);
        if (!pitch) return size;
        const uint32_t format = game_function<D1_GAME_ABI uint32_t(const uint32_t*)>(0x00f82b00)(target);
        bytes = game_function<D1_GAME_ABI uint32_t(const uint32_t*)>(0x00f7d730)(&format);
        texels = game_function<D1_GAME_ABI uint32_t(const uint32_t*)>(0x00f82ad0)(target) * 8 + 8;
    }
    *pitch = texels * bytes;
    return size;
}
D1_FAITHFUL(00819d20, render_target_memory);

namespace {
template <class T>
T& at(uint8_t* table, uint64_t offset) { return *reinterpret_cast<T*>(table + offset); }
// (the region's fields in the table)
constexpr uint64_t kSlots = 0x5428, kSlotStride = 0xB8, kRegion = 0x155D0, kRegionUsed = 0x155D8, kRegionSize = 0x155DC,
                   kRegionPeak = 0x155E0, kReadMemory = 0x155E8, kReadSize = 0x155F4;
constexpr uint32_t align64k(uint32_t v) { return (v + 0xFFFF) & 0xFFFF0000; }
void place_part(uint8_t* slot, int part, uint64_t address, uint32_t bytes) {
    at<uint64_t>(slot, 8 + part * 0x18) = address, at<uint32_t>(slot, 0x14 + part * 0x18) = bytes;
}
}  // namespace

void surface_region_create_sized(uint8_t* table, uint32_t bytes) {
    at<uint64_t>(table, kRegion) = (game_function<D1_GAME_ABI uint64_t(uint64_t, uint32_t)>(0x000b4a60)(uint64_t(bytes) + 0x10000, 0xE) + 0xFFFF) & ~0xFFFFull;
    at<uint32_t>(table, kRegionSize) = bytes;
    at<uint64_t>(table, kReadMemory) = (game_function<D1_GAME_ABI uint64_t(uint64_t, uint32_t)>(0x000b49b0)(0x74000, 0xE) + 0xFFFF) & ~0xFFFFull;
    at<uint32_t>(table, kReadSize) = 0x64000;
}
D1_GAME_ABI void surface_region_create(uint8_t* table) { surface_region_create_sized(table, kSurfaceRegionBytes); }
D1_FAITHFUL(0081a8f0, surface_region_create);

void surface_slot_place_sized(uint8_t* table, int32_t index, uint32_t width, uint32_t height) {
    const SurfaceSlotSize& size = surface_slot_size(uint32_t(index));
    const uint32_t parts = image_global<const uint32_t>(0x015d165c + uint64_t(size.split) * 4);
    const int32_t rows = int32_t((~0u << (parts & 31)) & (height + (1u << (parts & 31)) - 1)) / int32_t(parts);
    const uint32_t flags = uint32_t(index - 0x11) > 1 ? 0x4000 : 0;
    const uint32_t part = align64k(uint32_t(game_function<D1_GAME_ABI uint64_t(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t*)>(0x00819d20)(
        width, uint32_t(rows), 1, size.kind, flags, nullptr)));
    uint8_t* const slot = table + kSlots + int64_t(index) * int64_t(kSlotStride);
    game_function<D1_GAME_ABI void(uint8_t*, const SurfaceSlotSize*, uint32_t)>(0x0081cd00)(slot, &size, size.type);
    const uint32_t start = align64k(at<uint32_t>(table, kRegionUsed)), end = start + parts * part;
    at<uint32_t>(table, kRegionUsed) = end;
    if (at<uint32_t>(table, kRegionPeak) < end) at<uint32_t>(table, kRegionPeak) = end;
    const uint64_t base = at<uint64_t>(table, kRegion) + start;
    place_part(slot, 0, base, parts * part);
    if (int32_t(size.split) <= 0) return;
    const uint32_t half = part << (size.split == 2);
    place_part(slot, 1, base, half), place_part(slot, 2, base + half, half);
    if (size.split == 2)
        for (uint32_t i = 0; i < 4; ++i) place_part(slot, 3 + int(i), base + uint32_t(i * part), part);
}
D1_GAME_ABI void surface_slot_place(uint8_t* table, int32_t slot) {
    const SurfaceSlotSize& size = surface_slot_size(uint32_t(slot));
    surface_slot_place_sized(table, slot, size.width, size.height);
}
D1_FAITHFUL(0081ab80, surface_slot_place);

void surface_table_init_sized(uint8_t* table, uint32_t frame_bytes) {
    at<uint32_t>(table, 0x6534) = 0;
    for (int32_t i = 0; i < int32_t(kSurfaceSlots); ++i) game_function<D1_GAME_ABI void(uint8_t*, int32_t)>(0x0081ab80)(table, i);
    const uint32_t used = at<uint32_t>(table, kRegionUsed), end = align64k(used + frame_bytes);
    at<uint32_t>(table, kRegionUsed) = end;
    if (at<uint32_t>(table, kRegionPeak) < end) at<uint32_t>(table, kRegionPeak) = end;
    at<uint64_t>(table, 0x65B8) = align64k(used) + at<uint64_t>(table, kRegion);  // the frame's memory: address,
    at<uint32_t>(table, 0x65C0) = 0, at<uint32_t>(table, 0x65C4) = frame_bytes;     // used, size,
    at<uint32_t>(table, 0x65C8) = 0;                                                // most used
    for (uint32_t id = 1; id <= kSurfaceSlots; ++id) {
        const uint8_t* const desc = image_global<const uint8_t*>(0x02707c38 + (id - 1) * 8ULL);
        game_function<D1_GAME_ABI void(uint8_t*, uint32_t, const uint8_t*, uint32_t)>(0x00819b70)(table + 0x18 + id * sizeof(RenderTargetRecord), id, desc, 2);
        game_function<D1_GAME_ABI uint64_t(uint32_t, const uint8_t*)>(0x00818370)(id, desc + 0x1C);
        game_function<D1_GAME_ABI uint64_t(uint32_t, const uint8_t*)>(0x00818340)(id, desc + 0x18);
    }
    *table = 1;
}
D1_GAME_ABI void surface_table_init(uint8_t* table) { surface_table_init_sized(table, kFrameSurfaceBytes); }
D1_FAITHFUL(0081a980, surface_table_init);

D1_GAME_ABI void scene_size(uint16_t* size) {
    const uint16_t w = image_global<const uint16_t>(0x018dcc58), h = image_global<const uint16_t>(0x018dcc5c);
    size[0] = w < 320 ? 320 : w > 1920 ? 1920 : w;
    size[1] = h < 240 ? 240 : h > 1080 ? 1080 : h;
    size[2] = 1;
}
D1_FAITHFUL(007ed1c0, scene_size);

D1_GAME_ABI bool view_size_limit(uint16_t* width, uint16_t* height) {
    const bool wide = *width > 2048;
    if (wide) *width = 2048;
    const bool high = *height > 2048;
    if (high) *height = 2048;
    return high || wide;
}
D1_FAITHFUL(0082fbf0, view_size_limit);

// 0081b500: display buffer `target` becomes record 1's target: its descriptor (the table's default one), size, block
// and T#, and its memory.
D1_GAME_ABI void render_target_display(uint8_t* table, const RenderTargetRegs* target) {
    std::memcpy(table + 0x110, image_global<const uint8_t*>(0x02707c38), 0x18);
    auto put = [&](uint32_t at, auto v) { std::memcpy(table + at, &v, sizeof v); };
    put(0x104, uint32_t(2));
    put(0xFC, game_function<D1_GAME_ABI uint16_t(const RenderTargetRegs*)>(0x00263ef0)(target));
    put(0xFE, game_function<D1_GAME_ABI uint16_t(const RenderTargetRegs*)>(0x00f82690)(target));
    put(0xF8, uint32_t(0x38000));
    std::memcpy(table + 0x180, target, 0x2C);
    game_function<D1_GAME_ABI void(uint8_t*, uint8_t*, uint32_t)>(0x00f83e80)(table + 0x1AC, table + 0x180, 0);
    put(0x138, uint64_t(game_function<D1_GAME_ABI uint32_t(const RenderTargetRegs*)>(0x00057e60)(target)) << 8);
}
D1_FAITHFUL(0081b500, render_target_display);

// 007dffc0: a colour target copied into the memory the CPU reads it from (record +0x48), as a draw into a target
// that lies there.
D1_GAME_ABI void render_target_read_back(GfxDevice* device, const RenderTargetRecord* rec) {
    alignas(8) uint32_t memory_target[12];
    game_function<D1_GAME_ABI void(uint32_t*, const uint32_t*, uint32_t)>(0x00f826f0)(memory_target, rec->tsharp, 0);
    game_function<D1_GAME_ABI void(uint32_t*, uint64_t)>(0x00c2e290)(memory_target, rec->cpu_memory >> 8);
    game_function<D1_GAME_ABI void(GfxDevice*, const uint32_t*, const uint32_t*)>(0x007e0040)(device, rec->color_target, memory_target);
}
D1_FAITHFUL(007dffc0, render_target_read_back);

// 0081c4b0: a copy of record id's T#, taken into the table's T# copies (+0x65CC, 0x20 bytes each; the
// count at +0x5418, reset only by the table's initialisation 0081a650). Its users bind the copy.
D1_GAME_ABI uint32_t* render_target_copy_tsharp_in(uint8_t* table, uint32_t id) {
    const int32_t n = *reinterpret_cast<int32_t*>(table + 0x5418);
    *reinterpret_cast<int32_t*>(table + 0x5418) = n + 1;
    uint8_t* const src = table + 0xCC + uint64_t(id) * sizeof(RenderTargetRecord);  // (record id's T#)
    uint8_t* const dst = table + 0x65CC + int64_t(n) * 0x20;
    auto q = [](uint8_t* p) -> uint64_t& { return *reinterpret_cast<uint64_t*>(p); };
    q(dst + 0x18) = q(src + 0x18);
    q(dst + 0x10) = q(src + 0x10);
    const uint64_t w0 = q(src);
    q(dst + 0x08) = q(src + 0x08);
    q(dst) = w0;
    return reinterpret_cast<uint32_t*>(dst);
}
D1_FAITHFUL(0081c4b0, render_target_copy_tsharp_in);

// 00818db0: the same, in the engine's table.
D1_GAME_ABI uint32_t* render_target_copy_tsharp(uint32_t id) {
    return game_function<D1_GAME_ABI uint32_t*(uint8_t*, uint32_t)>(0x0081c4b0)(&image_global<uint8_t>(kRenderTargetTable), id);
}
D1_FAITHFUL(00818db0, render_target_copy_tsharp);

}  // namespace d1::engine::gfx
