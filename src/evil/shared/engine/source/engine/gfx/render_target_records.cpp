// Render-target records (include/engine/gfx/render_target_records.h): filling a record's target and T#
// when the engine creates or re-creates the target, and releasing it. The file path is a proposal
// (docs/source-tree.md); the names are made up (records/names.tsv).
#include "engine/gfx/render_target_records.h"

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
