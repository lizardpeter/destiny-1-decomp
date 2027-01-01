// screen_bounds_widget_update (00ab05c0): one frame of the SET SCREEN BOUNDS page's widget. The first time the player's
// preferences are there, the bounds are taken from them: the first pair in one setting of the page's screen, the
// second in the others. Then the bounds are shown.
// The file path is a proposal (docs/source-tree.md); the names are made up (records/names.tsv).
#include "ui/screen_bounds_widget.h"

namespace d1::ui {

D1_GAME_ABI void screen_bounds_widget_update(ScreenBoundsWidget* w) {
    game_function<D1_GAME_ABI void(ScreenBoundsWidget*)>(0x00999750)(w);
    const uint32_t player = w->player;
    if (player > 3) return;
    if (!w->loaded) {
        const float* stored = game_function<D1_GAME_ABI const float*(uint32_t)>(0x009496e0)(player);
        if (stored) {
            const uint64_t mode = game_function<D1_GAME_ABI uint64_t()>(0x0097fbf0)();
            const float* pair = mode == image_global<uint64_t>(0x015dfdc0) ? stored : stored + 2;
            w->width = pair[0], w->height = pair[1];
            w->loaded = 1;
        } else if (!w->loaded) {
            return;
        }
    }
    game_function<D1_GAME_ABI void(float, float, ScreenBoundsWidget*)>(0x0098ae60)(w->width, w->height, w);
}
D1_FAITHFUL(00ab05c0, screen_bounds_widget_update);

}  // namespace d1::ui
