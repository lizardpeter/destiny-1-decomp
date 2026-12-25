// Enhanced render views (P0147): the scene's is one the GPU may still turn, so it is culled wider by as much.
#include "engine/gfx/render_view.h"

#include <cstring>

#include "../../omaha/player_control/late_look.h"
#include "late_latch.h"
#include "pc_frontend.h"

namespace d1::engine::gfx {

// (the early culling's projection is the next view's to come: wide enough for what the last one could turn, or the
// culling is done again when the view is final)
D1_GAME_ABI void view_matrices_from_enhanced(ViewMatrices* out, RenderView* view) {
    view_matrices_from(out, view);
    if (view && view->kind == kSceneView && render::late_latch() == render::LateLatch::Gpu)
        if (const float most = omaha::late_look::latch_most(); most > 0) late_latch::widen(view->early_projection, most);
}
D1_ENHANCED(00813310, view_matrices_from_enhanced);

D1_GAME_ABI void render_view_final_enhanced(RenderView* view, const uint8_t* renderer, const uint8_t* camera, void* visibility) {
    render_view_final_with(view, renderer, camera, visibility, [](const RenderView& v, const uint8_t* r, Matrix& projection) {
        if (float most; late_latch::scene(v, r, most)) late_latch::widen(projection, most);
    });
}
D1_ENHANCED(00812d70, render_view_final_enhanced);

}  // namespace d1::engine::gfx
