// Reconstruction calls for verify_file_buffer_manager.py.
#include "d1/image.h"
#include "engine/io/file_buffer_manager.h"

namespace d1::engine {
D1_GAME_ABI void file_read_buffers_init(d1::engine::FileBufferManager*, uint16_t);
D1_GAME_ABI void file_request_services_init();
D1_GAME_ABI void file_read_buffers_invalidate(d1::engine::FileBufferManager*, int32_t);
D1_GAME_ABI void file_request_services_dispose();
D1_GAME_ABI void file_request_age(uint32_t);
D1_GAME_ABI bool file_request_service_priority(int32_t);
}  // namespace d1::engine

extern "C" {
void recon_init(d1::engine::FileBufferManager* manager, uint16_t limit) {
    d1::engine::file_read_buffers_init(manager, limit);
}
void recon_start() {
    d1::engine::file_request_services_init();
}
void recon_invalidate(d1::engine::FileBufferManager* manager, int32_t handle) {
    d1::engine::file_read_buffers_invalidate(manager, handle);
}
void recon_dispose() {
    d1::engine::file_request_services_dispose();
}
void recon_age(uint32_t id) {
    d1::engine::file_request_age(id);
}
bool recon_service(int32_t priority) {
    return d1::engine::file_request_service_priority(priority);
}
}
