// c_action_impl_melee_recover's update (00382d40). The file path is a proposal (docs/source-tree.md); the names
// are made up (records/names.tsv), the class's is RTTI's.
#include "omaha/animation/melee_recover_action.h"

namespace d1::omaha {

bool melee_recover_blend(void* context, MeleeRecover* action, float step) {
    if (action->unit == -1) return false;
    const auto seconds = game_function<D1_GAME_ABI float(void*)>(0x003b5060);  // this update's length
    uint8_t* unit = const_cast<uint8_t*>(tag_data(action->unit));
    const float dt = seconds(context);
    void* driver = game_function<D1_GAME_ABI void*(void*)>(0x00057f80)(context);
    uint8_t event;
    const int32_t left = game_function<D1_GAME_ABI int32_t(float, void*, void*, uint8_t*)>(0x0067b520)(dt, unit, driver, &event);
    if (!action->blending && game_function<D1_GAME_ABI bool(void*)>(0x0067df30)(unit)) {
        action->blending = 1;
        game_function<D1_GAME_ABI void(void*)>(0x006294d0)(action->pose_from);
        game_function<D1_GAME_ABI void(void*, int32_t)>(0x006274e0)(action->pose_to, 1);
    }
    game_function<D1_GAME_ABI void(float, void*, void*, void*)>(0x0067e2e0)(seconds(context), unit, action->pose_from, action->pose_to);
    if (action->blending) {
        const float weight = action->weight + -step;
        action->weight = 0.0f - weight < 0.0f ? weight : 0.0f;
    }
    const uint32_t object = *reinterpret_cast<const uint32_t*>(unit + 0x2c);
    uint8_t* const element = image_global<uint8_t*>(0x02692228) + uint32_t((object & 0x1fff) * image_global<uint32_t>(0x02692230));
    *reinterpret_cast<uint32_t*>(element + 4) |= 0x2000;
    if (left != 0) return false;
    game_function<D1_GAME_ABI void(float, void*)>(0x003b5130)(1.0f, context);
    return true;
}

D1_GAME_ABI bool melee_recover_update(void*, void* context, MeleeRecover* action) {
    return melee_recover_blend(context, action, 0.2f);  // B0269: a fifth each tick, however long the tick is
}
D1_FAITHFUL(00382d40, melee_recover_update);

}  // namespace d1::omaha
