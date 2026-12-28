// The probe for verify_effect_view_angle.py: set_effect_view_angle (006c0250) and its enhanced override (P0228), with
// the field of view setting in the test's hands.
#include "omaha/camera/effect_view_angle.h"

namespace d1::render {
static float g_setting = 72.0f;
float field_of_view() { return g_setting; }
}  // namespace d1::render
namespace d1::omaha {
D1_GAME_ABI void set_effect_view_angle_enhanced(float radians, FirstPersonView* view);
}

extern "C" void probe_set(int enhanced, float setting, float radians, void* view) {
    using namespace d1::omaha;
    d1::render::g_setting = setting;
    auto* const v = static_cast<FirstPersonView*>(view);
    enhanced ? set_effect_view_angle_enhanced(radians, v) : set_effect_view_angle(radians, v);
}
