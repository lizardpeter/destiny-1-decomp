// Reconstruction calls for verify_file_submission.py.
#include "d1/image.h"

namespace d1::engine {
D1_GAME_ABI uint32_t file_submit_read(float, uint32_t, uint64_t, uint32_t, uint32_t, int32_t);
D1_GAME_ABI uint32_t file_submit_read_unlocked(float, uint32_t, uint64_t, uint32_t, uint32_t, int32_t, uint64_t, uint64_t);
D1_GAME_ABI uint32_t file_submit_read_callback(float, uint32_t, uint64_t, uint32_t, uint32_t, int32_t, uint64_t, uint64_t);
D1_GAME_ABI uint32_t file_submit_read_mode3(float, uint32_t, uint64_t, uint32_t, uint32_t, int32_t, uint64_t, uint64_t);
D1_GAME_ABI uint32_t file_submit_block_read(uint32_t, uint64_t, uint64_t, uint32_t, uint32_t, int32_t, uint64_t, uint64_t);
D1_GAME_ABI uint32_t file_submit_write(uint32_t, uint64_t, uint32_t, uint32_t, int32_t);
D1_GAME_ABI uint32_t file_submit_write_callback(uint32_t, uint64_t, uint32_t, uint32_t, int32_t, uint64_t, uint64_t);
D1_GAME_ABI int64_t file_query_platform_size(uint32_t);
D1_GAME_ABI uint32_t file_submit_type3(uint32_t);
D1_GAME_ABI void file_request_increment_counter(uint64_t);
D1_GAME_ABI int32_t file_state_unchecked(uint32_t);
D1_GAME_ABI int32_t file_state_checked(uint32_t);
D1_GAME_ABI uint32_t file_request_take_result(uint16_t, uint64_t*);
D1_GAME_ABI bool file_request_result_ready(uint16_t);
D1_GAME_ABI void file_request_get_bytes(uint64_t, uint64_t*);
}  // namespace d1::engine

extern "C" {
uint32_t recon_read(float delay, uint32_t file, uint64_t data, uint32_t offset, uint32_t size, int32_t priority) {
    return d1::engine::file_submit_read(delay, file, data, offset, size, priority);
}
uint32_t recon_unlocked(float delay, uint32_t file, uint64_t data, uint32_t offset, uint32_t size, int32_t priority, uint64_t completion, uint64_t context) {
    return d1::engine::file_submit_read_unlocked(delay, file, data, offset, size, priority, completion, context);
}
uint32_t recon_read_callback(float delay, uint32_t file, uint64_t data, uint32_t offset, uint32_t size, int32_t priority, uint64_t completion, uint64_t context) {
    return d1::engine::file_submit_read_callback(delay, file, data, offset, size, priority, completion, context);
}
uint32_t recon_read_mode3(float delay, uint32_t file, uint64_t data, uint32_t offset, uint32_t size, int32_t priority, uint64_t completion, uint64_t context) {
    return d1::engine::file_submit_read_mode3(delay, file, data, offset, size, priority, completion, context);
}
uint32_t recon_blocks(uint32_t file, uint64_t data, uint64_t metadata, uint32_t offset, uint32_t size, int32_t priority, uint64_t completion, uint64_t context) {
    return d1::engine::file_submit_block_read(file, data, metadata, offset, size, priority, completion, context);
}
uint32_t recon_write(uint32_t file, uint64_t data, uint32_t offset, uint32_t size, int32_t priority) {
    return d1::engine::file_submit_write(file, data, offset, size, priority);
}
uint32_t recon_write_callback(uint32_t file, uint64_t data, uint32_t offset, uint32_t size, int32_t priority, uint64_t completion, uint64_t context) {
    return d1::engine::file_submit_write_callback(file, data, offset, size, priority, completion, context);
}
int64_t recon_size(uint32_t file) {
    return d1::engine::file_query_platform_size(file);
}
uint32_t recon_type3(uint32_t file) {
    return d1::engine::file_submit_type3(file);
}
void recon_increment(uint64_t request) {
    d1::engine::file_request_increment_counter(request);
}
int32_t recon_state(uint32_t file) {
    return d1::engine::file_state_unchecked(file);
}
int32_t recon_checked(uint32_t file) {
    return d1::engine::file_state_checked(file);
}
uint32_t recon_take(uint16_t request, uint64_t* bytes) {
    return d1::engine::file_request_take_result(request, bytes);
}
bool recon_ready(uint16_t request) {
    return d1::engine::file_request_result_ready(request);
}
void recon_bytes(uint64_t request, uint64_t* bytes) {
    d1::engine::file_request_get_bytes(request, bytes);
}
}
