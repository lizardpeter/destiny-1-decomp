// cameras_update (004cca40): the frame's work of the cameras. The file path is a proposal (docs/source-tree.md);
// the names are made up (records/names.tsv).
#include "omaha/camera/camera_stage.h"

namespace d1::omaha {

void cameras_advance(float seconds) {
    CameraStageState** const pointer = &image_global<CameraStageState*>(0x026afa20);
    (*pointer)->updated = 1;
    game_function<D1_GAME_ABI void(float)>(0x008e3290)(seconds);  // the directors and their cameras
    game_function<D1_GAME_ABI void(float)>(0x008efab0)(seconds);  // the observers blend to them
    CameraStageState* const state = *pointer;
    if (state->keep) return;
    void* const effects = game_function<D1_GAME_ABI void*()>(0x003ccc70)();
    const uint32_t name = image_global<uint32_t>(0x026afa40);
    const bool active = game_function<D1_GAME_ABI bool(void*, const uint32_t*)>(0x003cd750)(effects, &name);
    const uint8_t wanted = state->updated == 0 && !active;
    if (wanted == state->started) return;
    const uint32_t old = image_global<uint32_t>(0x026afa40);
    game_function<D1_GAME_ABI void(void*, const uint32_t*)>(0x003cd7b0)(effects, &old);
    state->started = wanted;
    const uint32_t next = image_global<uint32_t>(0x026afa40);
    void* const what = &image_global<uint8_t>(0x026afa50);
    if (wanted) game_function<D1_GAME_ABI void(float, void*, const uint32_t*, void*)>(0x003cd580)(0.0f, effects, &next, what);
    else game_function<D1_GAME_ABI void(float, void*, const uint32_t*, void*)>(0x003cd400)(0.5f, effects, &next, what);
}

D1_GAME_ABI void cameras_update(float) {
    // B0270: the length of a tick, not of the frame it is given.
    cameras_advance(game_function<D1_GAME_ABI float()>(0x00591b80)());
}
D1_FAITHFUL(004cca40, cameras_update);

}  // namespace d1::omaha
