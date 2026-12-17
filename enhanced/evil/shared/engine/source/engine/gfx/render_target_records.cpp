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
