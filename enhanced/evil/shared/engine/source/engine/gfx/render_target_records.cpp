// Render-target records, enhanced (P0028): each fill and release also tells the native renderer, at the
// moment the engine makes or gives up the target, so the renderer owns the record's image from there.
#include "engine/gfx/render_target_records.h"

#include "device_lists.h"

namespace d1::engine::gfx {

D1_GAME_ABI void render_target_fill_enhanced(RenderTargetRecord* rec, const RenderTargetFormat* format) {
    render_target_fill(rec, format);
    native_render_target_filled(rec, format->code);
}
D1_ENHANCED(00819f20, render_target_fill_enhanced);

D1_GAME_ABI void render_target_fill_tsharp_enhanced(RenderTargetRecord* rec, const RenderTargetFormat* format) {
    render_target_fill_tsharp(rec, format);
    native_render_target_filled(rec, ~0u);
}
D1_ENHANCED(0081a330, render_target_fill_tsharp_enhanced);

// The slice selection (P0060): as the faithful function writes the record's view word, and the native
// backend keeps which slice the record renders, which the set's bindings carry from 0081b130.
D1_GAME_ABI void render_target_select_slice_enhanced(RenderTargetRecord* rec, uint32_t slice) {
    render_target_select_slice(rec, slice);
    native_render_target_slice(*reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(rec) + 0x14), slice);
}
D1_ENHANCED(0081a2a0, render_target_select_slice_enhanced);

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

D1_GAME_ABI uint64_t render_target_release_enhanced(uint32_t id) {
    native_render_target_released(render_target_record(id));
    return render_target_release(id);
}
D1_ENHANCED(008183e0, render_target_release_enhanced);

D1_GAME_ABI uint64_t render_target_release_b_enhanced(uint32_t id) {
    native_render_target_released(render_target_record(id));
    return render_target_release_b(id);
}
D1_ENHANCED(00818620, render_target_release_b_enhanced);

D1_GAME_ABI void render_target_release_c_enhanced(uint32_t id) {
    native_render_target_released(render_target_record(id));
    render_target_release_c(id);
}
D1_ENHANCED(00818890, render_target_release_c_enhanced);

}  // namespace d1::engine::gfx
