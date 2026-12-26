// Render-target records, enhanced (P0028, P0089): the engine's fills make native images, described by what the
// engine asks for. The console's register blocks and T#s are not built; where the engine copies them it carries
// the fill's name.
#include "engine/gfx/render_target_records.h"

#include <algorithm>
#include <cstring>

#include "device_lists.h"
#include "native_submission.h"

namespace d1::engine::gfx {

namespace {
NativeTargetFill described(const RenderTargetRecord* rec, uint32_t format) {
    return {rec->id, rec->width, rec->height, rec->slices, (rec->flags & 0x100000) != 0, format, rec->address};
}
// The T# slot of a record: valid (word 3's top bit) and naming the fill, nothing else.
void name_view(RenderTargetRecord* rec, uint32_t reference) {
    std::memset(rec->tsharp, 0, sizeof rec->tsharp);
#ifdef D1_DX12
    if (reference != ~0u) rec->tsharp[0] = native_target_mark(reference);
#else
    if (reference != ~0u) rec->tsharp[3] = 0x80000000u, rec->tsharp[7] = native_target_mark(reference);
#endif
}
}  // namespace

// 00819f20: the image is made from what the engine asks for (P0028, P0089). No console target is built: the
// record's block names the fill. A depth block is nonzero where the engine asks "is it depth" (+0x08) and "has it
// a stencil" (+0x0C).
D1_GAME_ABI void render_target_fill_enhanced(RenderTargetRecord* rec, const RenderTargetFormat* format) {
    const NativeTargetFill target = described(rec, format->code);
    const uint32_t reference = native_render_target_filled(target);
    const uint32_t mark = reference == ~0u ? 0 : native_target_mark(reference);
    if (target.depth) {
        std::memset(rec->depth_target, 0, sizeof rec->depth_target);
        rec->depth_target[0] = rec->depth_target[2] = rec->depth_target[3] = mark;
        rec->depth_stencil = mark != 0;
    } else {
        std::memset(rec->color_target, 0, sizeof rec->color_target);
        rec->color_target[0] = mark;
    }
    reinterpret_cast<uint8_t*>(rec)[2] |= 1;
}
D1_ENHANCED(00819f20, render_target_fill_enhanced);

// 00819d20: what a target takes of the engine's region (P0093). Its image has memory of its own; the region's bytes
// name it, and hold the texels of a target the CPU writes: rows of its size, one after another.
D1_GAME_ABI uint64_t render_target_memory_enhanced(uint16_t w, uint16_t h, uint16_t slices, uint32_t kind, uint16_t, uint32_t* pitch) {
    constexpr uint8_t kBytes[13] = {1, 2, 4, 4, 4, 4, 4, 4, 4, 4, 8, 8, 16};  // (per texel: kRenderTargetFormats)
    const uint32_t row = uint32_t(w) * kBytes[kind];
    if (pitch) *pitch = row;
    const uint64_t bytes = uint64_t(row) * h * (slices > 1 && kind - 7 >= 2 ? slices : 1);
    return 0x100ull << 32 | ((bytes + 0xFF) & 0xFFFFFF00);
}
D1_ENHANCED(00819d20, render_target_memory_enhanced);

// The scene and the engine's target region at the render resolution (P0145). The slots' sizes and the memory for a
// frame's targets are the console's, for a 1920x1080 screen: a larger screen's targets don't fit, the engine puts them in
// slots that are free for the moment, and stops when such a slot is asked for by name (B0281).
namespace {
struct ScreenSize {
    uint32_t width = 0, height = 0;
    ScreenSize() { native_display_size(width, height); }
};
constexpr uint32_t scaled(uint32_t v, uint32_t screen, uint32_t console) {  // (never below the console's)
    return screen <= console ? v : uint32_t((uint64_t(v) * screen + console - 1) / console);
}
}  // namespace

// 007ed1c0: the scene is drawn at the render resolution.
D1_GAME_ABI void scene_size_enhanced(uint16_t* size) {
    const ScreenSize screen;
    size[0] = uint16_t(screen.width), size[1] = uint16_t(screen.height), size[2] = 1;
}
D1_ENHANCED(007ed1c0, scene_size_enhanced);

// 0082fbf0: the render views (the scene, the backgrounds behind the menus) as large as a target can be on a PC's GPU. Held
// to 2048, a view of a wider screen filled only a part of it.
D1_GAME_ABI bool view_size_limit_enhanced(uint16_t* width, uint16_t* height) {
    constexpr uint16_t kMost = 16384;
    const bool larger = *width > kMost || *height > kMost;
    *width = std::min(*width, kMost), *height = std::min(*height, kMost);
    return larger;
}
D1_ENHANCED(0082fbf0, view_size_limit_enhanced);

// How large a slot is: one of the screen's size, or a part of it, grows with it; the shadow maps (2048 x 2048) do not.
namespace {
struct SlotExtent { uint32_t width, height; };
SlotExtent slot_extent(const SurfaceSlotSize& size, const ScreenSize& screen) {
    if (size.width == 2048) return {size.width, size.height};
    return {scaled(size.width, screen.width, 1920), scaled(size.height, screen.height, 1080)};
}
// A frame's targets have room for as many screens as on the console.
uint32_t frame_bytes(const ScreenSize& screen) {
    const uint64_t rows = std::max(screen.height, 1080u), wide = std::max(screen.width, 1920u);
    return uint32_t((kFrameSurfaceBytes * rows * wide / (1920 * 1080) + 0xFFFF) & 0xFFFF0000);
}
}  // namespace

// 0081a8f0: a region that holds them, the console's (450 MB, of which it uses 324 at 1920x1080) where that is enough. The
// targets' images have memory of their own: nothing is read or written there but what the CPU writes itself.
D1_GAME_ABI void surface_region_create_enhanced(uint8_t* table) {
    const ScreenSize screen;
    uint64_t bytes = frame_bytes(screen) + (16u << 20) + uint64_t(screen.width) * screen.height * 4;  // (and the first records)
    for (uint32_t i = 0; i < kSurfaceSlots; ++i) {
        const SurfaceSlotSize& size = surface_slot_size(i);
        const SlotExtent e = slot_extent(size, screen);
        const uint32_t parts = image_global<const uint32_t>(0x015d165c + uint64_t(size.split) * 4);
        const uint64_t part = uint32_t(render_target_memory_enhanced(uint16_t(e.width), uint16_t((e.height + (1u << parts) - 1) / parts), 1, size.kind, 0, nullptr));
        bytes += parts * ((part + 0xFFFF) & ~0xFFFFull);
    }
    surface_region_create_sized(table, uint32_t(std::clamp<uint64_t>((bytes + 0xFFFF) & ~0xFFFFull, kSurfaceRegionBytes, 0xFFFE0000)));
}
D1_ENHANCED(0081a8f0, surface_region_create_enhanced);

// 0081ab80
D1_GAME_ABI void surface_slot_place_enhanced(uint8_t* table, int32_t slot) {
    const SlotExtent e = slot_extent(surface_slot_size(uint32_t(slot)), ScreenSize());
    surface_slot_place_sized(table, slot, e.width, e.height);
}
D1_ENHANCED(0081ab80, surface_slot_place_enhanced);

// 0081a980
D1_GAME_ABI void surface_table_init_enhanced(uint8_t* table) { surface_table_init_sized(table, frame_bytes(ScreenSize())); }
D1_ENHANCED(0081a980, surface_table_init_enhanced);

// 0081a330: what the record's users sample, by the engine's own choice: the stencil plane (format kind 1), its
// target, or, for a record without one, its memory. No T# is built.
D1_GAME_ABI void render_target_fill_tsharp_enhanced(RenderTargetRecord* rec, const RenderTargetFormat* format) {
    const bool has_target = (reinterpret_cast<const uint8_t*>(rec)[2] & 1) != 0;
    const auto source = format->kind == 1 ? NativeTargetSource::Stencil : has_target ? NativeTargetSource::Target : NativeTargetSource::Memory;
    name_view(rec, native_render_target_view(described(rec, format->code), source));
    reinterpret_cast<uint8_t*>(rec)[2] |= 2;
}
D1_ENHANCED(0081a330, render_target_fill_tsharp_enhanced);

// The slice selection (P0060): the native backend keeps which slice the record renders; the set's bindings carry it.
D1_GAME_ABI void render_target_select_slice_enhanced(RenderTargetRecord* rec, uint32_t slice) {
    native_render_target_slice(rec->id, slice);
}
D1_ENHANCED(0081a2a0, render_target_select_slice_enhanced);

// 0081b500 (P0061, P0089): record 1 is the display buffer of the frame, with the display's own size.
D1_GAME_ABI void render_target_display_enhanced(uint8_t* table, const RenderTargetRegs*) {
    const auto* device = image_global<const GfxDevice*>(0x026f77b8);
    auto* rec = reinterpret_cast<RenderTargetRecord*>(table + 0x18) + 1;
    std::memcpy(table + 0x110, image_global<const uint8_t*>(0x02707c38), 0x18);  // (the table's default descriptor)
    const uint32_t two = 2;
    std::memcpy(table + 0x104, &two, 4);
    rec->width = uint16_t(device->display_width), rec->height = uint16_t(device->display_height);
    rec->flags = 0x38000;
    rec->address = 0;
    const uint32_t reference = native_display_record(uint32_t(device->globals->display_buffer), device->display_width, device->display_height);
    std::memset(rec->color_target, 0, sizeof rec->color_target);
    if (reference != ~0u) rec->color_target[0] = native_target_mark(reference);
    name_view(rec, reference);
}
D1_ENHANCED(0081b500, render_target_display_enhanced);

// 007dffc0 (P0090): the target copied to the memory the CPU reads: the GPU's copy is recorded here, in order, and its
// rows are in that memory once the GPU is done with the list, as on the console.
D1_GAME_ABI void render_target_read_back_enhanced(GfxDevice* device, const RenderTargetRecord* rec) {
    native_render_target_read_back(uint64_t(device), native_target_of(rec->color_target), rec->cpu_memory, rec->pitch);
}
D1_ENHANCED(007dffc0, render_target_read_back_enhanced);

// The target set (P0028): as the faithful function builds it, and each record id it copies names the
// record's fill at this copy (fill << 8 | id), so the set's bindings and flushes name the image the
// copied blocks describe, also when the engine refills the record before it binds the set.
D1_GAME_ABI void render_target_set_from_records_enhanced(uint8_t* table, RenderTargetSet* set, uint32_t depth, uint32_t c0,
                                                         uint32_t c1, uint32_t c2, uint32_t c3) {
    render_target_set_from_records(table, set, depth, c0, c1, c2, c3);
    const uint32_t colour[4] = {c0, c1, c2, c3};
    for (int i = 0; i < 4; ++i)
        if (colour[i] != 0)
            if (const uint32_t f = native_render_target_binding(colour[i]); f != ~0u) set->target_flags[i] = f;
    if (depth != 0)
        if (const uint32_t f = native_render_target_fill(depth); f != ~0u) set->depth_record = f;
}
D1_ENHANCED(0081b130, render_target_set_from_records_enhanced);

}  // namespace d1::engine::gfx
