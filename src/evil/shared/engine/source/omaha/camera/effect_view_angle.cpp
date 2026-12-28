// set_effect_view_angle (006c0250), include/omaha/camera/effect_view_angle.h. Verified by
// tests/replay/verify_effect_view_angle.py. The file path is a proposal (docs/source-tree.md); the names are made up
// (records/names.tsv).
#include "omaha/camera/effect_view_angle.h"

namespace d1::omaha {

D1_GAME_ABI void set_effect_view_angle(float radians, FirstPersonView* view) { view->effect_view_angle = radians; }
D1_FAITHFUL(006c0250, set_effect_view_angle);

}  // namespace d1::omaha
