// P0110: the engine's web requests go to the port's backend without encryption (P0109), so it has no certificate to give to
// anybody. The jobs and their thread are the game's own.
#include "engine/platform/web_worker.h"

namespace d1::engine::platform {

D1_GAME_ABI void web_worker_create_enhanced(WebWorker* w, uint8_t alone) { web_worker_make(w, alone, [] {}); }
D1_ENHANCED(0009ea30, web_worker_create_enhanced);

}  // namespace d1::engine::platform
