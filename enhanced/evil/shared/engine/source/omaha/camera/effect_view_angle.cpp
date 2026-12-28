// P0228: the view angle of an animation effect goes with the field of view setting. The data has it for the console's
// 72 degrees: sprinting widens the view to 77. Used as it is with the setting at 105, starting to sprint narrowed the
// view from 105 to 72. It is scaled as the camera's own angles are (P0005).
#include "omaha/camera/effect_view_angle.h"

#include <algorithm>

#include "pc_frontend.h"

namespace d1::omaha {
namespace {
constexpr float kConsoleDegrees = 72.0f;
constexpr float kWidest = 2.6179938f;  // 150 degrees, the most the engine accepts (005270a0)
}  // namespace

D1_GAME_ABI void set_effect_view_angle_enhanced(float radians, FirstPersonView* view) {
    const float setting = render::field_of_view();
    if (radians > 0.0f && setting > 0.0f && setting != kConsoleDegrees)
        radians = std::min(radians * (setting / kConsoleDegrees), kWidest);
    set_effect_view_angle(radians, view);
}
D1_ENHANCED(006c0250, set_effect_view_angle_enhanced);

}  // namespace d1::omaha
