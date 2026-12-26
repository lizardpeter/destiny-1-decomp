// Reconstruction calls for verify_file_async_device.py.
#include "d1/image.h"
#include "engine/io/file_async.h"

namespace d1::engine {
D1_GAME_ABI void file_async_device_init();
D1_GAME_ABI void file_async_device_create(d1::engine::FileAsyncDevice*);
D1_GAME_ABI void file_async_device_dispose();
D1_GAME_ABI void file_async_device_destroy(d1::engine::FileAsyncDevice*);
D1_GAME_ABI void file_async_slot_init(d1::engine::FileAsyncSlot*, uint8_t*);
D1_GAME_ABI d1::engine::FileAsyncDevice* file_async_device();
D1_GAME_ABI bool file_async_reads_complete(d1::engine::FileAsyncDevice*);
D1_GAME_ABI uint16_t file_async_reserve_request(d1::engine::FileAsyncDevice*);
D1_GAME_ABI bool file_async_has_decompression(d1::engine::FileAsyncDevice*);
D1_GAME_ABI void file_async_pause_reads();
D1_GAME_ABI void file_async_resume_reads();
D1_GAME_ABI bool file_async_reads_pending();
}  // namespace d1::engine

extern "C" {
void recon_init() {
    d1::engine::file_async_device_init();
}
void recon_create(d1::engine::FileAsyncDevice* d) {
    d1::engine::file_async_device_create(d);
}
void recon_dispose() {
    d1::engine::file_async_device_dispose();
}
void recon_destroy(d1::engine::FileAsyncDevice* d) {
    d1::engine::file_async_device_destroy(d);
}
void recon_slot(d1::engine::FileAsyncSlot* slot, uint8_t* data) {
    d1::engine::file_async_slot_init(slot, data);
}
d1::engine::FileAsyncDevice* recon_device() {
    return d1::engine::file_async_device();
}
bool recon_complete(d1::engine::FileAsyncDevice* d) {
    return d1::engine::file_async_reads_complete(d);
}
uint16_t recon_reserve(d1::engine::FileAsyncDevice* d) {
    return d1::engine::file_async_reserve_request(d);
}
bool recon_has_decompression(d1::engine::FileAsyncDevice* d) {
    return d1::engine::file_async_has_decompression(d);
}
void recon_pause() {
    d1::engine::file_async_pause_reads();
}
void recon_resume() {
    d1::engine::file_async_resume_reads();
}
bool recon_pending() {
    return d1::engine::file_async_reads_pending();
}
}
