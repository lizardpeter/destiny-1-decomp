// Render views (include/engine/gfx/render_view.h). Verified by tests/replay/verify_render_view.py. The names and the
// file's place are made up (records/names.tsv).
#include "engine/gfx/render_view.h"

#include <cstring>

namespace d1::engine::gfx {

D1_GAME_ABI void view_matrices_from(ViewMatrices* out, const RenderView* view) {
    if (view) game_function<D1_GAME_ABI void(ViewMatrices*, const Matrix*)>(0x00813320)(out, &view->world_to_camera);
}
D1_FAITHFUL(00813310, view_matrices_from);

void render_view_final_with(RenderView* view, const uint8_t* renderer, const uint8_t* camera, void* visibility,
                            void (*culled_with)(const RenderView& view, const uint8_t* renderer, Matrix& projection)) {
    game_function<D1_GAME_ABI void(RenderView*, const uint8_t*, const uint8_t*)>(0x00812e70)(view, camera, renderer);
    game_function<D1_GAME_ABI void(ViewMatrices*, const RenderView*)>(0x00813310)(&view->matrices, view);
    if (!renderer[0x191f4] || (!renderer[0x191f5] && view->kind == 6))
        game_function<D1_GAME_ABI void(uint8_t*, uint32_t)>(0x00817980)(view->stages, 0);
    alignas(16) Matrix projection;
    std::memcpy(projection, view->projection, sizeof projection);
    if (culled_with) culled_with(*view, renderer, projection);
    if (view->flags & 2) return;
    const uint8_t bits = renderer[0x1fc18];
    const uint8_t mode = game_function<D1_GAME_ABI uint8_t(uint32_t, uint32_t, uint32_t)>(0x00835420)(
        (bits & 2) >> 1, image_global<uint8_t>(0x02709890) & bits, view->cull_flags & 1);
    alignas(16) float eye[4];
    for (int i = 0; i < 4; ++i) eye[i] = view->eye[i];
    game_function<D1_GAME_ABI void(void*, const Matrix*, const Matrix*, const float*, const uint8_t*, const uint8_t*)>(0x008378b0)(
        visibility, &view->world_to_camera, &projection, eye, camera + 0x100, &mode);
}
D1_GAME_ABI void render_view_final(RenderView* view, const uint8_t* renderer, const uint8_t* camera, void* visibility) {
    render_view_final_with(view, renderer, camera, visibility, nullptr);
}
D1_FAITHFUL(00812d70, render_view_final);

}  // namespace d1::engine::gfx
