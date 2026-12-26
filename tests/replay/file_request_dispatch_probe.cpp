// Reconstruction calls for verify_file_request_dispatch.py.
#include "d1/image.h"
#include "engine/io/file_platform.h"

namespace d1::engine {
D1_GAME_ABI bool file_request_ready(uint32_t);
D1_GAME_ABI void file_request_dispatch(uint32_t);
D1_GAME_ABI void file_request_pump();
D1_GAME_ABI uint32_t file_request_category(d1::engine::FileRequestEntry*);
D1_GAME_ABI void file_reset_closed_state(d1::engine::FileObject*);
}  // namespace d1::engine

extern "C" {
bool recon_ready(uint32_t id) {
    return d1::engine::file_request_ready(id);
}
void recon_dispatch(uint32_t id) {
    d1::engine::file_request_dispatch(id);
}
void recon_pump() {
    d1::engine::file_request_pump();
}
uint32_t recon_category(d1::engine::FileRequestEntry* r) {
    return d1::engine::file_request_category(r);
}
void recon_reset(d1::engine::FileObject* file) {
    d1::engine::file_reset_closed_state(file);
}
}
