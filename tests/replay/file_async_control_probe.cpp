// Reconstruction calls for verify_file_async_control.py.
#include "d1/image.h"

namespace d1::engine {
D1_GAME_ABI void file_async_control_init();
D1_GAME_ABI void file_async_control_notify();
D1_GAME_ABI uint32_t file_async_control_lock_id();
D1_GAME_ABI void file_async_control_deactivate();
D1_GAME_ABI void file_async_worker_attach(void*);
D1_GAME_ABI void file_async_worker_detach();
D1_GAME_ABI uint64_t file_async_worker_main();
D1_GAME_ABI void file_async_worker_signal();
D1_GAME_ABI void file_async_guard_enter(void*);
D1_GAME_ABI void file_async_guard_leave(void*);
D1_GAME_ABI void file_io_services_init();
D1_GAME_ABI void file_io_services_dispose();
D1_GAME_ABI void file_io_devices_init();
D1_GAME_ABI void file_io_devices_dispose();
D1_GAME_ABI void file_async_lock();
D1_GAME_ABI void file_async_unlock_and_signal();
}  // namespace d1::engine

extern "C" {
void recon_init() {
    d1::engine::file_async_control_init();
}
void recon_notify() {
    d1::engine::file_async_control_notify();
}
uint32_t recon_id() {
    return d1::engine::file_async_control_lock_id();
}
void recon_deactivate() {
    d1::engine::file_async_control_deactivate();
}
void recon_attach(void* worker) {
    d1::engine::file_async_worker_attach(worker);
}
void recon_detach() {
    d1::engine::file_async_worker_detach();
}
uint64_t recon_main() {
    return d1::engine::file_async_worker_main();
}
void recon_signal() {
    d1::engine::file_async_worker_signal();
}
void recon_enter(void* guard) {
    d1::engine::file_async_guard_enter(guard);
}
void recon_leave(void* guard) {
    d1::engine::file_async_guard_leave(guard);
}
void recon_services_init() {
    d1::engine::file_io_services_init();
}
void recon_services_dispose() {
    d1::engine::file_io_services_dispose();
}
void recon_devices_init() {
    d1::engine::file_io_devices_init();
}
void recon_devices_dispose() {
    d1::engine::file_io_devices_dispose();
}
void recon_lock() {
    d1::engine::file_async_lock();
}
void recon_unlock() {
    d1::engine::file_async_unlock_and_signal();
}
}
