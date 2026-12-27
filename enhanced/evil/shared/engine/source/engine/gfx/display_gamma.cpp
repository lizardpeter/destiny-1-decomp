// P0088: the brightness setting at the PC's display: the presenter draws the frame through the level's gamma
// (native/gfx/backend/display_output.h).
#include "engine/gfx/display_gamma.h"

#include "native_submission.h"

namespace d1::engine::gfx {

D1_GAME_ABI void display_gamma_apply_enhanced(GfxDevice*, const DisplaySettings* settings) {
    native_display_gamma(display_gamma(settings));
}
D1_ENHANCED(007e0d70, display_gamma_apply_enhanced);

}  // namespace d1::engine::gfx
