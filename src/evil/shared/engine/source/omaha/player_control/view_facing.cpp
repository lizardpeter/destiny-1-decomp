// view_facing (00920240), include/omaha/player_control/view_facing.h. Verified by tests/replay/verify_view_facing.py.
// The file path is a proposal (docs/source-tree.md); the name is made up (records/names.tsv).
#include "omaha/player_control/view_facing.h"

namespace d1::omaha {

D1_GAME_ABI void view_facing(int32_t slot, float* direction) {
    const int32_t player = game_function<D1_GAME_ABI int32_t(int32_t)>(0x009236b0)(slot);
    // (the snapshot is the one local player's: the stride of 0xc0 isn't the control records' 0x1a0, B0231)
    const uint8_t* facing = image_global<const uint8_t*>(0x0273eb28) + 0x1d8 + int64_t(slot) * 0xc0;
    float yaw, pitch;
    __builtin_memcpy(&yaw, facing, 4), __builtin_memcpy(&pitch, facing + 4, 4);
    game_function<D1_GAME_ABI void(float, float, int32_t, float*)>(0x00914460)(pitch, yaw, player, direction);
}
D1_FAITHFUL(00920240, view_facing);

}  // namespace d1::omaha
