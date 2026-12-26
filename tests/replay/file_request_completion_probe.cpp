// Reconstruction calls for verify_file_request_completion.py.
#include "d1/image.h"

namespace d1::engine {
D1_GAME_ABI void file_request_poll();
D1_GAME_ABI void file_request_complete_direct(uint32_t, int32_t, uint32_t);
D1_GAME_ABI void file_request_complete_buffered(uint64_t, int32_t, int64_t);
D1_GAME_ABI void file_request_complete_write(uint32_t, int32_t, uint32_t);
}  // namespace d1::engine

extern "C" {
void recon_poll() {
    d1::engine::file_request_poll();
}
void recon_direct(uint32_t id, int32_t status, uint32_t count) {
    d1::engine::file_request_complete_direct(id, status, count);
}
void recon_buffered(uint64_t id, int32_t status, int64_t count) {
    d1::engine::file_request_complete_buffered(id, status, count);
}
void recon_write(uint32_t id, int32_t status, uint32_t count) {
    d1::engine::file_request_complete_write(id, status, count);
}
}
