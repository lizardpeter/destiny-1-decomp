// Reconstruction calls for verify_file_async_ring.py.
#include "d1/image.h"
#include "engine/io/file_async.h"

namespace d1::engine::slots {
D1_GAME_ABI void file_async_read_completed(uint16_t, d1::engine::FileAsyncSlot*, int32_t);
D1_GAME_ABI bool file_async_advance_slots(d1::engine::FileAsyncDevice*);
D1_GAME_ABI bool file_async_fill_slots(d1::engine::FileAsyncDevice*);
}  // namespace d1::engine::slots

extern "C" {
void recon_complete(uint16_t id, d1::engine::FileAsyncSlot* slot, int32_t result) {
    d1::engine::slots::file_async_read_completed(id, slot, result);
}
bool recon_advance(d1::engine::FileAsyncDevice* d) {
    return d1::engine::slots::file_async_advance_slots(d);
}
bool recon_fill(d1::engine::FileAsyncDevice* d) {
    return d1::engine::slots::file_async_fill_slots(d);
}
}
