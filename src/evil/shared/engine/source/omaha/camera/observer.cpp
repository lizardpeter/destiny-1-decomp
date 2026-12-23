// observer_set_command (008ef110), include/omaha/camera/observer.h. Verified by tests/replay/verify_observer.py.
// The file path is a proposal (docs/source-tree.md); the name is made up (records/names.tsv).
#include "omaha/camera/observer.h"

namespace d1::omaha {

D1_GAME_ABI void observer_set_command(int32_t slot, CameraCommand* command) {
    ObserverGlobals* const globals = image_global<ObserverGlobals*>(kObserverGlobals);
    game_function<D1_GAME_ABI void(CameraCommand*)>(0x008ef1c0)(command);  // (makes its values sane)
    Observer& observer = globals->observer[int64_t(slot)];
    observer.command = command;
    observer.updated = 0;
    if (observer.started) return;
    // The first command: straight to it.
    observer.started = 1;
    command->blend = 0.0f;
    command->flags |= 8;
    for (float& part : command->blend_part) part = 0.0f;
}
D1_FAITHFUL(008ef110, observer_set_command);

}  // namespace d1::omaha
